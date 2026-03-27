#include "runtime/capability_registry.h"

#include "contracts/capability/builtin_capability_metadata.h"

namespace aw::engine::runtime
{

  bool CapabilityRegistry::Register(const contracts::CapabilityDescriptor &descriptor,
                                    std::string *error)
  {
    if (!contracts::ValidateCapabilityDescriptor(descriptor, error))
    {
      return false;
    }
    if (descriptors_.contains(descriptor.capability_id))
    {
      if (error)
      {
        *error = "duplicate capability_id: " + descriptor.capability_id;
      }
      return false;
    }
    descriptors_.emplace(descriptor.capability_id, descriptor);
    return true;
  }

  bool CapabilityRegistry::RegisterMany(
      const std::vector<contracts::CapabilityDescriptor> &descriptors,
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

  std::optional<contracts::CapabilityDescriptor> CapabilityRegistry::Find(
      const std::string &capability_id) const
  {
    const auto it = descriptors_.find(capability_id);
    if (it == descriptors_.end())
    {
      return std::nullopt;
    }
    return it->second;
  }

  std::vector<contracts::CapabilityDescriptor> CapabilityRegistry::List() const
  {
    std::vector<contracts::CapabilityDescriptor> out;
    out.reserve(descriptors_.size());
    for (const auto &[_, descriptor] : descriptors_)
    {
      out.push_back(descriptor);
    }
    return out;
  }

  size_t CapabilityRegistry::size() const
  {
    return descriptors_.size();
  }

  std::vector<contracts::CapabilityDescriptor> BuiltinCapabilityDescriptors()
  {
    std::vector<contracts::CapabilityDescriptor> out;
    const auto &metadata = contracts::BuiltinCapabilityMetadataTable();
    out.reserve(metadata.size());
    for (const auto &entry : metadata)
    {
      out.push_back(entry.descriptor);
    }
    return out;
  }

  bool BuildCapabilityRegistry(const std::vector<contracts::PluginManifest> &manifests,
                               CapabilityRegistry *out,
                               std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "capability registry output is null";
      }
      return false;
    }
    CapabilityRegistry registry;
    if (!registry.RegisterMany(BuiltinCapabilityDescriptors(), error))
    {
      return false;
    }
    for (const auto &manifest : manifests)
    {
      if (!registry.RegisterMany(manifest.capabilities, error))
      {
        return false;
      }
    }
    *out = std::move(registry);
    return true;
  }

} // namespace aw::engine::runtime
