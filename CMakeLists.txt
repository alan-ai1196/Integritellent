cmake_minimum_required(VERSION 3.26)

project(Integritellent LANGUAGES C CXX)

# =========================
# Tooling / IDE friendliness
# =========================
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Generate compile_commands.json to improve IntelliSense/Go-to-definition correctness & speed.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Reduce MSVC IntelliSense load for external headers.
if (MSVC)
  add_compile_options(
    /utf-8
    /external:W0
    /external:anglebrackets
  )
endif()

set(AW_ROOT_DIR "${CMAKE_CURRENT_LIST_DIR}")

option(AW_ENABLE_SANITIZERS "Enable sanitizers (clang only)" OFF)
option(AW_BUILD_CEF_SHELL "Build the CEF reference shell targets" OFF)
option(AW_FETCH_CEF "Fetch CEF as part of configure/build flows" OFF)
option(AW_BUILD_HEADLESS_SHELL "Build the headless shell and core runner targets" ON)

# =========================
# Version / build info
# =========================
set(AW_VERSION_FILE "${AW_ROOT_DIR}/VERSION")
if (EXISTS "${AW_VERSION_FILE}")
  file(READ "${AW_VERSION_FILE}" INTEGRITELLENT_VERSION_STR)
else()
  set(INTEGRITELLENT_VERSION_STR "0.0.0")
endif()
string(STRIP "${INTEGRITELLENT_VERSION_STR}" INTEGRITELLENT_VERSION_STR)
if (INTEGRITELLENT_VERSION_STR STREQUAL "")
  set(INTEGRITELLENT_VERSION_STR "0.0.0")
endif()

find_package(Git QUIET)
set(INTEGRITELLENT_GIT_SHA_SHORT "unknown")
if (GIT_FOUND)
  execute_process(
    COMMAND "${GIT_EXECUTABLE}" -C "${AW_ROOT_DIR}" rev-parse --short HEAD
    RESULT_VARIABLE AW_GIT_RESULT
    OUTPUT_VARIABLE AW_GIT_OUTPUT
    ERROR_QUIET
    OUTPUT_STRIP_TRAILING_WHITESPACE
  )
  if (AW_GIT_RESULT EQUAL 0 AND NOT AW_GIT_OUTPUT STREQUAL "")
    set(INTEGRITELLENT_GIT_SHA_SHORT "${AW_GIT_OUTPUT}")
  endif()
endif()

string(TIMESTAMP INTEGRITELLENT_BUILD_TIMESTAMP_UTC "%Y-%m-%dT%H:%M:%SZ" UTC)
if (CMAKE_BUILD_TYPE)
  set(INTEGRITELLENT_BUILD_CONFIG "${CMAKE_BUILD_TYPE}")
else()
  set(INTEGRITELLENT_BUILD_CONFIG "unknown")
endif()

# =========================
# CEF location / optionality
# =========================
set(AW_CEF_ROOT "" CACHE PATH "Path to extracted CEF binary distribution root (third_party/cef)")
if (AW_CEF_ROOT STREQUAL "")
  set(AW_CEF_ROOT "${AW_ROOT_DIR}/third_party/cef")
endif()

set(AW_CEF_AVAILABLE OFF)
set(AW_CEF_VERSION "not-built")
if (EXISTS "${AW_CEF_ROOT}/include/cef_version.h")
  set(AW_CEF_AVAILABLE ON)
  file(STRINGS "${AW_CEF_ROOT}/include/cef_version.h" AW_CEF_VERSION_DEFINE REGEX "^#define CEF_VERSION \"[^\"]+\"")
  if (AW_CEF_VERSION_DEFINE)
    string(REGEX REPLACE "^#define CEF_VERSION \"([^\"]+)\"$" "\\1" AW_CEF_VERSION "${AW_CEF_VERSION_DEFINE}")
  else()
    set(AW_CEF_VERSION "available")
  endif()
elseif (AW_BUILD_CEF_SHELL)
  message(WARNING "AW_BUILD_CEF_SHELL=ON but CEF was not found at '${AW_CEF_ROOT}'. CEF shell targets will be skipped.")
endif()

