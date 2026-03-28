#include "runtime/settings_registry.h"

namespace aw::engine::runtime
{

  bool SettingsRegistry::Register(const contracts::SettingsDescriptor &descriptor,
                                  std::string *error)
  {
    if (!contracts::ValidateSettingsDescriptor(descriptor, error))
    {
      return false;
    }
    if (descriptors_.contains(descriptor.plugin_id))
    {
      if (error)
      {
        *error = "duplicate settings descriptor for plugin: " + descriptor.plugin_id;
      }
      return false;
    }
    descriptors_.emplace(descriptor.plugin_id, descriptor);
    return true;
  }

  std::optional<contracts::SettingsDescriptor> SettingsRegistry::Find(
      const std::string &plugin_id) const
  {
    const auto it = descriptors_.find(plugin_id);
    if (it == descriptors_.end())
    {
      return std::nullopt;
    }
    return it->second;
  }

  bool BuildSettingsRegistry(const std::vector<contracts::PluginManifest> &manifests,
                             SettingsRegistry *out,
                             std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "settings registry output is null";
      }
      return false;
    }
    SettingsRegistry registry;
    for (const auto &manifest : manifests)
    {
      if (!registry.Register(manifest.settings, error))
      {
        return false;
      }
    }
    *out = std::move(registry);
    return true;
  }

} // namespace aw::engine::runtime
