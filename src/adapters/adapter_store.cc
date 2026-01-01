#include "adapters/adapter_store.h"

#include <fstream>

#include "spdlog/spdlog.h"
#include "util/fs.h"

namespace aw::adapters {

AdapterStore::AdapterStore(std::filesystem::path root_dir) : root_dir_(std::move(root_dir)) {
  util::EnsureDir(root_dir_);
}

std::filesystem::path AdapterStore::AdapterPath(const std::string& adapter_id) const {
  return root_dir_ / (adapter_id + ".json");
}

std::optional<AdapterSpec> AdapterStore::Load(const std::string& adapter_id,
                                              std::string* error) const {
  const auto path = AdapterPath(adapter_id);
  std::ifstream in(path, std::ios::in | std::ios::binary);
  if (!in.is_open()) {
    if (error) *error = "adapter not found";
    return std::nullopt;
  }
  try {
    nlohmann::json j;
    in >> j;
    return ParseAdapterSpec(j, error);
  } catch (const std::exception& e) {
    if (error) *error = e.what();
    return std::nullopt;
  }
}

bool AdapterStore::Save(const AdapterSpec& spec, std::string* error) const {
  const auto path = AdapterPath(spec.adapter_id);
  util::EnsureDir(path.parent_path());
  std::ofstream out(path, std::ios::out | std::ios::trunc | std::ios::binary);
  if (!out.is_open()) {
    if (error) *error = "failed to open adapter file for write";
    return false;
  }
  out << ToJson(spec).dump(2);
  return true;
}

std::vector<std::string> AdapterStore::ListAdapterIds() const {
  std::vector<std::string> out;
  std::error_code ec;
  for (const auto& entry : std::filesystem::directory_iterator(root_dir_, ec)) {
    if (ec) break;
    if (!entry.is_regular_file()) continue;
    if (entry.path().extension() != ".json") continue;
    out.push_back(entry.path().stem().string());
  }
  return out;
}

}  // namespace aw::adapters