# =========================
# Generated headers
# =========================
set(AW_GENERATED_SRC_DIR "${CMAKE_BINARY_DIR}/generated/src")
file(MAKE_DIRECTORY "${AW_GENERATED_SRC_DIR}/util")
configure_file(
  "${AW_ROOT_DIR}/engine/util/build_info_generated.h.in"
  "${AW_GENERATED_SRC_DIR}/util/build_info_generated.h"
  @ONLY
)

# =========================
# MSVC runtime
# =========================
# Use DLL runtime (/MD, /MDd) to match CEF + vcpkg typical linkage.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")

# =========================
# Output layout
# =========================
# You said: build outputs expected under out/build/bin/Debug.
set(AW_OUTPUT_DIR "${CMAKE_BINARY_DIR}/bin")
foreach(cfg Debug Release RelWithDebInfo MinSizeRel)
  string(TOUPPER "${cfg}" cfg_u)
  set("CMAKE_RUNTIME_OUTPUT_DIRECTORY_${cfg_u}" "${AW_OUTPUT_DIR}/${cfg}")
endforeach()

# =========================
# Dependencies (vcpkg)
# =========================
find_package(fmt CONFIG REQUIRED)
find_package(spdlog CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(unofficial-sqlite3 CONFIG REQUIRED)
find_package(unofficial-sodium CONFIG REQUIRED)
find_package(LibArchive REQUIRED)

set(AW_SODIUM_TARGET unofficial-sodium::sodium)

function(aw_apply_common_includes target)
  target_include_directories(${target}
    PUBLIC
      "${AW_ROOT_DIR}/engine"
  )
endfunction()

add_library(integri_shell_api INTERFACE)
target_include_directories(integri_shell_api INTERFACE "${AW_ROOT_DIR}/engine")

file(GLOB INTEGRI_CONTRACT_SOURCES CONFIGURE_DEPENDS
  "${AW_ROOT_DIR}/engine/contracts/*.cc"
  "${AW_ROOT_DIR}/engine/contracts/*.h"
  "${AW_ROOT_DIR}/engine/contracts/capability/*.cc"
  "${AW_ROOT_DIR}/engine/contracts/capability/*.h"
)
file(GLOB INTEGRI_POLICY_SOURCES CONFIGURE_DEPENDS
  "${AW_ROOT_DIR}/engine/policy/*.cc"
  "${AW_ROOT_DIR}/engine/policy/*.h"
)
file(GLOB INTEGRI_RUNTIME_SOURCES CONFIGURE_DEPENDS
  "${AW_ROOT_DIR}/engine/runtime/*.cc"
  "${AW_ROOT_DIR}/engine/runtime/*.h"
)
file(GLOB INTEGRI_UTIL_SOURCES CONFIGURE_DEPENDS
  "${AW_ROOT_DIR}/engine/util/*.cc"
  "${AW_ROOT_DIR}/engine/util/*.h"
)
file(GLOB INTEGRI_AUDIT_SOURCES CONFIGURE_DEPENDS
  "${AW_ROOT_DIR}/engine/audit/*.cc"
  "${AW_ROOT_DIR}/engine/audit/*.h"
)
file(GLOB INTEGRI_STORAGE_SOURCES CONFIGURE_DEPENDS
  "${AW_ROOT_DIR}/engine/store/*.cc"
  "${AW_ROOT_DIR}/engine/store/*.h"
)
file(GLOB INTEGRI_CORE_INTEGRATION_SOURCES CONFIGURE_DEPENDS
  "${AW_ROOT_DIR}/engine/integrations/*.cc"
  "${AW_ROOT_DIR}/engine/integrations/*.h"
)
set(INTEGRI_LIVE_SHELL_SOURCES
  "${AW_ROOT_DIR}/engine/app/live_browser_manager.cc"
  "${AW_ROOT_DIR}/engine/app/live_browser_manager.h"
)
file(GLOB INTEGRI_HEADLESS_SHELL_SOURCES CONFIGURE_DEPENDS
  "${AW_ROOT_DIR}/shells/headless-shell/*.cc"
  "${AW_ROOT_DIR}/shells/headless-shell/*.h"
)
set(INTEGRI_RUNNER_SUPPORT_SOURCES
  "${AW_ROOT_DIR}/tools/runner-common/runner_support.cc"
  "${AW_ROOT_DIR}/tools/runner-common/runner_support.h"
)
set(INTEGRI_RUNNER_SHARED_SOURCES
  ${INTEGRI_RUNNER_SUPPORT_SOURCES}
  "${AW_ROOT_DIR}/tools/runner-common/world_state_selfcheck.cc"
  "${AW_ROOT_DIR}/tools/runner-common/world_state_selfcheck.h"
  "${AW_ROOT_DIR}/tools/runner-common/world_events_selfcheck.cc"
  "${AW_ROOT_DIR}/tools/runner-common/world_events_selfcheck.h"
)

add_library(integri_contracts STATIC ${INTEGRI_CONTRACT_SOURCES})
aw_apply_common_includes(integri_contracts)
target_link_libraries(integri_contracts PUBLIC nlohmann_json::nlohmann_json)

add_library(integri_policy STATIC ${INTEGRI_POLICY_SOURCES})
aw_apply_common_includes(integri_policy)
target_link_libraries(integri_policy PUBLIC integri_contracts nlohmann_json::nlohmann_json)

add_library(integri_runtime STATIC ${INTEGRI_RUNTIME_SOURCES})
aw_apply_common_includes(integri_runtime)
target_link_libraries(integri_runtime PUBLIC integri_contracts nlohmann_json::nlohmann_json)

add_library(integri_util STATIC ${INTEGRI_UTIL_SOURCES})
aw_apply_common_includes(integri_util)
target_include_directories(integri_util PRIVATE "${AW_GENERATED_SRC_DIR}")
target_link_libraries(integri_util PUBLIC nlohmann_json::nlohmann_json spdlog::spdlog fmt::fmt ${AW_SODIUM_TARGET} LibArchive::LibArchive)

add_library(integri_audit STATIC ${INTEGRI_AUDIT_SOURCES})
aw_apply_common_includes(integri_audit)
target_link_libraries(integri_audit
  PUBLIC
    integri_util
    nlohmann_json::nlohmann_json
    spdlog::spdlog
)

add_library(integri_storage STATIC ${INTEGRI_STORAGE_SOURCES})
aw_apply_common_includes(integri_storage)
target_link_libraries(integri_storage
  PUBLIC
    integri_util
    nlohmann_json::nlohmann_json
    unofficial::sqlite3::sqlite3
    spdlog::spdlog
    fmt::fmt
)

add_library(integri_core_integrations STATIC ${INTEGRI_CORE_INTEGRATION_SOURCES})
aw_apply_common_includes(integri_core_integrations)
target_link_libraries(integri_core_integrations
  PUBLIC
    integri_contracts
    integri_policy
    integri_runtime
    integri_audit
    integri_storage
    integri_util
    nlohmann_json::nlohmann_json
    spdlog::spdlog
    fmt::fmt
)

add_library(integri_live_shell STATIC ${INTEGRI_LIVE_SHELL_SOURCES})
aw_apply_common_includes(integri_live_shell)
target_link_libraries(integri_live_shell PUBLIC integri_shell_api nlohmann_json::nlohmann_json spdlog::spdlog)

set(INTEGRI_APP_SUPPORT_SOURCES
  "${AW_ROOT_DIR}/engine/app/capability_handler_deps.h"
  "${AW_ROOT_DIR}/engine/app/ipc_response.cc"
  "${AW_ROOT_DIR}/engine/app/ipc_response.h"
  "${AW_ROOT_DIR}/engine/app/operation_manager.cc"
  "${AW_ROOT_DIR}/engine/app/operation_manager.h"
  "${AW_ROOT_DIR}/engine/app/capability_registry_query.cc"
  "${AW_ROOT_DIR}/engine/app/capability_registry_query.h"
  "${AW_ROOT_DIR}/engine/app/capability_registry_support.cc"
  "${AW_ROOT_DIR}/engine/app/capability_registry_support.h"
  "${AW_ROOT_DIR}/engine/app/plugin_registry_policy_projection.cc"
  "${AW_ROOT_DIR}/engine/app/plugin_registry_policy_projection.h"
  "${AW_ROOT_DIR}/engine/app/plugin_registry_query.cc"
  "${AW_ROOT_DIR}/engine/app/plugin_registry_query.h"
  "${AW_ROOT_DIR}/engine/app/policy_runtime_support.cc"
  "${AW_ROOT_DIR}/engine/app/policy_runtime_support.h"
  "${AW_ROOT_DIR}/engine/app/collab_invoke_capabilities.cc"
  "${AW_ROOT_DIR}/engine/app/collab_invoke_capabilities.h"
  "${AW_ROOT_DIR}/engine/app/settings_update_capabilities.cc"
  "${AW_ROOT_DIR}/engine/app/settings_update_capabilities.h"
  "${AW_ROOT_DIR}/engine/app/world_state_service.cc"
  "${AW_ROOT_DIR}/engine/app/world_state_service.h"
  "${AW_ROOT_DIR}/engine/app/agent_state_query.cc"
  "${AW_ROOT_DIR}/engine/app/agent_state_query.h"
  "${AW_ROOT_DIR}/engine/app/event_stream_query.cc"
  "${AW_ROOT_DIR}/engine/app/event_stream_query.h"
  "${AW_ROOT_DIR}/engine/app/storage_gc_command.cc"
  "${AW_ROOT_DIR}/engine/app/storage_gc_command.h"
  "${AW_ROOT_DIR}/engine/app/storage_governance_query.cc"
  "${AW_ROOT_DIR}/engine/app/storage_governance_query.h"
  "${AW_ROOT_DIR}/engine/app/sync_capability_queries.cc"
  "${AW_ROOT_DIR}/engine/app/sync_capability_queries.h"
  "${AW_ROOT_DIR}/engine/app/ui_settings_query.cc"
  "${AW_ROOT_DIR}/engine/app/ui_settings_query.h"
)
add_library(integri_app_support STATIC ${INTEGRI_APP_SUPPORT_SOURCES})
aw_apply_common_includes(integri_app_support)
target_link_libraries(integri_app_support
  PUBLIC
    integri_contracts
    integri_core_integrations
    integri_audit
    integri_util
    nlohmann_json::nlohmann_json
)

set(INTEGRI_BRIDGE_CORE_SOURCES
  "${AW_ROOT_DIR}/engine/bridge/actions.cc"
  "${AW_ROOT_DIR}/engine/bridge/actions.h"
  "${AW_ROOT_DIR}/engine/bridge/interactables.cc"
  "${AW_ROOT_DIR}/engine/bridge/interactables.h"
  "${AW_ROOT_DIR}/engine/bridge/risk_policy.cc"
  "${AW_ROOT_DIR}/engine/bridge/risk_policy.h"
  "${AW_ROOT_DIR}/engine/bridge/snapshot.cc"
  "${AW_ROOT_DIR}/engine/bridge/snapshot.h"
)
add_library(integri_bridge_core STATIC ${INTEGRI_BRIDGE_CORE_SOURCES})
aw_apply_common_includes(integri_bridge_core)
target_link_libraries(integri_bridge_core
  PUBLIC
    integri_shell_api
    integri_util
    nlohmann_json::nlohmann_json
)

if (AW_BUILD_HEADLESS_SHELL)
  add_library(integri_headless_shell STATIC ${INTEGRI_HEADLESS_SHELL_SOURCES})
  aw_apply_common_includes(integri_headless_shell)
  target_link_libraries(integri_headless_shell
    PUBLIC
      integri_shell_api
      integri_live_shell
      nlohmann_json::nlohmann_json
  )

  add_executable(IntegritellentRunnerCore
    tools/runner-core/core_main.cc
  )
  target_sources(IntegritellentRunnerCore PRIVATE ${INTEGRI_RUNNER_SHARED_SOURCES})
  target_include_directories(IntegritellentRunnerCore PRIVATE
    "${AW_GENERATED_SRC_DIR}"
    "${AW_ROOT_DIR}/tools"
    "${AW_ROOT_DIR}/engine"
  )
  target_compile_definitions(IntegritellentRunnerCore PRIVATE
    INTEGRITELLENT_BUILD_CONFIG="$<CONFIG>"
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
  )
  target_compile_options(IntegritellentRunnerCore PRIVATE
    $<$<CXX_COMPILER_ID:MSVC>:/W4 /permissive->
  )
  target_link_libraries(IntegritellentRunnerCore PRIVATE
    integri_contracts
    integri_policy
    integri_runtime
    integri_util
    integri_audit
    integri_storage
    integri_core_integrations
    integri_live_shell
    integri_app_support
    integri_headless_shell
    spdlog::spdlog
    fmt::fmt
    nlohmann_json::nlohmann_json
    unofficial::sqlite3::sqlite3
    ${AW_SODIUM_TARGET}
  )
endif()

# =========================
# CEF package discovery
# =========================
list(PREPEND CMAKE_MODULE_PATH "${AW_ROOT_DIR}/cmake")

if (AW_BUILD_CEF_SHELL AND AW_CEF_AVAILABLE)
  # Configure CEF to use DLL runtime library (to match our project setting)
  set(CEF_RUNTIME_LIBRARY_FLAG "/MD" CACHE STRING "Use DLL runtime library" FORCE)

  find_package(CEF REQUIRED)

  # Keep a consistent name used below
  set(CEF_ROOT "${AW_CEF_ROOT}")

  ADD_LOGICAL_TARGET("libcef_lib" "${CEF_LIB_DEBUG}" "${CEF_LIB_RELEASE}")

  add_subdirectory("${CEF_ROOT}/libcef_dll" "${CMAKE_BINARY_DIR}/cef_wrapper")

  if (TARGET libcef_dll_wrapper)
    target_include_directories(libcef_dll_wrapper PRIVATE
      "${CEF_ROOT}"
    )
  endif()
endif()

# =========================
# CEF Targets
# =========================
if (AW_BUILD_CEF_SHELL AND AW_CEF_AVAILABLE)
add_library(integri_cef_adapters STATIC
  shells/cef-shell/cef_browser_surface.cc
  shells/cef-shell/cef_browser_surface.h
  shells/cef-shell/cef_json.cc
  shells/cef-shell/cef_json.h
  shells/cef-shell/cef_task_runner.cc
  shells/cef-shell/cef_task_runner.h
  shells/cef-shell/devtools_client.cc
  shells/cef-shell/devtools_client.h
)
aw_apply_common_includes(integri_cef_adapters)
target_include_directories(integri_cef_adapters PRIVATE "${AW_ROOT_DIR}/shells")
target_include_directories(integri_cef_adapters SYSTEM PRIVATE "${AW_CEF_ROOT}")
target_compile_definitions(integri_cef_adapters PRIVATE
  UNICODE
  _UNICODE
  NOMINMAX
  WIN32_LEAN_AND_MEAN
)
target_compile_options(integri_cef_adapters PRIVATE
  $<$<CXX_COMPILER_ID:MSVC>:/W4 /permissive->
)
target_link_libraries(integri_cef_adapters
  PUBLIC
    integri_shell_api
    integri_util
    nlohmann_json::nlohmann_json
    spdlog::spdlog
)

set(INTEGRI_CEF_SHARED_SOURCES
  shells/cef-shell/scheme_handler.cc
  shells/cef-shell/scheme_handler.h
  engine/app/agent_action_command.cc
  engine/app/agent_action_command.h
  shells/cef-shell/agent_action_invoke_capability.cc
  shells/cef-shell/agent_action_invoke_capability.h
  engine/app/agent_replay_command.cc
  engine/app/agent_replay_command.h
  engine/app/agent_audit_config_command.cc
  engine/app/agent_audit_config_command.h
  shells/cef-shell/async_builtin_capability_queries.cc
  shells/cef-shell/async_builtin_capability_queries.h
  shells/cef-shell/async_builtin_capability_invokes.cc
  shells/cef-shell/async_builtin_capability_invokes.h
  shells/cef-shell/plugin_invoke_capabilities.cc
  shells/cef-shell/plugin_invoke_capabilities.h
  shells/cef-shell/ipc_desktop_graph_handler.cc
  shells/cef-shell/ipc_desktop_graph_handler.h
  shells/cef-shell/sync_capability_invoke.h
  shells/cef-shell/sync_capability_query_invoke.cc
  shells/cef-shell/sync_capability_query_invoke.h
  shells/cef-shell/ipc_capability_handler.cc
  shells/cef-shell/ipc_capability_handler.h
  shells/cef-shell/ipc_handler_support.cc
  shells/cef-shell/ipc_handler_support.h
  shells/cef-shell/workspace_layout.cc
  shells/cef-shell/workspace_layout.h
)

add_library(integri_cef_shared STATIC ${INTEGRI_CEF_SHARED_SOURCES})
aw_apply_common_includes(integri_cef_shared)
target_include_directories(integri_cef_shared PRIVATE "${AW_GENERATED_SRC_DIR}" "${AW_ROOT_DIR}/shells")
target_include_directories(integri_cef_shared SYSTEM PRIVATE "${AW_CEF_ROOT}")
target_compile_definitions(integri_cef_shared PRIVATE
  UNICODE
  _UNICODE
  NOMINMAX
  WIN32_LEAN_AND_MEAN
)
target_compile_options(integri_cef_shared PRIVATE
  $<$<CXX_COMPILER_ID:MSVC>:/W4 /permissive->
)
target_link_libraries(integri_cef_shared
  PUBLIC
    integri_contracts
    integri_policy
    integri_runtime
    integri_util
    integri_audit
    integri_storage
    integri_core_integrations
    integri_live_shell
    integri_app_support
    integri_bridge_core
    integri_cef_adapters
    nlohmann_json::nlohmann_json
    spdlog::spdlog
    fmt::fmt
    unofficial::sqlite3::sqlite3
    ${AW_SODIUM_TARGET}
)

set(INTEGRI_CEF_APP_SOURCES
  shells/cef-shell/app_main.cc
  shells/cef-shell/offline_cache_manager.cc
  shells/cef-shell/offline_cache_manager.h
  shells/cef-shell/snapshotter.cc
  shells/cef-shell/snapshotter.h
  shells/cef-shell/win/main_window.cc
  shells/cef-shell/win/main_window.h
  shells/cef-shell/win/layout.cc
  shells/cef-shell/workspace_layout.cc
  shells/cef-shell/workspace_layout.h
  shells/cef-shell/client_app.cc
  shells/cef-shell/client_handler.cc
  shells/cef-shell/ipc_live_browser_handler.cc
  shells/cef-shell/ipc_live_browser_handler.h
  shells/cef-shell/ipc_share_template_handler.cc
  shells/cef-shell/ipc_share_template_handler.h
  shells/cef-shell/ipc_snapshot_handler.cc
  shells/cef-shell/ipc_snapshot_handler.h
  shells/cef-shell/ipc_workspace_handler.cc
  shells/cef-shell/ipc_workspace_handler.h
  shells/cef-shell/ipc_env_handler.cc
  shells/cef-shell/ipc_env_handler.h
  shells/cef-shell/ipc_infrastructure_handler.cc
  shells/cef-shell/ipc_infrastructure_handler.h
  shells/cef-shell/ipc_settings_plugin_storage_handler.cc
  shells/cef-shell/ipc_settings_plugin_storage_handler.h
  shells/cef-shell/ipc_router.cc
)
list(REMOVE_ITEM INTEGRI_CEF_APP_SOURCES ${INTEGRI_CEF_SHARED_SOURCES})
add_executable(Integritellent WIN32 ${INTEGRI_CEF_APP_SOURCES})

set(INTEGRI_CEF_RUNNER_SOURCES
  shells/cef-shell/runner_main.cc
)
list(REMOVE_ITEM INTEGRI_CEF_RUNNER_SOURCES ${INTEGRI_CEF_SHARED_SOURCES})
list(APPEND INTEGRI_CEF_RUNNER_SOURCES ${INTEGRI_RUNNER_SUPPORT_SOURCES})
add_executable(IntegritellentRunner ${INTEGRI_CEF_RUNNER_SOURCES})

# =========================
# Include directories
# =========================
# Your own code (fast to parse) -> PRIVATE
target_include_directories(Integritellent PRIVATE
  "${AW_GENERATED_SRC_DIR}"
  "${AW_ROOT_DIR}/shells"
  "${AW_ROOT_DIR}/engine"
)

target_include_directories(IntegritellentRunner PRIVATE
  "${AW_GENERATED_SRC_DIR}"
  "${AW_ROOT_DIR}/shells"
  "${AW_ROOT_DIR}/tools"
  "${AW_ROOT_DIR}/engine"
)

# Third-party headers (large, slow) -> SYSTEM to reduce IntelliSense overhead.
target_include_directories(Integritellent SYSTEM PRIVATE
  "${AW_CEF_ROOT}"
)

target_include_directories(IntegritellentRunner SYSTEM PRIVATE
  "${AW_CEF_ROOT}"
)

# =========================
# Compile definitions
# =========================
target_compile_definitions(Integritellent PRIVATE
  INTEGRITELLENT_BUILD_CONFIG="$<CONFIG>"
  UNICODE
  _UNICODE
  NOMINMAX
  WIN32_LEAN_AND_MEAN
)

target_compile_definitions(IntegritellentRunner PRIVATE
  INTEGRITELLENT_BUILD_CONFIG="$<CONFIG>"
  UNICODE
  _UNICODE
  NOMINMAX
  WIN32_LEAN_AND_MEAN
)

# =========================
# Link libraries
# =========================
target_link_libraries(Integritellent PRIVATE
  integri_cef_shared
  libcef_dll_wrapper
  libcef_lib
  ${CEF_STANDARD_LIBS}
  spdlog::spdlog
  fmt::fmt
  nlohmann_json::nlohmann_json
  unofficial::sqlite3::sqlite3
  ${AW_SODIUM_TARGET}
  Comdlg32
  Shell32
)

target_link_libraries(IntegritellentRunner PRIVATE
  integri_cef_shared
  libcef_dll_wrapper
  libcef_lib
  ${CEF_STANDARD_LIBS}
  ws2_32
  Version
  spdlog::spdlog
  fmt::fmt
  nlohmann_json::nlohmann_json
  unofficial::sqlite3::sqlite3
  ${AW_SODIUM_TARGET}
)

# =========================
# Compiler options
# =========================
target_compile_options(Integritellent PRIVATE
  $<$<CXX_COMPILER_ID:MSVC>:/W4 /permissive->
)

target_compile_options(IntegritellentRunner PRIVATE
  $<$<CXX_COMPILER_ID:MSVC>:/W4 /permissive->
)

# =========================
# Debugger working directory
# =========================
set_target_properties(Integritellent PROPERTIES
  VS_DEBUGGER_WORKING_DIRECTORY "${AW_ROOT_DIR}"
)

# =========================
# Runtime sync (CEF binaries/resources)
# =========================
set(AW_OUT_CFG_DIR "${AW_OUTPUT_DIR}/$<CONFIG>")

# Copy the entire config-specific binary directory (includes subdirs like swiftshader/).
add_custom_command(TARGET Integritellent POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E echo "Sync CEF binaries from: ${CEF_BINARY_DIR}"
  COMMAND ${CMAKE_COMMAND} -E copy_directory
          "${CEF_BINARY_DIR}"
          "${AW_OUT_CFG_DIR}"
  VERBATIM
)

add_custom_command(TARGET IntegritellentRunner POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E echo "Sync CEF binaries from: ${CEF_BINARY_DIR}"
  COMMAND ${CMAKE_COMMAND} -E copy_directory
          "${CEF_BINARY_DIR}"
          "${AW_OUT_CFG_DIR}"
  VERBATIM
)

# Copy resources to bin/<Config> (pak files + locales).
if (EXISTS "${CEF_RESOURCE_DIR}")
  add_custom_command(TARGET Integritellent POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E echo "Sync CEF resources from: ${CEF_RESOURCE_DIR}"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CEF_RESOURCE_DIR}"
            "${AW_OUT_CFG_DIR}"
    VERBATIM
  )

  # FIXED: Ensure AW_OUT_CFG_DIR is a proper argument to copy_directory (was malformed before).
  add_custom_command(TARGET IntegritellentRunner POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E echo "Sync CEF resources from: ${CEF_RESOURCE_DIR}"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CEF_RESOURCE_DIR}"
            "${AW_OUT_CFG_DIR}"
    VERBATIM
  )
endif()

# Backward compatibility: keep old app exe name for one release cycle.
add_custom_command(TARGET Integritellent POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "$<TARGET_FILE:Integritellent>"
          "$<TARGET_FILE_DIR:Integritellent>/AgenticWorkspace.exe"
  VERBATIM
)
endif()
