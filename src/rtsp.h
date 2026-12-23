/**
 * @file src/rtsp.h
 * @brief Declarations for RTSP streaming.
 */
#pragma once

// standard includes
#include <atomic>
#include <memory>
#include <list>

// local includes
#include "crypto.h"
#include "stream_volume.h"
#include "thread_safe.h"
#ifdef APOLLO_BETA_PROFILE
#include "beta_profile.h"
#endif

#ifdef _WIN32
  #include <windows.h>
#endif

// Resolve circular dependencies
namespace stream {
  struct session_t;
}

namespace rtsp_stream {
  constexpr auto RTSP_SETUP_PORT = 21;

  struct launch_session_t {
    uint32_t id;
#ifdef APOLLO_BETA_PROFILE
    beta_profile::lease_t beta_profile;
#endif

    crypto::aes_t gcm_key;
    crypto::aes_t iv;

    std::string av_ping_payload;
    uint32_t control_connect_data;

    std::string device_name;
    std::string unique_id;
    crypto::PERM perm;

    bool input_only;
    bool host_audio;
    int width;
    int height;
    int fps;
    int gcmap;
    int surround_info;
    std::string surround_params;
    bool enable_hdr;
    bool aurora_gpu_hevc = false;
    // Umbra: this launch is one pane of an Eclipse co-op session (umbraCoop=1), so the co-op-only
    // encoder tuning applies to it and to nothing else (video::config_t::umbra_coop).
    bool umbra_coop = false;
    // Umbra: the client asked for the host's physical monitor(s) off while it streams (umbraMonitorOff=1,
    // host_monitor.h). Implies the virtual display.
    bool host_monitor_off = false;
    // Umbra: umbraVolume / umbraAppVolumes (stream_volume.h).
    stream_volume::request_t volume;
    // Umbra wired pin (wired_pin.h): the launch's source address and the client's own cards.
    std::string client_address;
    std::string wired_mac;
    std::vector<std::string> own_macs;
    std::vector<std::string> own_ips;
    bool enable_sops;
    bool virtual_display;
    uint32_t scale_factor;

    std::optional<crypto::cipher::gcm_t> rtsp_cipher;
    std::string rtsp_url_scheme;
    uint32_t rtsp_iv_counter;

    std::list<crypto::command_entry_t> client_do_cmds;
    std::list<crypto::command_entry_t> client_undo_cmds;

  #ifdef _WIN32
    GUID display_guid{};
  #endif
  };

  void launch_session_raise(std::shared_ptr<launch_session_t> launch_session);

  /**
   * @brief Clear state for the specified launch session.
   * @param launch_session_id The ID of the session to clear.
   */
  void launch_session_clear(uint32_t launch_session_id);

  /**
   * @brief Get the number of active sessions.
   * @return Count of active sessions.
   */
  int session_count();

  std::shared_ptr<stream::session_t>
  find_session(const std::string_view& uuid);

  std::list<std::string>
  get_all_session_uuids();

  /**
   * @brief Terminates all running streaming sessions.
   */
  void terminate_sessions();

  /**
   * @brief Runs the RTSP server loop.
   */
  void start();
}  // namespace rtsp_stream
