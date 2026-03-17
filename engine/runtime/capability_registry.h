#pragma once

#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "engine/contracts/capability_descriptor.h"
#include "engine/contracts/plugin_manifest.h"

namespace aw::engine::runtime
{

  class CapabilityRegistry
  {
  public:
    bool Register(const contracts::CapabilityDescriptor &descriptor, std::string *error);
    bool RegisterMany(const std::vector<contracts::CapabilityDescriptor> &descriptors,
                      std::string *error);

    [[nodiscard]] std::optional<contracts::CapabilityDescriptor> Find(
        const std::string &capability_id) const;
    [[nodiscard]] std::vector<contracts::CapabilityDescriptor> List() const;
    [[nodiscard]] size_t size() const;

  private:
    std::unordered_map<std::string, contracts::CapabilityDescriptor> descriptors_;
  };

  std::vector<contracts::CapabilityDescriptor> BuiltinCapabilityDescriptors();
  bool BuildCapabilityRegistry(const std::vector<contracts::PluginManifest> &manifests,
                               CapabilityRegistry *out,
                               std::string *error);

} // namespace aw::engine::runtime
