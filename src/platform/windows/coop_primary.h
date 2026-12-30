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
   * @param display GDI name of the co-op pane's virtual display, e.g. \\.\DISPLAY5.
   */
  void start(std::wstring display, bool (*streaming)());

  /** @brief Stop watching. Returns once the watcher has ended; harmless when none runs. */
  void stop();
}  // namespace coop_primary
