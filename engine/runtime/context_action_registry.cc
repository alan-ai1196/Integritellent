#include "runtime/context_action_registry.h"

namespace aw::engine::runtime
{

  bool ContextActionRegistry::Register(const contracts::ContextActionDescriptor &descriptor,
                                       std::string *error)
  {
    if (!contracts::ValidateContextActionDescriptor(descriptor, error))
    {
      return false;
    }
    const auto key = descriptor.plugin_id + ":" + descriptor.action_id;
    if (descriptors_.contains(key))
    {
      if (error)
      {
        *error = "duplicate context action descriptor: " + key;
      }
      return false;
    }
    descriptors_.emplace(key, descriptor);
    return true;
  }

  bool ContextActionRegistry::RegisterMany(
      const std::vector<contracts::ContextActionDescriptor> &descriptors,
      std::string *error)
  {
    for (const auto &descriptor : descriptors)
    {
      if (!Register(descriptor, error))
      {
        return false;
      }
    }
    return true;
  }

  std::optional<contracts::ContextActionDescriptor> ContextActionRegistry::Find(
      const std::string &plugin_id,
      const std::string &action_id) const
  {
    const auto it = descriptors_.find(plugin_id + ":" + action_id);
    if (it == descriptors_.end())
    {
      return std::nullopt;
    }
    return it->second;
  }

  std::vector<contracts::ContextActionDescriptor> ContextActionRegistry::List() const
  {
    std::vector<contracts::ContextActionDescriptor> out;
    out.reserve(descriptors_.size());
    for (const auto &[_, descriptor] : descriptors_)
    {
      out.push_back(descriptor);
    }
    return out;
  }

  bool BuildContextActionRegistry(const std::vector<contracts::PluginManifest> &manifests,
                                  ContextActionRegistry *out,
                                  std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "context action registry output is null";
      }
      return false;
    }
    ContextActionRegistry registry;
    for (const auto &manifest : manifests)
    {
      if (!registry.RegisterMany(manifest.context_actions, error))
      {
        return false;
      }
    }
    *out = std::move(registry);
    return true;
  }

} // namespace aw::engine::runtime
