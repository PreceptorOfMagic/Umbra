/**
 * @file src/stream_volume.cpp
 * @brief Umbra: the PC's volume while it streams. See stream_volume.h.
 */
#include "stream_volume.h"

#include <algorithm>
#include <cctype>
#include <charconv>

#ifdef _WIN32
  // clang-format off
  #include <winsock2.h>
  #include <windows.h>
  // clang-format on
  #include <audiopolicy.h>
  #include <chrono>
  #include <cmath>
  #include <condition_variable>
  #include <endpointvolume.h>
  #include <filesystem>
  #include <fstream>
  #include <mmdeviceapi.h>
  #include <mutex>
  #include <set>
  #include <sstream>
  #include <thread>
  #include <vector>

  #include "logging.h"
  #include "platform/common.h"
#endif

using namespace std::literals;

namespace stream_volume {
  namespace {
    std::optional<int> percent(std::string_view text) {
      int value = 0;
      const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
      if (error != std::errc {} || end != text.data() + text.size() || value < 0 || value > 100) {
        return std::nullopt;
      }
      return value;
    }

    std::string lower(std::string text) {
      std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) {
        return (char) std::tolower(c);
      });
      return text;
    }
  }  // namespace

  request_t parse(std::string_view volume, std::string_view programs) {
    constexpr std::size_t max_programs = 32;
    request_t request;
    request.volume = percent(volume);
    while (!programs.empty() && request.programs.size() < max_programs) {
      const auto bar = programs.find('|');
      const auto item = programs.substr(0, bar);
      if (const auto colon = item.rfind(':'); colon != std::string_view::npos && colon > 0) {
        if (const auto level = percent(item.substr(colon + 1))) {
          request.programs[lower(std::string {item.substr(0, colon)})] = *level;
        }
      }
      if (bar == std::string_view::npos) {
        break;
      }
      programs.remove_prefix(bar + 1);
    }
    return request;
  }

