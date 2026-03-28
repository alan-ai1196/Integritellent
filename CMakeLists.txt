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
# Generated headers
# =========================
set(AW_GENERATED_SRC_DIR "${CMAKE_BINARY_DIR}/generated/src")
file(MAKE_DIRECTORY "${AW_GENERATED_SRC_DIR}/util")
configure_file(
  "${AW_ROOT_DIR}/src/util/build_info_generated.h.in"
  "${AW_GENERATED_SRC_DIR}/util/build_info_generated.h"
  @ONLY
)

# =========================
# CEF location / optionality
# =========================
set(AW_CEF_ROOT "" CACHE PATH "Path to extracted CEF binary distribution root (third_party/cef)")
if (AW_CEF_ROOT STREQUAL "")
  set(AW_CEF_ROOT "${AW_ROOT_DIR}/third_party/cef")
endif()

set(AW_CEF_AVAILABLE OFF)
if (EXISTS "${AW_CEF_ROOT}/include/cef_version.h")
  set(AW_CEF_AVAILABLE ON)
elseif (AW_BUILD_CEF_SHELL)
  message(WARNING "AW_BUILD_CEF_SHELL=ON but CEF was not found at '${AW_CEF_ROOT}'. CEF shell targets will be skipped.")
endif()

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

function(aw_apply_common_includes target)
  target_include_directories(${target}
    PUBLIC
      "${AW_ROOT_DIR}/engine"
      "${AW_ROOT_DIR}/src"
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
  "${AW_ROOT_DIR}/src/util/*.cc"
  "${AW_ROOT_DIR}/src/util/*.h"
)
list(REMOVE_ITEM INTEGRI_UTIL_SOURCES
  "${AW_ROOT_DIR}/src/util/build_info.cc"
  "${AW_ROOT_DIR}/src/util/build_info.h"
  "${AW_ROOT_DIR}/src/util/app_paths.cc"
  "${AW_ROOT_DIR}/src/util/app_paths.h"
)
file(GLOB INTEGRI_STORAGE_SOURCES CONFIGURE_DEPENDS
  "${AW_ROOT_DIR}/src/store/*.cc"
  "${AW_ROOT_DIR}/src/store/*.h"
)
list(APPEND INTEGRI_STORAGE_SOURCES
  "${AW_ROOT_DIR}/src/audit/action_log.cc"
  "${AW_ROOT_DIR}/src/audit/action_log.h"
)
file(GLOB INTEGRI_CORE_INTEGRATION_SOURCES CONFIGURE_DEPENDS
  "${AW_ROOT_DIR}/src/integrations/*.cc"
  "${AW_ROOT_DIR}/src/integrations/*.h"
)
list(REMOVE_ITEM INTEGRI_CORE_INTEGRATION_SOURCES
  "${AW_ROOT_DIR}/src/integrations/snapshotter.cc"
  "${AW_ROOT_DIR}/src/integrations/snapshotter.h"
  "${AW_ROOT_DIR}/src/integrations/support_bundle.cc"
  "${AW_ROOT_DIR}/src/integrations/support_bundle.h"
  "${AW_ROOT_DIR}/src/integrations/template_share.cc"
  "${AW_ROOT_DIR}/src/integrations/template_share.h"
)
set(INTEGRI_LIVE_SHELL_SOURCES
  "${AW_ROOT_DIR}/src/app/live_browser_manager.cc"
  "${AW_ROOT_DIR}/src/app/live_browser_manager.h"
)
file(GLOB INTEGRI_HEADLESS_SHELL_SOURCES CONFIGURE_DEPENDS
  "${AW_ROOT_DIR}/shells/headless-shell/*.cc"
  "${AW_ROOT_DIR}/shells/headless-shell/*.h"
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
target_link_libraries(integri_util PUBLIC nlohmann_json::nlohmann_json spdlog::spdlog fmt::fmt bcrypt)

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
    integri_storage
    integri_util
    nlohmann_json::nlohmann_json
    spdlog::spdlog
    fmt::fmt
)

