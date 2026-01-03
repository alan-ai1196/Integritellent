#pragma once

#include <filesystem>
#include <string>

namespace aw::integrations {

struct SupportBundleParams {
  std::filesystem::path out_dir;
  bool include_db = false;
  bool include_actions_tail = true;
  bool include_full_actions = false;
  bool include_snapshots = false;
  bool redact_urls = true;
  int actions_tail_lines = 2000;
};

struct SupportBundleResult {
  bool ok = false;
  std::filesystem::path bundle_path;
  std::filesystem::path bundle_dir;
  std::string error;
};

SupportBundleResult ExportSupportBundle(const SupportBundleParams& params);

}  // namespace aw::integrations
