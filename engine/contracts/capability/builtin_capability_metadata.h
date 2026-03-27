#pragma once

#include <string>
#include <vector>

#include "contracts/capability_descriptor.h"

namespace aw::engine::contracts
{

  struct BuiltinCapabilityMetadata
  {
    CapabilityDescriptor descriptor;
  };

  const std::vector<BuiltinCapabilityMetadata> &BuiltinCapabilityMetadataTable();

} // namespace aw::engine::contracts