add_library(integri_live_shell STATIC ${INTEGRI_LIVE_SHELL_SOURCES})
aw_apply_common_includes(integri_live_shell)
target_link_libraries(integri_live_shell PUBLIC integri_shell_api nlohmann_json::nlohmann_json spdlog::spdlog)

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
    src/runner/core_main.cc
  )
  target_include_directories(IntegritellentRunnerCore PRIVATE
    "${AW_GENERATED_SRC_DIR}"
    "${AW_ROOT_DIR}/engine"
    "${AW_ROOT_DIR}/src"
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
    integri_storage
    integri_core_integrations
    integri_live_shell
    integri_headless_shell
    spdlog::spdlog
    fmt::fmt
    nlohmann_json::nlohmann_json
    unofficial::sqlite3::sqlite3
    bcrypt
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
add_executable(Integritellent WIN32
  engine/contracts/action_envelope.cc
  engine/contracts/action_envelope.h
  engine/contracts/capability/builtin_capability_metadata.cc
  engine/contracts/capability/builtin_capability_metadata.h
  engine/contracts/discovery_report.cc
  engine/contracts/discovery_report.h
  engine/contracts/envelope.cc
  engine/contracts/envelope.h
  engine/contracts/capability_descriptor.cc
  engine/contracts/capability_descriptor.h
  engine/contracts/command_descriptor.cc
  engine/contracts/command_descriptor.h
  engine/contracts/context_action_descriptor.cc
  engine/contracts/context_action_descriptor.h
  engine/contracts/plugin_manifest.cc
  engine/contracts/plugin_manifest.h
  engine/contracts/settings_descriptor.cc
  engine/contracts/settings_descriptor.h
  engine/policy/policy_decision.cc
  engine/policy/policy_decision.h
  engine/policy/policy_subject_descriptor.cc
  engine/policy/policy_subject_descriptor.h
  engine/runtime/capability_registry.cc
  engine/runtime/capability_registry.h
  engine/runtime/command_registry.cc
  engine/runtime/command_registry.h
  engine/runtime/context_action_registry.cc
  engine/runtime/context_action_registry.h
  engine/runtime/settings_registry.cc
  engine/runtime/settings_registry.h
  src/app/main.cc
  src/app/offline_cache_manager.cc
  src/app/offline_cache_manager.h
  src/app/operation_manager.cc
  src/app/operation_manager.h
  src/app/live_browser_manager.cc
  src/app/live_browser_manager.h
  src/app/win/main_window.cc
  src/app/win/main_window.h
  src/app/win/layout.cc
  src/app/workspace_layout.cc
  src/app/workspace_layout.h
  src/app/cef/client_app.cc
  src/app/cef/client_handler.cc
  src/app/cef/ipc_desktop_graph_handler.cc
  src/app/cef/ipc_desktop_graph_handler.h
  src/app/cef/ipc_live_browser_handler.cc
  src/app/cef/ipc_live_browser_handler.h
  src/app/cef/ipc_share_template_handler.cc
  src/app/cef/ipc_share_template_handler.h
  src/app/cef/ipc_snapshot_handler.cc
  src/app/cef/ipc_snapshot_handler.h
  src/app/cef/ipc_workspace_handler.cc
  src/app/cef/ipc_workspace_handler.h
  src/app/cef/agent_state_query.cc
  src/app/cef/agent_state_query.h
  src/app/cef/agent_action_command.cc
  src/app/cef/agent_action_command.h
  src/app/cef/agent_action_invoke_capability.cc
  src/app/cef/agent_action_invoke_capability.h
  src/app/cef/agent_replay_command.cc
  src/app/cef/agent_replay_command.h
  src/app/cef/agent_audit_config_command.cc
  src/app/cef/agent_audit_config_command.h
  src/app/cef/async_builtin_capability_queries.cc
  src/app/cef/async_builtin_capability_queries.h
  src/app/cef/async_builtin_capability_invokes.cc
  src/app/cef/async_builtin_capability_invokes.h
  src/app/cef/capability_registry_query.cc
  src/app/cef/capability_registry_query.h
  src/app/cef/capability_registry_support.cc
  src/app/cef/capability_registry_support.h
  src/app/cef/collab_invoke_capabilities.cc
  src/app/cef/collab_invoke_capabilities.h
  src/app/cef/event_stream_query.cc
  src/app/cef/event_stream_query.h
  src/app/cef/plugin_registry_query.cc
  src/app/cef/plugin_registry_query.h
  src/app/cef/plugin_invoke_capabilities.cc
  src/app/cef/plugin_invoke_capabilities.h
  src/app/cef/plugin_registry_policy_projection.cc
  src/app/cef/plugin_registry_policy_projection.h
  src/app/cef/policy_runtime_support.cc
  src/app/cef/policy_runtime_support.h
  src/app/cef/settings_update_capabilities.cc
  src/app/cef/settings_update_capabilities.h
  src/app/cef/sync_capability_invoke.h
  src/app/cef/sync_capability_query_invoke.cc
  src/app/cef/sync_capability_query_invoke.h
  src/app/cef/sync_capability_queries.cc
  src/app/cef/sync_capability_queries.h
  src/app/cef/ui_settings_query.cc
  src/app/cef/ui_settings_query.h
  src/app/cef/storage_governance_query.cc
  src/app/cef/storage_governance_query.h
  src/app/cef/storage_gc_command.cc
  src/app/cef/storage_gc_command.h
  src/app/cef/ipc_capability_handler.cc
  src/app/cef/ipc_capability_handler.h
  src/app/cef/ipc_env_handler.cc
  src/app/cef/ipc_env_handler.h
  src/app/cef/ipc_infrastructure_handler.cc
  src/app/cef/ipc_infrastructure_handler.h
  src/app/cef/ipc_handler_support.cc
  src/app/cef/ipc_handler_support.h
  src/app/cef/ipc_settings_plugin_storage_handler.cc
  src/app/cef/ipc_settings_plugin_storage_handler.h
  src/app/cef/scheme_handler.cc
  src/app/cef/ipc_router.cc
  shells/cef-shell/cef_browser_surface.cc
  shells/cef-shell/cef_browser_surface.h
  shells/cef-shell/cef_json.cc
  shells/cef-shell/cef_json.h
  shells/headless-shell/headless_browser_surface.cc
  shells/headless-shell/headless_browser_surface.h
  shells/headless-shell/headless_live_browser_host.cc
  shells/headless-shell/headless_live_browser_host.h
  shells/headless-shell/headless_shell_services.cc
  shells/headless-shell/headless_shell_services.h
  src/bridge/devtools_client.cc
  src/bridge/devtools_client.h
  src/bridge/snapshot.cc
  src/bridge/snapshot.h
  src/bridge/interactables.cc
  src/bridge/interactables.h
  src/bridge/actions.cc
  src/bridge/actions.h
  src/bridge/risk_policy.cc
  src/bridge/risk_policy.h
  src/integrations/log_indexer.cc
  src/integrations/log_indexer.h
  src/integrations/log_indexer_service.cc
  src/integrations/log_indexer_service.h
  src/integrations/snapshotter.cc
  src/integrations/snapshotter.h
  src/integrations/support_bundle.cc
  src/integrations/support_bundle.h
  src/integrations/storage_governance.cc
  src/integrations/storage_governance.h
  src/integrations/agent_runtime.cc
  src/integrations/agent_runtime.h
  src/integrations/collab_runtime.cc
  src/integrations/collab_runtime.h
  src/integrations/collab_command_service.cc
  src/integrations/collab_command_service.h
  src/integrations/collab_query_service.cc
  src/integrations/collab_query_service.h
  src/integrations/collab_session_registry.cc
  src/integrations/collab_session_registry.h
  src/integrations/ui_settings_schema.cc
  src/integrations/ui_settings_schema.h
  src/integrations/plugin_runtime.cc
  src/integrations/plugin_runtime.h
  src/integrations/template_share.cc
  src/integrations/template_share.h
  src/integrations/snapshot_payload.cc
  src/integrations/snapshot_payload.h
  src/integrations/workspace_snapshot.cc
  src/integrations/workspace_snapshot.h
  src/audit/action_log.cc
  src/audit/action_log.h
  src/util/app_paths.cc
  src/util/app_paths.h
  src/util/fs.cc
  src/util/fs.h
  src/util/runtime_paths.cc
  src/util/runtime_paths.h
  src/util/build_info.cc
  src/util/build_info.h
  src/util/json.cc
  src/util/json.h
  src/util/json_canon.cc
  src/util/json_canon.h
  src/util/hash.cc
  src/util/hash.h
  src/store/store_db.cc
  src/store/store_db.h
  src/store/store_api.cc
  src/store/store_api.h
  src/store/dtos.h
  src/store/store_seed.cc
  src/store/store_seed.h
  src/store/store_worker.cc
  src/store/store_worker.h
)

add_executable(IntegritellentRunner
  engine/contracts/action_envelope.cc
  engine/contracts/action_envelope.h
  engine/contracts/capability/builtin_capability_metadata.cc
  engine/contracts/capability/builtin_capability_metadata.h
  engine/contracts/discovery_report.cc
  engine/contracts/discovery_report.h
  engine/contracts/envelope.cc
  engine/contracts/envelope.h
  engine/contracts/capability_descriptor.cc
  engine/contracts/capability_descriptor.h
  engine/contracts/command_descriptor.cc
  engine/contracts/command_descriptor.h
  engine/contracts/context_action_descriptor.cc
  engine/contracts/context_action_descriptor.h
  engine/contracts/plugin_manifest.cc
  engine/contracts/plugin_manifest.h
  engine/contracts/settings_descriptor.cc
  engine/contracts/settings_descriptor.h
  engine/policy/policy_decision.cc
  engine/policy/policy_decision.h
  engine/policy/policy_subject_descriptor.cc
  engine/policy/policy_subject_descriptor.h
  engine/runtime/capability_registry.cc
  engine/runtime/capability_registry.h
  engine/runtime/command_registry.cc
  engine/runtime/command_registry.h
  engine/runtime/context_action_registry.cc
  engine/runtime/context_action_registry.h
  engine/runtime/settings_registry.cc
  engine/runtime/settings_registry.h
  src/runner/main.cc
  src/app/cef/scheme_handler.cc
  src/app/operation_manager.cc
  src/app/operation_manager.h
  src/app/live_browser_manager.cc
  src/app/live_browser_manager.h
  src/app/cef/agent_state_query.cc
  src/app/cef/agent_state_query.h
  src/app/cef/agent_action_command.cc
  src/app/cef/agent_action_command.h
  src/app/cef/agent_action_invoke_capability.cc
  src/app/cef/agent_action_invoke_capability.h
  src/app/cef/agent_replay_command.cc
  src/app/cef/agent_replay_command.h
  src/app/cef/agent_audit_config_command.cc
  src/app/cef/agent_audit_config_command.h
  src/app/cef/async_builtin_capability_queries.cc
  src/app/cef/async_builtin_capability_queries.h
  src/app/cef/async_builtin_capability_invokes.cc
  src/app/cef/async_builtin_capability_invokes.h
  src/app/cef/capability_registry_query.cc
  src/app/cef/capability_registry_query.h
  src/app/cef/capability_registry_support.cc
  src/app/cef/capability_registry_support.h
  src/app/cef/collab_invoke_capabilities.cc
  src/app/cef/collab_invoke_capabilities.h
  src/app/cef/event_stream_query.cc
  src/app/cef/event_stream_query.h
  src/app/cef/plugin_registry_query.cc
  src/app/cef/plugin_registry_query.h
  src/app/cef/plugin_invoke_capabilities.cc
  src/app/cef/plugin_invoke_capabilities.h
  src/app/cef/plugin_registry_policy_projection.cc
  src/app/cef/plugin_registry_policy_projection.h
  src/app/cef/policy_runtime_support.cc
  src/app/cef/policy_runtime_support.h
  src/app/cef/settings_update_capabilities.cc
  src/app/cef/settings_update_capabilities.h
  src/app/cef/sync_capability_invoke.h
  src/app/cef/sync_capability_query_invoke.cc
  src/app/cef/sync_capability_query_invoke.h
  src/app/cef/sync_capability_queries.cc
  src/app/cef/sync_capability_queries.h
  src/app/cef/ui_settings_query.cc
  src/app/cef/ui_settings_query.h
  src/app/cef/storage_governance_query.cc
  src/app/cef/storage_governance_query.h
  src/app/cef/storage_gc_command.cc
  src/app/cef/storage_gc_command.h
  src/app/cef/ipc_capability_handler.cc
  src/app/cef/ipc_capability_handler.h
  src/app/cef/ipc_handler_support.cc
  src/app/cef/ipc_handler_support.h
  src/app/workspace_layout.cc
  src/app/workspace_layout.h
  shells/cef-shell/cef_browser_surface.cc
  shells/cef-shell/cef_browser_surface.h
  shells/cef-shell/cef_json.cc
  shells/cef-shell/cef_json.h
  shells/headless-shell/headless_browser_surface.cc
  shells/headless-shell/headless_browser_surface.h
  shells/headless-shell/headless_live_browser_host.cc
  shells/headless-shell/headless_live_browser_host.h
  shells/headless-shell/headless_shell_services.cc
  shells/headless-shell/headless_shell_services.h
  src/bridge/devtools_client.cc
  src/bridge/devtools_client.h
  src/bridge/snapshot.cc
  src/bridge/snapshot.h
  src/bridge/interactables.cc
  src/bridge/interactables.h
  src/bridge/risk_policy.cc
  src/bridge/risk_policy.h
  src/integrations/log_indexer.cc
  src/integrations/log_indexer.h
  src/integrations/log_indexer_service.cc
  src/integrations/log_indexer_service.h
  src/integrations/snapshotter.cc
  src/integrations/snapshotter.h
  src/integrations/snapshot_payload.cc
  src/integrations/snapshot_payload.h
  src/integrations/storage_governance.cc
  src/integrations/storage_governance.h
  src/integrations/agent_runtime.cc
  src/integrations/agent_runtime.h
  src/integrations/collab_runtime.cc
  src/integrations/collab_runtime.h
  src/integrations/collab_command_service.cc
  src/integrations/collab_command_service.h
  src/integrations/collab_query_service.cc
  src/integrations/collab_query_service.h
  src/integrations/collab_session_registry.cc
  src/integrations/collab_session_registry.h
  src/integrations/ui_settings_schema.cc
  src/integrations/ui_settings_schema.h
  src/integrations/plugin_runtime.cc
  src/integrations/plugin_runtime.h
  src/integrations/template_share.cc
  src/integrations/template_share.h
  src/integrations/workspace_snapshot.cc
  src/integrations/workspace_snapshot.h
  src/audit/action_log.cc
  src/audit/action_log.h
  src/util/app_paths.cc
  src/util/app_paths.h
  src/util/fs.cc
  src/util/fs.h
  src/util/runtime_paths.cc
  src/util/runtime_paths.h
  src/util/build_info.cc
  src/util/build_info.h
  src/util/json.cc
  src/util/json.h
  src/util/json_canon.cc
  src/util/json_canon.h
  src/util/hash.cc
  src/util/hash.h
  src/store/store_db.cc
  src/store/store_db.h
  src/store/store_api.cc
  src/store/store_api.h
  src/store/dtos.h
  src/store/store_seed.cc
  src/store/store_seed.h
  src/store/store_worker.cc
  src/store/store_worker.h
)

# =========================
# Include directories
# =========================
# Your own code (fast to parse) -> PRIVATE
target_include_directories(Integritellent PRIVATE
  "${AW_GENERATED_SRC_DIR}"
  "${AW_ROOT_DIR}/engine"
  "${AW_ROOT_DIR}/src"
)

target_include_directories(IntegritellentRunner PRIVATE
  "${AW_GENERATED_SRC_DIR}"
  "${AW_ROOT_DIR}/engine"
  "${AW_ROOT_DIR}/src"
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
  libcef_dll_wrapper
  libcef_lib
  ${CEF_STANDARD_LIBS}
  spdlog::spdlog
  fmt::fmt
  nlohmann_json::nlohmann_json
  unofficial::sqlite3::sqlite3
  bcrypt
  Comdlg32
  Shell32
)

target_link_libraries(IntegritellentRunner PRIVATE
  libcef_dll_wrapper
  libcef_lib
  ${CEF_STANDARD_LIBS}
  ws2_32
  Version
  spdlog::spdlog
  fmt::fmt
  nlohmann_json::nlohmann_json
  unofficial::sqlite3::sqlite3
  bcrypt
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
