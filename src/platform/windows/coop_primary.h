/**
 * @file src/platform/windows/coop_primary.h
 * @brief Umbra: keeps a co-op pane's virtual display the primary one while its session runs, and its program in front.
 */
#pragma once

#include <string>

namespace coop_primary {
  /**
   * @brief Watch the primary display from now on and give it back to @p display when a program takes it away.
   * @param streaming Is a client streaming right now? Must take no lock that the caller of stop() may hold.
   * @param display GDI name of the co-op pane's virtual display, e.g. \\.\DISPLAY5. Empty for an ordinary stream: the
   *                screens are left alone then, and only its program is brought to the front, on the main screen.
   * @param resumed The program is running already: a player comes back in another layout.
   * @param program A window that filled the display before it was rebuilt (full_screen_program()): it is taken along.
   */
  void start(std::wstring display, bool (*streaming)(), bool resumed = false, void *program = nullptr);

  /** @brief The window (HWND) of the program that fills @p display, or nullptr. */
  void *full_screen_program(const std::wstring &display);

  /** @brief Stop watching. Returns once the watcher has ended; harmless when none runs. */
  void stop();
}  // namespace coop_primary
