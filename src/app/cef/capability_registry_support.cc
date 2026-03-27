#include "app/cef/capability_registry_support.h"

#include "integrations/plugin_runtime.h"

namespace aw
{

  bool ResolveCapabilityDescriptor(const std::string &capability_id,
                                   aw::engine::runtime::CapabilityRegistry *registry,
                                   aw::engine::contracts::CapabilityDescriptor *descriptor,
                                   std::string *error)
  {
    if (!registry || !descriptor)
    {
      if (error)
      {
        *error = "capability resolution output is null";
      }
      return false;
    }
    if (registry->size() == 0)
    {
      std::string registry_err;
      if (!integrations::LoadCapabilityRegistry(registry, &registry_err))
      {
        if (error)
        {
          *error = registry_err.empty() ? "failed to build capability registry" : registry_err;
        }
        return false;
      }
    }
    const auto found = registry->Find(capability_id);
    if (!found)
    {
      if (error)
      {
        *error = "capability not found";
      }
      return false;
    }
    *descriptor = *found;
    return true;
  }

  bool ResolveCapabilityDescriptor(const std::string &capability_id,
                                   aw::engine::contracts::CapabilityDescriptor *descriptor,
                                   std::string *error)
  {
    aw::engine::runtime::CapabilityRegistry registry;
    std::string registry_err;
    if (!integrations::LoadCapabilityRegistry(&registry, &registry_err))
    {
      if (error)
      {
        *error = registry_err.empty() ? "failed to build capability registry" : registry_err;
      }
      return false;
    }
    return ResolveCapabilityDescriptor(capability_id, &registry, descriptor, error);
  }

} // namespace aw
