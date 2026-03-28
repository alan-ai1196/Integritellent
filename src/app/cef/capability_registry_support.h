#pragma once

#include <string>

#include "contracts/capability_descriptor.h"
#include "runtime/capability_registry.h"

namespace aw
{

  bool ResolveCapabilityDescriptor(const std::string &capability_id,
                                   aw::engine::runtime::CapabilityRegistry *registry,
                                   aw::engine::contracts::CapabilityDescriptor *descriptor,
                                   std::string *error);

  bool ResolveCapabilityDescriptor(const std::string &capability_id,
                                   aw::engine::contracts::CapabilityDescriptor *descriptor,
                                   std::string *error);

} // namespace aw
