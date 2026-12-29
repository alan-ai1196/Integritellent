# The graph query and mutation service does not depend on a shell or agent runtime.
add_library(integri_workspace STATIC
  ipc_response.cc
  ipc_response.h
  world_state_service.cc
  world_state_service.h
)
aw_apply_common_includes(integri_workspace)
target_link_libraries(integri_workspace PUBLIC integri_contracts integri_storage)

add_library(integri_live_shell STATIC
  live_browser_manager.cc
  live_browser_manager.h
)
aw_apply_common_includes(integri_live_shell)
target_link_libraries(integri_live_shell PUBLIC integri_shell_api nlohmann_json::nlohmann_json spdlog::spdlog)

add_library(integri_application STATIC
  # Agent
  agent_state_query.cc
  agent_state_query.h
  agent_action_command.cc
  agent_action_command.h
  agent_replay_command.cc
  agent_replay_command.h
  agent_audit_config_command.cc
  agent_audit_config_command.h
  # Catalog
  capability_handler_deps.h
  capability_registry_query.cc
  capability_registry_query.h
  capability_registry_support.cc
  capability_registry_support.h
  plugin_registry_policy_projection.cc
  plugin_registry_policy_projection.h
  plugin_registry_query.cc
  plugin_registry_query.h
  policy_runtime_support.cc
  policy_runtime_support.h
  # Collaboration
  collab_invoke_capabilities.cc
  collab_invoke_capabilities.h
  sync_capability_queries.cc
  sync_capability_queries.h
  # Storage
  storage_gc_command.cc
  storage_gc_command.h
  storage_governance_query.cc
  storage_governance_query.h
  # Settings
  ui_settings_query.cc
  ui_settings_query.h
  settings_update_capabilities.cc
  settings_update_capabilities.h
  # Transport
  event_stream_query.cc
  event_stream_query.h
  operation_manager.cc
  operation_manager.h
  ipc_infrastructure_envelope.h
)
aw_apply_common_includes(integri_application)
target_link_libraries(integri_application PUBLIC
  integri_workspace
  integri_core_integrations
  integri_audit
)
