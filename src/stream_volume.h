/**
 * @file src/stream_volume.h
 * @brief Umbra: the volume this PC has while it streams, and that of single programs, on the client's request.
 *
 * WHY. A PC used at a desk is often set to 50 %, and then streams at 50 %. Eclipse sends the levels it keeps for
 * this PC with /launch and /resume: umbraVolume=0..100 (the Windows volume slider) and
 * umbraAppVolumes=name.exe:0..100|name.exe:0..100 (the volume mixer).
 *
 * WHAT. Each level is set ONCE, when the stream's audio device is in use and when a listed program first plays
 * sound there; after that the slider is the user's. When the last client disconnects, what was changed goes back.
 * The old levels are also kept in a file, so a crash does not leave them changed: revert_leftovers() at start.
 *
 * Windows keeps a program's mixer level per audio device. A listed program that has closed before the stream ends
 * has no mixer entry left to put back; its next start on that device begins at the streaming level.
 */
#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace stream_volume {
  /** serverinfo `UmbraCaps` bit: umbraVolume / umbraAppVolumes on /launch and /resume, and GET /umbravolume. */
  constexpr int CAP_STREAM_VOLUME = 64;

  struct request_t {
    std::optional<int> volume;  ///< percent
    std::map<std::string, int> programs;  ///< lower-case executable name -> percent

    bool empty() const {
      return !volume && programs.empty();
    }
  };

  /** Read the two launch arguments; anything malformed is left out. */
  request_t parse(std::string_view volume, std::string_view programs);

  /** Can this platform do it? */
  bool supported();

  /** The first client of a stream connected with this request. */
  void session_started(const request_t &request);

  /** The stream's audio device is now the one in use; levels are not touched before this. */
  void sink_ready();

  /** The last client disconnected: put back whatever was changed. */
  void sessions_stopped();

  /** At start: put back what a crash left changed. */
  void revert_leftovers();

  /** For GET /umbravolume: "volume N" and one "program N name.exe" line per program with a mixer entry. */
  std::string list();
}  // namespace stream_volume
