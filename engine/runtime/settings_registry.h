#pragma once

#include <optional>
#include <string>
#include <unordered_map>

#include "contracts/plugin_manifest.h"
#include "contracts/settings_descriptor.h"

namespace aw::engine::runtime
{

  class SettingsRegistry
  {
  public:
    bool Register(const contracts::SettingsDescriptor &descriptor, std::string *error);
    std::optional<contracts::SettingsDescriptor> Find(const std::string &plugin_id) const;

  private:
    std::unordered_map<std::string, contracts::SettingsDescriptor> descriptors_;
  };

  bool BuildSettingsRegistry(const std::vector<contracts::PluginManifest> &manifests,
                             SettingsRegistry *out,
                             std::string *error);

} // namespace aw::engine::runtime