#ifdef _WIN32
  namespace {
    template<class T>
    class com_t {
    public:
      com_t() = default;
      com_t(const com_t &) = delete;
      com_t &operator=(const com_t &) = delete;

      ~com_t() {
        if (p) {
          p->Release();
        }
      }

      T **put() {
        return &p;
      }

      void **put_void() {
        return reinterpret_cast<void **>(&p);
      }

      T *operator->() const {
        return p;
      }

      T &operator*() const {
        return *p;
      }

    private:
      T *p {};
    };

    struct com_init_t {
      HRESULT status = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

      ~com_init_t() {
        if (SUCCEEDED(status)) {
          CoUninitialize();
        }
      }
    };

    std::string narrow(const std::wstring &text) {
      const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), (int) text.size(), nullptr, 0, nullptr, nullptr);
      std::string out(std::max(size, 0), '\0');
      WideCharToMultiByte(CP_UTF8, 0, text.data(), (int) text.size(), out.data(), size, nullptr, nullptr);
      return out;
    }

    std::wstring widen(const std::string &text) {
      const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), (int) text.size(), nullptr, 0);
      std::wstring out(std::max(size, 0), L'\0');
      MultiByteToWideChar(CP_UTF8, 0, text.data(), (int) text.size(), out.data(), size);
      return out;
    }

    /** A string COM allocated, freed here. */
    std::string take(wchar_t *text) {
      const std::wstring copy = text ? text : L"";
      CoTaskMemFree(text);
      return narrow(copy);
    }

    bool open_enumerator(com_t<IMMDeviceEnumerator> &devices) {
      return SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), devices.put_void()));
    }

    bool open_volume(IMMDevice &device, com_t<IAudioEndpointVolume> &volume) {
      return SUCCEEDED(device.Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, volume.put_void()));
    }

    std::string program_of(DWORD pid) {
      if (pid == 0) {
        return {};  // Windows' own sounds
      }
      HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
      if (!process) {
        return {};
      }
      std::wstring path(1024, L'\0');
      DWORD size = (DWORD) path.size();
      const bool known = QueryFullProcessImageNameW(process, 0, path.data(), &size);
      CloseHandle(process);
      if (!known) {
        return {};
      }
      path.resize(size);
      const auto slash = path.rfind(L'\\');
      return lower(narrow(slash == path.npos ? path : path.substr(slash + 1)));
    }

    /** Call @p visit(session id, program, volume control) for every mixer entry of @p device. */
    template<class F>
    void each_program(IMMDevice &device, F &&visit) {
      com_t<IAudioSessionManager2> manager;
      com_t<IAudioSessionEnumerator> sessions;
      int count = 0;
      if (FAILED(device.Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, manager.put_void())) ||
          FAILED(manager->GetSessionEnumerator(sessions.put())) || FAILED(sessions->GetCount(&count))) {
        return;
      }
      for (int i = 0; i < count; ++i) {
        com_t<IAudioSessionControl> control;
        com_t<IAudioSessionControl2> details;
        com_t<ISimpleAudioVolume> volume;
        wchar_t *id = nullptr;
        DWORD pid = 0;
        if (FAILED(sessions->GetSession(i, control.put())) ||
            FAILED(control->QueryInterface(__uuidof(IAudioSessionControl2), details.put_void())) ||
            FAILED(control->QueryInterface(__uuidof(ISimpleAudioVolume), volume.put_void())) ||
            FAILED(details->GetSessionIdentifier(&id))) {
          continue;
        }
        const auto session = take(id);
        details->GetProcessId(&pid);
        visit(session, program_of(pid), *volume);
      }
    }

    /** One changed level: the device's own (session empty) or a program's. */
    struct saved_t {
      std::string device;
      std::string session;
      float level;
    };

    std::mutex lock;
    std::condition_variable wake;
    std::thread worker;
    bool running = false;  ///< guarded by lock
    bool ready = false;  ///< guarded by lock

    std::string state_path() {
      return platf::appdata().string() + "/stream_volume_state.txt";
    }

    void save_state(const std::vector<saved_t> &saved) {
      if (saved.empty()) {
        std::error_code ignored;
        std::filesystem::remove(state_path(), ignored);
        return;
      }
      std::ofstream out(state_path(), std::ios::trunc);
      for (const auto &s : saved) {
        out << s.level << '\t' << s.device << '\t' << s.session << '\n';
      }
    }

    std::vector<saved_t> load_state() {
      std::vector<saved_t> saved;
      std::ifstream in(state_path());
      std::string line;
      while (std::getline(in, line)) {
        std::istringstream fields(line);
        std::string level;
        saved_t s;
        if (!std::getline(fields, level, '\t') || !std::getline(fields, s.device, '\t')) {
          continue;
        }
        std::getline(fields, s.session);
        try {
          s.level = std::clamp(std::stof(level), 0.f, 1.f);
        } catch (const std::exception &) {
          continue;
        }
        saved.push_back(std::move(s));
      }
      return saved;
    }

    /** Put every level back. A device that is not there now stays in the file for the next time. */
    void restore(const std::vector<saved_t> &saved) {
      com_t<IMMDeviceEnumerator> devices;
      if (saved.empty() || !open_enumerator(devices)) {
        return;
      }
      std::vector<saved_t> left;
      for (const auto &s : saved) {
        com_t<IMMDevice> device;
        DWORD state = 0;
        if (FAILED(devices->GetDevice(widen(s.device).c_str(), device.put())) || FAILED(device->GetState(&state)) ||
            state != DEVICE_STATE_ACTIVE) {
          left.push_back(s);
          continue;
        }
        const auto back_to = std::lround(s.level * 100);
        if (s.session.empty()) {
          com_t<IAudioEndpointVolume> volume;
          if (!open_volume(*device, volume) || FAILED(volume->SetMasterVolumeLevelScalar(s.level, nullptr))) {
            left.push_back(s);
            continue;
          }
          BOOST_LOG(info) << "[UMBRA-VOLUME] PC volume back to "sv << back_to << '%';
        } else {
          each_program(*device, [&](const std::string &session, const std::string &program, ISimpleAudioVolume &volume) {
            if (session == s.session && SUCCEEDED(volume.SetMasterVolume(s.level, nullptr))) {
              BOOST_LOG(info) << "[UMBRA-VOLUME] "sv << program << " back to "sv << back_to << '%';
            }
          });
        }
      }
      save_state(left);
    }

    /** Set what is asked for on the device in use, once per device and per mixer entry. */
    void apply(IMMDeviceEnumerator &devices, const request_t &request, std::vector<saved_t> &saved, std::set<std::string> &done) {
      com_t<IMMDevice> device;
      wchar_t *raw_id = nullptr;
      if (FAILED(devices.GetDefaultAudioEndpoint(eRender, eConsole, device.put())) || FAILED(device->GetId(&raw_id))) {
        return;
      }
      const auto id = take(raw_id);
      // A level that an earlier crash left in the file is the older one: it stays the one to go back to.
      const auto remember = [&](const std::string &session, float level) {
        const bool known = std::any_of(saved.begin(), saved.end(), [&](const saved_t &s) {
          return s.device == id && s.session == session;
        });
        if (!known) {
          saved.push_back({id, session, level});
          save_state(saved);  // before the change, so that a crash in between is covered
        }
      };

      if (request.volume && !done.contains(id)) {
        com_t<IAudioEndpointVolume> volume;
        float before = 0;
        if (open_volume(*device, volume) && SUCCEEDED(volume->GetMasterVolumeLevelScalar(&before))) {
          remember({}, before);
          const auto status = volume->SetMasterVolumeLevelScalar((float) *request.volume / 100, nullptr);
          BOOST_LOG(info) << "[UMBRA-VOLUME] PC volume "sv << std::lround(before * 100) << "% -> "sv << *request.volume
                          << "% on "sv << id << (SUCCEEDED(status) ? ""sv : " FAILED"sv);
          done.insert(id);
        }
      }
      if (request.programs.empty()) {
        return;
      }
      each_program(*device, [&](const std::string &session, const std::string &program, ISimpleAudioVolume &volume) {
        const auto wanted = request.programs.find(program);
        float before = 0;
        if (wanted == request.programs.end() || done.contains(session) || FAILED(volume.GetMasterVolume(&before))) {
          return;
        }
        remember(session, before);
        const auto status = volume.SetMasterVolume((float) wanted->second / 100, nullptr);
        BOOST_LOG(info) << "[UMBRA-VOLUME] "sv << program << ' ' << std::lround(before * 100) << "% -> "sv
                        << wanted->second << '%' << (SUCCEEDED(status) ? ""sv : " FAILED"sv);
        done.insert(session);
      });
    }

    void run(const request_t request) {
      com_init_t com;
      com_t<IMMDeviceEnumerator> devices;
      if (!open_enumerator(devices)) {
        BOOST_LOG(warning) << "[UMBRA-VOLUME] no audio device enumerator; volume left as it is"sv;
        return;
      }
      auto saved = load_state();
      std::set<std::string> done;
      std::unique_lock guard(lock);
      wake.wait(guard, [] {
        return ready || !running;
      });
      while (running) {
        guard.unlock();
        apply(*devices, request, saved, done);
        guard.lock();
        // Programs start, and the device can change, during the stream.
        wake.wait_for(guard, 1s, [] {
          return !running;
        });
      }
      guard.unlock();
      restore(saved);
    }
  }  // namespace

  bool supported() {
    return true;
  }

  // session_started() and sessions_stopped() are called one at a time (the first and the last session), so only
  // the flags need the lock; the worker thread object does not.
  void session_started(const request_t &request) {
    if (request.empty() || worker.joinable()) {
      return;
    }
    {
      std::lock_guard guard(lock);
      running = true;
    }
    worker = std::thread {run, request};
  }

  void sink_ready() {
    {
      std::lock_guard guard(lock);
      ready = true;
    }
    wake.notify_all();
  }

  void sessions_stopped() {
    {
      std::lock_guard guard(lock);
      running = false;
      ready = false;
    }
    wake.notify_all();
    if (worker.joinable()) {
      worker.join();
    }
  }

  void revert_leftovers() {
    // On a thread of its own: the caller's COM apartment is not ours to choose.
    std::thread {[] {
      com_init_t com;
      restore(load_state());
    }}.join();
  }

  std::string list() {
    std::string out;
    std::thread {[&out] {
      com_init_t com;
      com_t<IMMDeviceEnumerator> devices;
      if (!open_enumerator(devices)) {
        return;
      }
      com_t<IMMDevice> current;
      com_t<IAudioEndpointVolume> volume;
      float level = 0;
      if (SUCCEEDED(devices->GetDefaultAudioEndpoint(eRender, eConsole, current.put())) && open_volume(*current, volume) &&
          SUCCEEDED(volume->GetMasterVolumeLevelScalar(&level))) {
        out += "volume " + std::to_string(std::lround(level * 100)) + '\n';
      }
      com_t<IMMDeviceCollection> all;
      UINT count = 0;
      if (FAILED(devices->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, all.put())) || FAILED(all->GetCount(&count))) {
        return;
      }
      std::map<std::string, long> programs;
      for (UINT i = 0; i < count; ++i) {
        com_t<IMMDevice> device;
        if (FAILED(all->Item(i, device.put()))) {
          continue;
        }
        each_program(*device, [&](const std::string &, const std::string &program, ISimpleAudioVolume &session) {
          float now = 0;
          if (!program.empty() && SUCCEEDED(session.GetMasterVolume(&now))) {
            programs.emplace(program, std::lround(now * 100));
          }
        });
      }
      for (const auto &[program, now] : programs) {
        out += "program " + std::to_string(now) + ' ' + program + '\n';
      }
    }}.join();
    return out;
  }
#else
  bool supported() {
    return false;
  }

  void session_started(const request_t &) {
  }

  void sink_ready() {
  }

  void sessions_stopped() {
  }

  void revert_leftovers() {
  }

  std::string list() {
    return {};
  }
#endif
}  // namespace stream_volume
