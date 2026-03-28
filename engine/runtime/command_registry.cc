#include "runtime/command_registry.h"

namespace aw::engine::runtime
{

  bool CommandRegistry::Register(const contracts::CommandDescriptor &descriptor,
                                 std::string *error)
  {
    if (!contracts::ValidateCommandDescriptor(descriptor, error))
    {
      return false;
    }
    const auto key = descriptor.plugin_id + ":" + descriptor.command_id;
    if (descriptors_.contains(key))
    {
      if (error)
      {
        *error = "duplicate command descriptor: " + key;
      }
      return false;
    }
    descriptors_.emplace(key, descriptor);
    return true;
  }

  bool CommandRegistry::RegisterMany(const std::vector<contracts::CommandDescriptor> &descriptors,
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

  std::optional<contracts::CommandDescriptor> CommandRegistry::Find(
      const std::string &plugin_id,
      const std::string &command_id) const
  {
    const auto it = descriptors_.find(plugin_id + ":" + command_id);
    if (it == descriptors_.end())
    {
      return std::nullopt;
    }
    return it->second;
  }

  std::vector<contracts::CommandDescriptor> CommandRegistry::List() const
  {
    std::vector<contracts::CommandDescriptor> out;
    out.reserve(descriptors_.size());
    for (const auto &[_, descriptor] : descriptors_)
    {
      out.push_back(descriptor);
    }
    return out;
  }

  bool BuildCommandRegistry(const std::vector<contracts::PluginManifest> &manifests,
                            CommandRegistry *out,
                            std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "command registry output is null";
      }
      return false;
    }
    CommandRegistry registry;
    for (const auto &manifest : manifests)
    {
      if (!registry.RegisterMany(manifest.commands, error))
      {
        return false;
      }
    }
    *out = std::move(registry);
    return true;
  }

} // namespace aw::engine::runtime
