#pragma once

#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "contracts/command_descriptor.h"
#include "contracts/plugin_manifest.h"

namespace aw::engine::runtime
{

  class CommandRegistry
  {
  public:
    bool Register(const contracts::CommandDescriptor &descriptor, std::string *error);
    bool RegisterMany(const std::vector<contracts::CommandDescriptor> &descriptors,
                      std::string *error);
    std::optional<contracts::CommandDescriptor> Find(const std::string &plugin_id,
                                                     const std::string &command_id) const;
    std::vector<contracts::CommandDescriptor> List() const;

  private:
    std::unordered_map<std::string, contracts::CommandDescriptor> descriptors_;
  };

  bool BuildCommandRegistry(const std::vector<contracts::PluginManifest> &manifests,
                            CommandRegistry *out,
                            std::string *error);

} // namespace aw::engine::runtime
