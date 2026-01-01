#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "adapters/adapter_spec.h"

namespace aw::adapters {

class AdapterStore {
 public:
  explicit AdapterStore(std::filesystem::path root_dir);

  const std::filesystem::path& root_dir() const { return root_dir_; }

  std::filesystem::path AdapterPath(const std::string& adapter_id) const;

  std::optional<AdapterSpec> Load(const std::string& adapter_id, std::string* error) const;
  bool Save(const AdapterSpec& spec, std::string* error) const;

  std::vector<std::string> ListAdapterIds() const;

 private:
  std::filesystem::path root_dir_;
};

}  // namespace aw::adapters

