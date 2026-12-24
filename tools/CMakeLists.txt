cmake_minimum_required(VERSION 3.20)

project(sunshine_tools)

include_directories(${CMAKE_SOURCE_DIR})

# Umbra: give a helper program its name, publisher and version (tool_info.rc.in). project() above has cleared PROJECT_VERSION here.
function(umbra_tool_info TOOL_NAME TOOL_DESCRIPTION)
    set(PROJECT_VERSION ${CMAKE_PROJECT_VERSION})
    if(NOT PROJECT_VERSION MATCHES "^([0-9]+)[.]([0-9]+)[.]([0-9]+)")
        message(FATAL_ERROR "No version for ${TOOL_NAME}: '${PROJECT_VERSION}'")
    endif()
    set(PROJECT_VERSION_MAJOR ${CMAKE_MATCH_1})
    set(PROJECT_VERSION_MINOR ${CMAKE_MATCH_2})
    set(PROJECT_VERSION_PATCH ${CMAKE_MATCH_3})
    configure_file(${CMAKE_CURRENT_FUNCTION_LIST_DIR}/tool_info.rc.in ${CMAKE_CURRENT_BINARY_DIR}/${TOOL_NAME}-info.rc @ONLY)
    target_sources(${TOOL_NAME} PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/${TOOL_NAME}-info.rc)
endfunction()

add_executable(dxgi-info dxgi.cpp)
set_target_properties(dxgi-info PROPERTIES CXX_STANDARD 23)
target_link_libraries(dxgi-info
        ${CMAKE_THREAD_LIBS_INIT}
        dxgi
        ${PLATFORM_LIBRARIES})
target_compile_options(dxgi-info PRIVATE ${SUNSHINE_COMPILE_OPTIONS})

add_executable(audio-info audio.cpp utils.cpp)
set_target_properties(audio-info PROPERTIES CXX_STANDARD 23)
target_link_libraries(audio-info
        ${Boost_LIBRARIES}
        ${CMAKE_THREAD_LIBS_INIT}
        ksuser
        ${PLATFORM_LIBRARIES})
target_compile_options(audio-info PRIVATE ${SUNSHINE_COMPILE_OPTIONS})

add_executable(sunshinesvc sunshinesvc.cpp)
set_target_properties(sunshinesvc PROPERTIES CXX_STANDARD 23)
target_link_libraries(sunshinesvc
        ${CMAKE_THREAD_LIBS_INIT}
        wtsapi32
        ${PLATFORM_LIBRARIES})
target_compile_options(sunshinesvc PRIVATE ${SUNSHINE_COMPILE_OPTIONS})

# Eclipse Link — compatibility-named host companion (pad bridge, audio-cable visibility, agent gate).
# Built and installed with Umbra so uninstalling Umbra removes it too, and a
# second host gets it by installing Umbra rather than by copying a hand-built
# tree of scripts. ViGEmClient is the same vendored copy sunshine itself uses.
add_executable(aurora-link
        ${CMAKE_SOURCE_DIR}/src/aurora_link/main.cpp
        ${CMAKE_SOURCE_DIR}/src/aurora_link/cable.cpp
        ${CMAKE_SOURCE_DIR}/src/aurora_link/pad.cpp
        ${CMAKE_SOURCE_DIR}/src/aurora_link/rename.cpp
        ${CMAKE_SOURCE_DIR}/src/aurora_link/mic.cpp
        ${CMAKE_SOURCE_DIR}/src/aurora_link/audio_default.cpp
        ${CMAKE_SOURCE_DIR}/src/aurora_link/session.cpp
        ${CMAKE_SOURCE_DIR}/third-party/ViGEmClient/src/ViGEmClient.cpp)
set_target_properties(aurora-link PROPERTIES CXX_STANDARD 23)
target_include_directories(aurora-link PRIVATE
        ${CMAKE_SOURCE_DIR}/src/aurora_link
        ${CMAKE_SOURCE_DIR}/third-party/ViGEmClient/include)
target_compile_definitions(aurora-link PRIVATE ERROR_INVALID_DEVICE_OBJECT_PARAMETER=650L)
target_link_libraries(aurora-link
        ${CMAKE_THREAD_LIBS_INIT}
        setupapi
        ws2_32
        ole32
        propsys
        shlwapi
        opus       # already a dependency of sunshine itself; the mic host decodes with it
        ${PLATFORM_LIBRARIES})
target_compile_options(aurora-link PRIVATE ${SUNSHINE_COMPILE_OPTIONS})

umbra_tool_info(dxgi-info "Umbra display and graphics card information")
umbra_tool_info(audio-info "Umbra audio device information")
umbra_tool_info(sunshinesvc "Umbra Host Service")
umbra_tool_info(aurora-link "Umbra Eclipse Link")
