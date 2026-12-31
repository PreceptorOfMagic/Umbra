/**
 * @file src/platform/windows/coop_primary.cpp
 * @brief Umbra: keeps a co-op pane's virtual display the primary one while its session runs.
 *
 * Making the display primary once, before the app starts, is not enough. Steam has a "Preferred Display" setting for
 * Big Picture (Big Picture > Settings > Display) and switches the PRIMARY display itself when Big Picture opens: seen
 * about 3 s after Umbra's own switch (2026-12-30). Big Picture and every game started from it are then on the PC's own
 * screen, and the player sees an empty desktop.
 *
 * And the program has to be IN FRONT. Windows does not let a program that a service started take the focus from the
 * window somebody used last, so on a PC that was just in use Big Picture opened on the co-op display behind the focus:
 * it was in the picture, and no controller did anything in it, because Steam reads controllers only while it is in
 * front (user report 2026-12-29 "pressing anything on the controller"; reproduced 2026-12-31 with a browser-like window
 * in front: D-pad presses changed nothing, and everything once the window was in front).
 */
// standard includes
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cwctype>
#include <mutex>
#include <stop_token>
#include <thread>

// platform includes
#include <windows.h>
#include <dwmapi.h>
#include <tlhelp32.h>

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
    /** How long after a start the program may take to open its full-screen window (a cold Steam: 20 s and more). */
    constexpr auto FRONT_TIME_START = 90s;
    /** The same when a player comes back to a running one. */
    constexpr auto FRONT_TIME_RESUME = 20s;
    /** Windows may refuse; it is not asked for ever. */
    constexpr int MAX_FRONT_TRIES = 6;
    /** It has to stay in front that long: Windows still moves windows about in the first seconds of a start. */
    constexpr auto SETTLE_TIME = 5s;
    /** A game that was running before the start: Big Picture still comes, and lies down on it ~7 s later. */
    constexpr auto SETTLE_TIME_GAME = 30s;
    /** A program that does not follow to the rebuilt display after so many half seconds stays where it is. */
    constexpr int MAX_FOLLOW_TRIES = 20;

    std::mutex control_mutex;
    std::jthread watcher;

    struct window_search_t {
      std::wstring display;
      HWND ignore = nullptr;
      HWND found = nullptr;
      HWND steam = nullptr;  ///< Big Picture, lying above everything else that was found
    };

    std::wstring program_path(DWORD pid) {
      const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
      if (!process) {
        return {};
      }
      wchar_t path[1024];
      DWORD length = ARRAYSIZE(path);
      const bool known = QueryFullProcessImageNameW(process, 0, path, &length);
      CloseHandle(process);
      return known ? std::wstring {path, length} : std::wstring {};
    }

    bool is_program(const std::wstring &path, const wchar_t *name) {
      const auto slash = path.rfind(L'\\');
      return slash != std::wstring::npos && _wcsicmp(path.c_str() + slash + 1, name) == 0;
    }

    bool is_steam_window(HWND window) {
      DWORD pid = 0;
      GetWindowThreadProcessId(window, &pid);
      return is_program(program_path(pid), L"steamwebhelper.exe");
    }

    /** A game Steam started: it lies in a Steam library, or Steam is its parent (a game added to Steam by hand). */
    bool is_steam_game(HWND window) {
      DWORD pid = 0;
      GetWindowThreadProcessId(window, &pid);
      auto path = program_path(pid);
      std::transform(path.begin(), path.end(), path.begin(), towlower);
      if (path.find(L"\\steamapps\\common\\") != std::wstring::npos) {
        return true;
      }
      DWORD parent = 0;
      const HANDLE list = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
      if (list == INVALID_HANDLE_VALUE) {
        return false;
      }
      PROCESSENTRY32W entry {};
      entry.dwSize = sizeof(entry);
      for (BOOL more = Process32FirstW(list, &entry); more; more = Process32NextW(list, &entry)) {
        if (entry.th32ProcessID == pid) {
          parent = entry.th32ParentProcessID;
          break;
        }
      }
      CloseHandle(list);
      return parent && is_program(program_path(parent), L"steam.exe");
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

    bool is_shell_window(HWND window) {
      wchar_t name[64] {};
      GetClassNameW(window, name, ARRAYSIZE(name));
      return window == GetShellWindow() || !wcscmp(name, L"Progman") || !wcscmp(name, L"WorkerW") || !wcscmp(name, L"Shell_TrayWnd");
    }

    bool is_on(HWND window, const std::wstring &display) {
      MONITORINFOEXW monitor {};
      monitor.cbSize = sizeof(monitor);
      return GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor) && display == monitor.szDevice;
    }

    /** The topmost real program that fills the display: no overlay, no wallpaper, nothing hidden by Windows. */
    BOOL CALLBACK find_full_screen(HWND window, LPARAM param) {
      auto &search = *reinterpret_cast<window_search_t *>(param);
      if (!IsWindowVisible(window) || (window == search.ignore && !is_steam_game(window)) || IsIconic(window) || !IsWindowEnabled(window) || is_shell_window(window) || !is_on(window, search.display) ||
          (GetWindowLongPtrW(window, GWL_EXSTYLE) & (WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW))) {
        return TRUE;
      }
      DWORD cloaked = 0;
      if (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) {
        return TRUE;
      }
      MONITORINFO monitor {};
      monitor.cbSize = sizeof(monitor);
      RECT r;
      if (!GetWindowRect(window, &r) || !GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor) ||
          r.left > monitor.rcMonitor.left || r.top > monitor.rcMonitor.top || r.right < monitor.rcMonitor.right || r.bottom < monitor.rcMonitor.bottom) {
        return TRUE;
      }
      // A GAME UNDER BIG PICTURE. Ending a session leaves a running game alone, and the next one opens Big Picture again,
      // above it: Steam's waiting picture, black with a turning logo, for as long as the game is not in front, and no
      // button does anything (2026-12-31). Then the game is the program, also when it was in front before the start.
      // Only a game: a browser in full screen under Big Picture is not what the player asked for.
      if (!search.steam && is_steam_window(window)) {
        search.steam = window;
        return TRUE;
      }
      if (search.steam && !is_steam_game(window)) {
        return TRUE;
      }
      search.found = window;
      return FALSE;
    }

    /** The program that belongs in front on the display, or nullptr while it is still starting. */
    HWND streamed_program(window_search_t &search) {
      EnumWindows(find_full_screen, reinterpret_cast<LPARAM>(&search));
      return search.found ? search.found : search.steam;
    }

    bool to_front(HWND window) {
      SetForegroundWindow(window);
      if (GetForegroundWindow() == window) {
        return true;
      }
      // Windows' rule against stealing the focus: whoever shares the input of the window in front may hand it on.
      const HWND front = GetForegroundWindow();
      const DWORD thread = front && !IsHungAppWindow(front) ? GetWindowThreadProcessId(front, nullptr) : 0;
      if (thread && AttachThreadInput(GetCurrentThreadId(), thread, TRUE)) {
        SetForegroundWindow(window);
        AttachThreadInput(GetCurrentThreadId(), thread, FALSE);
        if (GetForegroundWindow() == window) {
          return true;
        }
      }
      // A tap on Alt lifts it too.
      INPUT alt[2] {};
      alt[0].type = alt[1].type = INPUT_KEYBOARD;
      alt[0].ki.wVk = alt[1].ki.wVk = VK_MENU;
      alt[1].ki.dwFlags = KEYEVENTF_KEYUP;
      SendInput(1, &alt[0], sizeof(INPUT));
      SetForegroundWindow(window);
      SendInput(1, &alt[1], sizeof(INPUT));
      return GetForegroundWindow() == window;
    }

    /** @return true when nothing is left to do: the program that fills the co-op display has the focus. */
    bool focus_program(const std::wstring &display, HWND before, HWND ignore, int &tries, bool &game) {
      const HWND front = GetForegroundWindow();
      window_search_t search {display, ignore};
      const HWND program = streamed_program(search);
      if (!program) {
        return false;  // still starting
      }
      game = is_steam_game(program);
      if (front == program) {
        return true;
      }
      const bool game_below = search.found && search.steam;
      // The window in use before the start gives way, also on the co-op display: with the PC's monitor off that is the only
      // screen, and everything moves there. Anything else on it is in use now, a sign-in window for example.
      if (front && front != before && !is_shell_window(front) && is_on(front, display) && !(game_below && front == search.steam)) {
        return false;
      }
      if (tries >= MAX_FRONT_TRIES) {
        return true;
      }
      tries++;
      const bool ok = to_front(program);
      BOOST_LOG(info) << (game_below ? "Steam's Big Picture lay above the running game; bringing the game to the front: "sv : "The streamed program was not in front, where Steam ignores controllers; bringing it there: "sv) << (ok ? "ok"sv : "Windows refused"sv);
      return ok;
    }

    /** @return true when nothing is left to do: the program fills the display again, or will not. */
    bool follow(HWND program, const std::wstring &display, const DEVMODEW &mode, int &tries) {
      RECT r;
      if (!IsWindow(program) || !GetWindowRect(program, &r)) {
        return true;
      }
      const RECT screen {mode.dmPosition.x, mode.dmPosition.y, mode.dmPosition.x + (LONG) mode.dmPelsWidth, mode.dmPosition.y + (LONG) mode.dmPelsHeight};
      if (EqualRect(&r, &screen)) {
        if (tries) {
          BOOST_LOG(info) << "Co-op: the running program moved along to the rebuilt virtual display"sv;
        }
        return true;
      }
      if (tries++ == MAX_FOLLOW_TRIES) {
        BOOST_LOG(warning) << "Co-op: the running program did not follow to the rebuilt virtual display"sv;
        return true;
      }
      if (IsIconic(program)) {
        ShowWindowAsync(program, SW_RESTORE);
      }
      SetWindowPos(program, nullptr, screen.left, screen.top, screen.right - screen.left, screen.bottom - screen.top, SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
      return false;
    }

    void watch(std::stop_token stop, std::wstring display, bool (*streaming)(), HWND program, HWND before, HWND ignore) {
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

      const bool co_op = !display.empty();
      const auto connect_until = std::chrono::steady_clock::now() + CONNECT_TIME;
      int corrections = 0;
      std::chrono::steady_clock::time_point watch_windows_until {};
      auto front_until = std::chrono::steady_clock::now() + FRONT_TIME_START;
      int front_tries = 0, follow_tries = 0;
      bool settling = false, game = false;
      bool was_streaming = false, streamed = false;
      while (pause(500ms)) {
        const bool now_streaming = streaming();
        if (now_streaming && !was_streaming && streamed) {  // the player is back; somebody may have used this PC meanwhile
          front_until = std::chrono::steady_clock::now() + FRONT_TIME_RESUME;
          front_tries = 0;
          settling = false;
          before = GetForegroundWindow();
          ignore = nullptr;  // it may be the running program itself
        }
        was_streaming = now_streaming;
        streamed = streamed || now_streaming;
        if (std::chrono::steady_clock::now() > connect_until && !now_streaming) {
          continue;
        }
        const auto primary = VDISPLAY::getPrimaryDisplay();
        if (!co_op) {
          display = primary;  // programs open there; it may change while a virtual display comes up
        }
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
        if (primary == display && program && follow(program, display, mode, follow_tries)) {
          program = nullptr;
        }
        if (primary == display && std::chrono::steady_clock::now() < front_until && focus_program(display, before, ignore, front_tries, game) && !settling) {
          settling = true;
          front_until = std::min(front_until, std::chrono::steady_clock::now() + (game ? SETTLE_TIME_GAME : SETTLE_TIME));
        }
      }
    }
  }  // namespace

  void *full_screen_program(const std::wstring &display) {
    const auto before = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);  // the caller's thread
    window_search_t search {display};
    const HWND program = streamed_program(search);
    SetThreadDpiAwarenessContext(before);
    return program;
  }

  void start(std::wstring display, bool (*streaming)(), bool resumed, void *program) {
    std::lock_guard lock {control_mutex};
    watcher = {};  // ends an earlier one first
    const HWND before = GetForegroundWindow();
    // A first start: what was in front is not the program, even if it fills the screen.
    watcher = std::jthread {watch, std::move(display), streaming, static_cast<HWND>(program), before, resumed ? nullptr : before};
  }

  void stop() {
    std::lock_guard lock {control_mutex};
    watcher = {};
  }
}  // namespace coop_primary
