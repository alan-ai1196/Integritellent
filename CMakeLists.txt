cmake_minimum_required(VERSION 3.25...3.31)

project(Integritellent LANGUAGES C CXX)

# =========================
# Tooling / IDE friendliness
# =========================
# Generate compile_commands.json to improve IntelliSense/Go-to-definition correctness & speed.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(AW_ROOT_DIR "${CMAKE_CURRENT_LIST_DIR}")

option(AW_ENABLE_SANITIZERS "Enable sanitizers (clang only)" OFF)
option(AW_BUILD_CEF_SHELL "Build the CEF reference shell targets" OFF)
option(AW_BUILD_HEADLESS_SHELL "Build the headless shell and core runner targets" ON)
option(AW_BUILD_SWIFT_SHELL "Build the Swift shell opt-in target" OFF)

if (AW_ENABLE_SANITIZERS)
  if (WIN32 OR NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    message(FATAL_ERROR "AW_ENABLE_SANITIZERS=ON requires Clang/AppleClang on non-Windows hosts.")
  endif()
endif()

include(CTest)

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

# The migration authority is the kMigrations[] table in store_db.cc; parse the
# highest version out of it so the configure-time schema version cannot drift
# from the code the way the retired engine/store/migrations/*.sql mirror did.
set(INTEGRITELLENT_DB_SCHEMA_VERSION 0)
set(AW_STORE_DB_SOURCE "${AW_ROOT_DIR}/engine/store/store_db.cc")
file(STRINGS "${AW_STORE_DB_SOURCE}" AW_MIGRATION_TABLE_LINES
  REGEX "^ +\\{[0-9]+, \"[0-9][0-9][0-9]_"
)
foreach(migration_line IN LISTS AW_MIGRATION_TABLE_LINES)
  if (migration_line MATCHES "\\{([0-9]+),")
    set(migration_version "${CMAKE_MATCH_1}")
    if (migration_version GREATER INTEGRITELLENT_DB_SCHEMA_VERSION)
      set(INTEGRITELLENT_DB_SCHEMA_VERSION "${migration_version}")
    endif()
  endif()
endforeach()
if (INTEGRITELLENT_DB_SCHEMA_VERSION EQUAL 0)
  message(FATAL_ERROR "Failed to parse kMigrations[] from ${AW_STORE_DB_SOURCE}")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${AW_STORE_DB_SOURCE}")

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

if (AW_BUILD_CEF_SHELL AND NOT WIN32)
  message(FATAL_ERROR "AW_BUILD_CEF_SHELL=ON is only supported on Windows hosts.")
endif()

if (AW_BUILD_SWIFT_SHELL AND NOT APPLE)
  message(FATAL_ERROR "AW_BUILD_SWIFT_SHELL=ON is only supported on Apple hosts.")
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
endif()

if (AW_BUILD_CEF_SHELL AND NOT AW_CEF_AVAILABLE)
  message(FATAL_ERROR "AW_BUILD_CEF_SHELL=ON but CEF was not found at '${AW_CEF_ROOT}'.")
endif()

# =========================
# Generated headers
# =========================
set(AW_GENERATED_SRC_DIR "${CMAKE_BINARY_DIR}/generated/src")
set(AW_GENERATED_ASSETS_DIR "${CMAKE_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${AW_GENERATED_SRC_DIR}/util")
file(MAKE_DIRECTORY "${AW_GENERATED_ASSETS_DIR}")
configure_file(
  "${AW_ROOT_DIR}/engine/util/build_info_generated.h.in"
  "${AW_GENERATED_SRC_DIR}/util/build_info_generated.h"
  @ONLY
)
set(AW_GENERATED_BUILD_INFO "${AW_GENERATED_ASSETS_DIR}/build_info.txt")
configure_file(
  "${AW_ROOT_DIR}/cmake/build_info.txt.in"
  "${AW_GENERATED_BUILD_INFO}"
  @ONLY
)
set(AW_VALIDATE_PORTABLE_ASSETS_SCRIPT "${AW_GENERATED_ASSETS_DIR}/validate_portable_assets.cmake")
configure_file(
  "${AW_ROOT_DIR}/cmake/validate_portable_assets.cmake.in"
  "${AW_VALIDATE_PORTABLE_ASSETS_SCRIPT}"
  @ONLY
)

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

add_library(integri_project_options INTERFACE)
target_compile_features(integri_project_options INTERFACE cxx_std_20)
target_compile_definitions(integri_project_options
  INTERFACE
    INTEGRITELLENT_BUILD_CONFIG="$<CONFIG>"
    $<$<PLATFORM_ID:Windows>:UNICODE>
    $<$<PLATFORM_ID:Windows>:_UNICODE>
    $<$<PLATFORM_ID:Windows>:NOMINMAX>
    $<$<PLATFORM_ID:Windows>:WIN32_LEAN_AND_MEAN>
)
target_compile_options(integri_project_options
  INTERFACE
    $<$<COMPILE_LANG_AND_ID:C,GNU,Clang,AppleClang>:-Wall -Wextra -Wpedantic>
    $<$<COMPILE_LANG_AND_ID:CXX,GNU,Clang,AppleClang>:-Wall -Wextra -Wpedantic>
    $<$<AND:$<BOOL:${AW_ENABLE_SANITIZERS}>,$<COMPILE_LANG_AND_ID:C,Clang,AppleClang>>:-fsanitize=address,undefined -fno-omit-frame-pointer>
    $<$<AND:$<BOOL:${AW_ENABLE_SANITIZERS}>,$<COMPILE_LANG_AND_ID:CXX,Clang,AppleClang>>:-fsanitize=address,undefined -fno-omit-frame-pointer>
    $<$<CXX_COMPILER_ID:MSVC>:/utf-8 /W4 /permissive- /external:W0 /external:anglebrackets>
)
target_link_options(integri_project_options
  INTERFACE
    $<$<AND:$<BOOL:${AW_ENABLE_SANITIZERS}>,$<OR:$<CXX_COMPILER_ID:Clang>,$<CXX_COMPILER_ID:AppleClang>>>:-fsanitize=address,undefined>
)

function(aw_apply_common_target_defaults target visibility)
  target_link_libraries(${target} ${visibility} integri_project_options)
  if (MSVC)
    set_property(TARGET ${target} PROPERTY
      MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
  endif()
endfunction()

function(aw_apply_common_includes target)
  aw_apply_common_target_defaults(${target} PUBLIC)
  target_include_directories(${target}
    PUBLIC
      "${AW_ROOT_DIR}/engine"
  )
endfunction()

if (BUILD_TESTING)
  # REQUIRED already aborts configure when pwsh is missing.
  find_program(AW_PWSH_EXECUTABLE NAMES pwsh REQUIRED)

  function(aw_add_boundary_test test_name switch_name)
    add_test(
      NAME "boundary.${test_name}"
      COMMAND "${AW_PWSH_EXECUTABLE}" -NoLogo -NoProfile -File
              "${AW_ROOT_DIR}/scripts/check_boundaries.ps1"
              "${switch_name}"
    )
    set_tests_properties("boundary.${test_name}" PROPERTIES LABELS "boundary;policy")
  endfunction()

  function(aw_add_runner_selfcheck_test test_name target_name flag_name)
    # Optional 4th argument: the lane label (defaults to core-selfcheck).
    set(lane_label "core-selfcheck")
    if (ARGC GREATER 3)
      set(lane_label "${ARGV3}")
    endif()
    set(output_dir "${CMAKE_BINARY_DIR}/ctest-selfchecks/${test_name}")
    add_test(
      NAME "selfcheck.${test_name}"
      COMMAND "${CMAKE_COMMAND}"
              "-DSELFCHECK_EXECUTABLE=$<TARGET_FILE:${target_name}>"
              "-DSELFCHECK_FLAG=${flag_name}"
              "-DSELFCHECK_OUTPUT_DIR=${output_dir}"
              "-P" "${AW_ROOT_DIR}/cmake/RunRunnerSelfcheck.cmake"
    )
    set_tests_properties("selfcheck.${test_name}" PROPERTIES LABELS "selfcheck;${lane_label}")
  endfunction()

  # Unit tests link only shell-independent core libraries, so they register
  # regardless of which shell lanes are enabled. `test_label` names the ctest
  # entry (unit.<label>); remaining arguments are the libraries to link.
  function(aw_add_unit_test test_label source_file)
    set(target_name "integri_unit_${test_label}")
    add_executable("${target_name}" "${source_file}")
    aw_apply_common_target_defaults("${target_name}" PRIVATE)
    target_include_directories("${target_name}" PRIVATE "${AW_ROOT_DIR}/engine")
    target_link_libraries("${target_name}" PRIVATE ${ARGN})
    add_test(NAME "unit.${test_label}" COMMAND "${target_name}")
    set_tests_properties("unit.${test_label}" PROPERTIES LABELS "unit;${test_label}")
  endfunction()
endif()

add_library(integri_shell_api INTERFACE)
target_include_directories(integri_shell_api INTERFACE "${AW_ROOT_DIR}/engine")

set(AW_SOURCE_LISTS_FILE "${AW_ROOT_DIR}/cmake/source_lists.cmake")
if (NOT EXISTS "${AW_SOURCE_LISTS_FILE}")
  message(FATAL_ERROR "Missing source list file: ${AW_SOURCE_LISTS_FILE}")
endif()
include("${AW_SOURCE_LISTS_FILE}")

set(INTEGRI_LIVE_SHELL_SOURCES
  "${AW_ROOT_DIR}/engine/app/live_browser_manager.cc"
  "${AW_ROOT_DIR}/engine/app/live_browser_manager.h"
)
set(INTEGRI_RUNNER_SUPPORT_SOURCES
  "${AW_ROOT_DIR}/tools/runner-common/runner_support.cc"
  "${AW_ROOT_DIR}/tools/runner-common/runner_support.h"
  "${AW_ROOT_DIR}/tools/runner-common/selfcheck_projection_support.cc"
  "${AW_ROOT_DIR}/tools/runner-common/selfcheck_projection_support.h"
  "${AW_ROOT_DIR}/tools/runner-common/share_selfcheck_support.cc"
  "${AW_ROOT_DIR}/tools/runner-common/share_selfcheck_support.h"
  "${AW_ROOT_DIR}/tools/runner-common/snapshot_selfcheck_support.cc"
  "${AW_ROOT_DIR}/tools/runner-common/snapshot_selfcheck_support.h"
)
set(INTEGRI_RUNNER_SHARED_SOURCES
  ${INTEGRI_RUNNER_SUPPORT_SOURCES}
  "${AW_ROOT_DIR}/tools/runner-common/agent_audit_selfcheck.cc"
  "${AW_ROOT_DIR}/tools/runner-common/agent_audit_selfcheck.h"
  "${AW_ROOT_DIR}/tools/runner-common/collab_selfcheck.cc"
  "${AW_ROOT_DIR}/tools/runner-common/collab_selfcheck.h"
  "${AW_ROOT_DIR}/tools/runner-common/env_isolation_selfcheck.cc"
  "${AW_ROOT_DIR}/tools/runner-common/env_isolation_selfcheck.h"
  "${AW_ROOT_DIR}/tools/runner-common/registry_policy_selfchecks.cc"
  "${AW_ROOT_DIR}/tools/runner-common/registry_policy_selfchecks.h"
  "${AW_ROOT_DIR}/tools/runner-common/share_selfcheck.cc"
  "${AW_ROOT_DIR}/tools/runner-common/share_selfcheck.h"
  "${AW_ROOT_DIR}/tools/runner-common/snapshot_selfcheck.cc"
  "${AW_ROOT_DIR}/tools/runner-common/snapshot_selfcheck.h"
  "${AW_ROOT_DIR}/tools/runner-common/storage_gc_selfcheck.cc"
  "${AW_ROOT_DIR}/tools/runner-common/storage_gc_selfcheck.h"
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
  "${AW_ROOT_DIR}/engine/app/agent_action_command.cc"
  "${AW_ROOT_DIR}/engine/app/agent_action_command.h"
  "${AW_ROOT_DIR}/engine/app/agent_replay_command.cc"
  "${AW_ROOT_DIR}/engine/app/agent_replay_command.h"
  "${AW_ROOT_DIR}/engine/app/agent_audit_config_command.cc"
  "${AW_ROOT_DIR}/engine/app/agent_audit_config_command.h"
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
  aw_apply_common_target_defaults(IntegritellentRunnerCore PRIVATE)
  target_include_directories(IntegritellentRunnerCore PRIVATE
    "${AW_GENERATED_SRC_DIR}"
    "${AW_ROOT_DIR}/tools"
    "${AW_ROOT_DIR}/engine"
  )
  target_link_libraries(IntegritellentRunnerCore PRIVATE
    integri_app_support
    integri_headless_shell
  )

  if (BUILD_TESTING)
    aw_add_runner_selfcheck_test(headless_shell IntegritellentRunnerCore --headless-shell-selfcheck)
    aw_add_runner_selfcheck_test(plugin IntegritellentRunnerCore --plugin-selfcheck)
    aw_add_runner_selfcheck_test(capability_registry IntegritellentRunnerCore --capability-registry-selfcheck)
    aw_add_runner_selfcheck_test(policy_decision IntegritellentRunnerCore --policy-decision-selfcheck)
    aw_add_runner_selfcheck_test(agent_audit IntegritellentRunnerCore --agent-audit-selfcheck)
    aw_add_runner_selfcheck_test(collab IntegritellentRunnerCore --collab-selfcheck)
    aw_add_runner_selfcheck_test(storage_gc IntegritellentRunnerCore --storage-gc-selfcheck)
    aw_add_runner_selfcheck_test(env_isolation IntegritellentRunnerCore --env-isolation-selfcheck)
    aw_add_runner_selfcheck_test(world_state IntegritellentRunnerCore --world-state-selfcheck)
    aw_add_runner_selfcheck_test(world_events IntegritellentRunnerCore --world-events-selfcheck)
    aw_add_runner_selfcheck_test(share IntegritellentRunnerCore --share-selfcheck)
    aw_add_runner_selfcheck_test(snapshot IntegritellentRunnerCore --snapshot-selfcheck)
    aw_add_runner_selfcheck_test(contract_semantics IntegritellentRunnerCore --contract-semantics-selfcheck)

  endif()
endif()

if (AW_BUILD_SWIFT_SHELL AND APPLE)
  find_program(AW_SWIFT_EXECUTABLE NAMES swift REQUIRED)

  add_executable(IntegritellentSwiftShellBridgeHost
    tools/swift-shell/bridge_host_main.cc
  )
  aw_apply_common_target_defaults(IntegritellentSwiftShellBridgeHost PRIVATE)
  target_include_directories(IntegritellentSwiftShellBridgeHost PRIVATE
    "${AW_GENERATED_SRC_DIR}"
    "${AW_ROOT_DIR}/tools"
    "${AW_ROOT_DIR}/engine"
  )
  target_link_libraries(IntegritellentSwiftShellBridgeHost PRIVATE
    integri_app_support
    integri_storage
  )

  add_custom_target(integri_swift_shell
    COMMAND "${AW_SWIFT_EXECUTABLE}" build --package-path "${AW_ROOT_DIR}/shells/swift-shell"
    WORKING_DIRECTORY "${AW_ROOT_DIR}"
    COMMENT "Building the Swift shell opt-in lane"
    USES_TERMINAL
  )
  add_dependencies(integri_swift_shell IntegritellentSwiftShellBridgeHost)

  if (BUILD_TESTING)
    add_custom_target(integri_swift_shell_tests
      COMMAND "${AW_SWIFT_EXECUTABLE}" test --package-path "${AW_ROOT_DIR}/shells/swift-shell"
      WORKING_DIRECTORY "${AW_ROOT_DIR}"
      COMMENT "Testing the Swift shell opt-in lane"
      USES_TERMINAL
    )
    add_dependencies(integri_swift_shell_tests IntegritellentSwiftShellBridgeHost)
  endif()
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
    if (MSVC)
      set_property(TARGET libcef_dll_wrapper PROPERTY
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
    endif()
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
  shells/cef-shell/runner_browser_window.cc
  shells/cef-shell/runner_browser_window.h
  shells/cef-shell/livepane_selfcheck.cc
  shells/cef-shell/livepane_selfcheck.h
  shells/cef-shell/native_lifecycle_selfcheck.cc
  shells/cef-shell/native_lifecycle_selfcheck.h
  shells/cef-shell/quick_resume_selfcheck.cc
  shells/cef-shell/quick_resume_selfcheck.h
  shells/cef-shell/runner_selfcheck_support.cc
  shells/cef-shell/runner_selfcheck_support.h
  shells/cef-shell/runner_tracked_browser_support.cc
  shells/cef-shell/runner_tracked_browser_support.h
  shells/cef-shell/runner_cef_app.cc
  shells/cef-shell/runner_cef_app.h
  shells/cef-shell/runner_native_bridge_runtime_selfcheck.cc
  shells/cef-shell/runner_native_bridge_runtime_selfcheck.h
  shells/cef-shell/runner_platform_support.cc
  shells/cef-shell/runner_platform_support.h
  shells/cef-shell/agent_action_invoke_capability.cc
  shells/cef-shell/agent_action_invoke_capability.h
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
  shells/cef-shell/win/single_instance_selfcheck.cc
  shells/cef-shell/win/single_instance_selfcheck.h
)

add_library(integri_cef_shared STATIC ${INTEGRI_CEF_SHARED_SOURCES})
aw_apply_common_includes(integri_cef_shared)
target_include_directories(integri_cef_shared PRIVATE "${AW_GENERATED_SRC_DIR}" "${AW_ROOT_DIR}/shells" "${AW_ROOT_DIR}/tools")
target_include_directories(integri_cef_shared SYSTEM PRIVATE "${AW_CEF_ROOT}")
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
  shells/cef-shell/ipc_envelope_callback.h
  shells/cef-shell/live_pane_support.h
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
  shells/cef-shell/ipc_router.cc
)
list(REMOVE_ITEM INTEGRI_CEF_APP_SOURCES ${INTEGRI_CEF_SHARED_SOURCES})
add_executable(Integritellent WIN32 ${INTEGRI_CEF_APP_SOURCES})
aw_apply_common_target_defaults(Integritellent PRIVATE)

set(INTEGRI_CEF_RUNNER_SOURCES
  shells/cef-shell/runner_main.cc
)
list(REMOVE_ITEM INTEGRI_CEF_RUNNER_SOURCES ${INTEGRI_CEF_SHARED_SOURCES})
list(APPEND INTEGRI_CEF_RUNNER_SOURCES ${INTEGRI_RUNNER_SHARED_SOURCES})
add_executable(IntegritellentRunner ${INTEGRI_CEF_RUNNER_SOURCES})
aw_apply_common_target_defaults(IntegritellentRunner PRIVATE)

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
# Link libraries
# =========================
target_link_libraries(Integritellent PRIVATE
  integri_cef_shared
  libcef_dll_wrapper
  libcef_lib
  ${CEF_STANDARD_LIBS}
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
)

if (BUILD_TESTING)
  # CEF-lane selfchecks, registered as ctest entries so the shell lane runs
  # through presets like the core lane instead of hand-rolled CI steps.
  aw_add_runner_selfcheck_test(workspace IntegritellentRunner --workspace-selfcheck cef-selfcheck)
  aw_add_runner_selfcheck_test(node_migration IntegritellentRunner --node-migration-selfcheck cef-selfcheck)
  aw_add_runner_selfcheck_test(desktop_camera IntegritellentRunner --desktop-camera-selfcheck cef-selfcheck)
  aw_add_runner_selfcheck_test(desktop_perf IntegritellentRunner --desktop-perf-selfcheck cef-selfcheck)
  aw_add_runner_selfcheck_test(native_lifecycle IntegritellentRunner --native-lifecycle-selfcheck cef-selfcheck)
  aw_add_runner_selfcheck_test(icon_state IntegritellentRunner --icon-state-selfcheck cef-selfcheck)
  aw_add_runner_selfcheck_test(dock IntegritellentRunner --dock-selfcheck cef-selfcheck)
  aw_add_runner_selfcheck_test(sidebar_absent IntegritellentRunner --sidebar-absent-selfcheck cef-selfcheck)
  aw_add_runner_selfcheck_test(newtab_default IntegritellentRunner --newtab-default-selfcheck cef-selfcheck)
  aw_add_runner_selfcheck_test(empty_workspace_auto_newtab IntegritellentRunner --empty-workspace-auto-newtab-selfcheck cef-selfcheck)
  aw_add_runner_selfcheck_test(graph_link_spawn IntegritellentRunner --graph-link-spawn-selfcheck cef-selfcheck)
  aw_add_runner_selfcheck_test(livepane IntegritellentRunner --livepane-selfcheck cef-selfcheck)
  aw_add_runner_selfcheck_test(quick_resume IntegritellentRunner --quick-resume-selfcheck cef-selfcheck)
  aw_add_runner_selfcheck_test(single_instance IntegritellentRunner --single-instance-selfcheck cef-selfcheck)
  # RunWorkspaceSelfcheck opens the workspace DB from ambient APPDATA; give it
  # an isolated root so the test cannot touch (or depend on) the user profile.
  set_tests_properties(selfcheck.workspace PROPERTIES
    ENVIRONMENT "APPDATA=${CMAKE_BINARY_DIR}/ctest-selfchecks/workspace-appdata"
  )
endif()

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

if (WIN32)
  set(AW_PORTABLE_RUNTIME_FILES
    libcef.dll
    chrome_elf.dll
    icudtl.dat
    chrome_100_percent.pak
    chrome_200_percent.pak
    resources.pak
    v8_context_snapshot.bin
    libEGL.dll
    libGLESv2.dll
    d3dcompiler_47.dll
    dxcompiler.dll
    dxil.dll
    vk_swiftshader_icd.json
    vk_swiftshader.dll
    vulkan-1.dll
    archive.dll
    bz2.dll
    fmt.dll
    libcrypto-3-x64.dll
    liblzma.dll
    libsodium.dll
    libssl-3-x64.dll
    lz4.dll
    spdlog.dll
    sqlite3.dll
    zlib1.dll
    zstd.dll
  )

  install(SCRIPT "${AW_VALIDATE_PORTABLE_ASSETS_SCRIPT}")
  install(TARGETS Integritellent IntegritellentRunner RUNTIME DESTINATION ".")
  foreach(runtime_file IN LISTS AW_PORTABLE_RUNTIME_FILES)
    install(FILES "$<TARGET_FILE_DIR:Integritellent>/${runtime_file}" DESTINATION ".")
  endforeach()
  install(DIRECTORY "$<TARGET_FILE_DIR:Integritellent>/locales" DESTINATION ".")
  install(DIRECTORY "${AW_ROOT_DIR}/apps/ui/dist/" DESTINATION "ui")
  install(DIRECTORY "${AW_ROOT_DIR}/docs" DESTINATION ".")
  install(DIRECTORY "${AW_ROOT_DIR}/templates" DESTINATION ".")
  install(FILES
    "${AW_ROOT_DIR}/LICENSE"
    "${AW_ROOT_DIR}/README.txt"
    "${AW_ROOT_DIR}/QUICKSTART.txt"
    "${AW_ROOT_DIR}/VERSION"
    "${AW_GENERATED_BUILD_INFO}"
    DESTINATION "."
  )
  if (EXISTS "${AW_ROOT_DIR}/NOTICE")
    install(FILES "${AW_ROOT_DIR}/NOTICE" DESTINATION ".")
  endif()

  set(CPACK_GENERATOR ZIP)
  set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY ON)
  set(CPACK_PACKAGE_FILE_NAME "integritellent-v${INTEGRITELLENT_VERSION_STR}-windows-x64-portable")
  include(CPack)
endif()
endif()

if (BUILD_TESTING)
  aw_add_boundary_test(engine_cef_leak -EnforceEngineCefLeakPaths)
  aw_add_boundary_test(path_ownership -EnforcePathOwnershipRules)
  aw_add_boundary_test(core_archive_independence -EnforceCoreArchiveIndependence)
  aw_add_boundary_test(core_runner_cross_platform_paths -EnforceCoreRunnerCrossPlatformPaths)
  aw_add_boundary_test(build_graph_consistency -EnforceBuildGraphConsistency)
  aw_add_boundary_test(cross_platform_delete_semantics -EnforceCrossPlatformDeleteSemantics)

  # ── Unit tests (shell-independent) ─────────────────────────────
  aw_add_unit_test(store tests/unit/store_unit_test.cc integri_storage integri_util)
  # Keep the configure-time schema version honest against kMigrations[].
  target_compile_definitions(integri_unit_store PRIVATE
    AW_EXPECTED_DB_SCHEMA_VERSION=${INTEGRITELLENT_DB_SCHEMA_VERSION}
  )
  aw_add_unit_test(json tests/unit/json_unit_test.cc integri_util nlohmann_json::nlohmann_json)
  aw_add_unit_test(archive_zip tests/unit/archive_zip_unit_test.cc integri_util)
endif()
