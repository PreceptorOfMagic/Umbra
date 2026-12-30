/**
 * @file src/platform/windows/coop_primary.cpp
 * @brief Umbra: keeps a co-op pane's virtual display the primary one while its session runs.
 *
 * Making the display primary once, before the app starts, is not enough. Steam has a "Preferred Display" setting for
 * Big Picture (Big Picture > Settings > Display) and switches the PRIMARY display itself when Big Picture opens: seen
 * about 3 s after Umbra's own switch (2026-12-30). Big Picture and every game started from it are then on the PC's own
 * screen, and the player sees an empty desktop.
 */
// standard includes
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <stop_token>
#include <thread>

// platform includes
#include <windows.h>

// local includes
#include "coop_primary.h"
#include "src/logging.h"
#include "misc.h"
#include "utils.h"
#include "virtual_display.h"

using namespace std::literals;

namespace coop_primary {
  namespace {
    /** A program that takes the primary display back again and again wins: two programs must not fight over it. */
    constexpr int MAX_CORRECTIONS = 3;
    /** How long after a correction Big Picture's window is looked for on the other screens. */
    constexpr auto WINDOW_WATCH = 15s;
    /** Time for the client to connect after the launch. Later on, a session that nobody is streaming leaves the
     *  screens to whoever sits at the PC. */
    constexpr auto CONNECT_TIME = 60s;

    std::mutex control_mutex;
    std::jthread watcher;

    struct window_search_t {
      std::wstring display;
      HWND found = nullptr;
    };

    bool is_steam_window(HWND window) {
      DWORD pid = 0;
      GetWindowThreadProcessId(window, &pid);
      const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
      if (!process) {
        return false;
      }
      wchar_t path[1024];
      DWORD length = ARRAYSIZE(path);
      const bool known = QueryFullProcessImageNameW(process, 0, path, &length);
      CloseHandle(process);
      if (!known) {
        return false;
      }
      const wchar_t *name = wcsrchr(path, L'\\');
      return name && _wcsicmp(name + 1, L"steamwebhelper.exe") == 0;
    }

    /** Big Picture = a window of Steam that covers a whole screen. Its title depends on Steam's language. */
    BOOL CALLBACK find_big_picture(HWND window, LPARAM param) {
      auto &search = *reinterpret_cast<window_search_t *>(param);
      if (!IsWindowVisible(window) || IsIconic(window)) {
        return TRUE;
      }
      MONITORINFOEXW monitor {};
      monitor.cbSize = sizeof(monitor);
      RECT r;
      if (!GetWindowRect(window, &r) || !GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor) ||
          search.display == monitor.szDevice || !EqualRect(&r, &monitor.rcMonitor) || !is_steam_window(window)) {
        return TRUE;
      }
      search.found = window;
      return FALSE;
    }

    void move_big_picture(const std::wstring &display) {
      window_search_t search {display};
      EnumWindows(find_big_picture, reinterpret_cast<LPARAM>(&search));
      if (!search.found) {
        return;
      }
      DEVMODEW mode {};
      mode.dmSize = sizeof(mode);
      if (!EnumDisplaySettingsW(display.c_str(), ENUM_CURRENT_SETTINGS, &mode)) {
        return;
      }
      // Asynchronous: a Steam that hangs must not hang the watcher, which the end of the session waits for.
      const bool moved = SetWindowPos(search.found, nullptr, mode.dmPosition.x, mode.dmPosition.y, (int) mode.dmPelsWidth, (int) mode.dmPelsHeight, SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
      BOOST_LOG(info) << "Co-op: moving Steam's full-screen window to the virtual display: "sv << (moved ? "ok"sv : "FAILED"sv);
    }

    void watch(std::stop_token stop, std::wstring display, bool (*streaming)()) {
      SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);  // window and screen sizes in real pixels

      std::mutex wait_mutex;
      std::condition_variable_any wake;
      const auto pause = [&](std::chrono::milliseconds time) {
        std::unique_lock lock {wait_mutex};
        wake.wait_for(lock, stop, time, [] {
          return false;
        });
        return !stop.stop_requested();
      };

      const auto connect_until = std::chrono::steady_clock::now() + CONNECT_TIME;
      int corrections = 0;
      std::chrono::steady_clock::time_point watch_windows_until {};
      while (pause(500ms)) {
        if (std::chrono::steady_clock::now() > connect_until && !streaming()) {
          continue;
        }
        const auto primary = VDISPLAY::getPrimaryDisplay();
        DEVMODEW mode {};
        mode.dmSize = sizeof(mode);
        if (primary.empty() || !EnumDisplaySettingsW(display.c_str(), ENUM_CURRENT_SETTINGS, &mode) || mode.dmPelsWidth == 0) {
          continue;  // the screens are changing right now, or the virtual display is gone
        }
        if (primary != display) {
          if (corrections == MAX_CORRECTIONS) {
            BOOST_LOG(warning) << "Co-op: "sv << platf::to_utf8(primary) << " was made the primary display again; leaving it. "
                               << "If Big Picture opens there, set its Settings > Display > Preferred Display to None."sv;
            return;
          }
          corrections++;
          const bool ok = VDISPLAY::setPrimaryDisplay(display.c_str());
          BOOST_LOG(info) << "Co-op: a program made "sv << platf::to_utf8(primary) << " the primary display; making the virtual display it again: "sv
                          << (ok ? "ok"sv : "FAILED"sv);
          watch_windows_until = std::chrono::steady_clock::now() + WINDOW_WATCH;
        } else if (std::chrono::steady_clock::now() < watch_windows_until) {
          move_big_picture(display);
        }
      }
    }
  }  // namespace

  void start(std::wstring display, bool (*streaming)()) {
    std::lock_guard lock {control_mutex};
    watcher = {};  // ends an earlier one first
    watcher = std::jthread {watch, std::move(display), streaming};
  }

  void stop() {
    std::lock_guard lock {control_mutex};
    watcher = {};
  }
}  // namespace coop_primary
