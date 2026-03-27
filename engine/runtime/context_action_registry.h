#pragma once

#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "contracts/context_action_descriptor.h"
#include "contracts/plugin_manifest.h"

namespace aw::engine::runtime
{

  class ContextActionRegistry
  {
  public:
    bool Register(const contracts::ContextActionDescriptor &descriptor, std::string *error);
    bool RegisterMany(const std::vector<contracts::ContextActionDescriptor> &descriptors,
                      std::string *error);
    std::optional<contracts::ContextActionDescriptor> Find(const std::string &plugin_id,
                                                           const std::string &action_id) const;
    std::vector<contracts::ContextActionDescriptor> List() const;

  private:
    std::unordered_map<std::string, contracts::ContextActionDescriptor> descriptors_;
  };

  bool BuildContextActionRegistry(const std::vector<contracts::PluginManifest> &manifests,
                                  ContextActionRegistry *out,
                                  std::string *error);

} // namespace aw::engine::runtime
