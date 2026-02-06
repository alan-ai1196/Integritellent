#include "integrations/storage_governance.h"

#include <algorithm>
#include <array>
#include <optional>
#include <system_error>
#include <utility>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

namespace aw::integrations {
namespace {

using nlohmann::json;

constexpr std::array<const char*, 10> kCategories = {
    kStorageCategoryOfflineAssets,
    kStorageCategoryQuickResumeState,
    kStorageCategorySnapshotsWorkspace,
    kStorageCategorySnapshotsPane,
    kStorageCategoryEnvPackagesMetadata,
    kStorageCategoryEnvPackagesSessionBlobs,
    kStorageCategoryPluginStorage,
    kStorageCategoryAuditLogs,
    kStorageCategoryCollabCache,
    kStorageCategoryTempCache,
};

constexpr std::array<const char*, 10> kGcPriority = {
    kStorageCategoryTempCache,
    kStorageCategoryCollabCache,
    kStorageCategoryOfflineAssets,
    kStorageCategoryQuickResumeState,
    kStorageCategorySnapshotsWorkspace,
    kStorageCategorySnapshotsPane,
    kStorageCategoryAuditLogs,
    kStorageCategoryPluginStorage,
    kStorageCategoryEnvPackagesSessionBlobs,
    kStorageCategoryEnvPackagesMetadata,
};

bool PathExists(const std::filesystem::path& path) {
  std::error_code ec;
  return std::filesystem::exists(path, ec) && !ec;
}

uint64_t FileOrDirBytes(const std::filesystem::path& path) {
  std::error_code ec;
  if (!std::filesystem::exists(path, ec) || ec) {
    return 0;
  }
  if (std::filesystem::is_regular_file(path, ec)) {
    const auto size = std::filesystem::file_size(path, ec);
    return ec ? 0 : static_cast<uint64_t>(size);
  }
  if (!std::filesystem::is_directory(path, ec) || ec) {
    return 0;
  }
  uint64_t total = 0;
  for (std::filesystem::recursive_directory_iterator it(path, ec), end; it != end && !ec;
       it.increment(ec)) {
    if (!it->is_regular_file(ec) || ec) {
      ec.clear();
      continue;
    }
    const auto size = it->file_size(ec);
    if (!ec) {
      total += static_cast<uint64_t>(size);
    }
    ec.clear();
  }
  return total;
}

std::vector<std::filesystem::path> CategoryRoots(const std::filesystem::path& appdata_dir,
                                                 const std::string& category) {
  std::vector<std::filesystem::path> roots;
  if (category == kStorageCategoryOfflineAssets) {
    const auto workspaces_root = appdata_dir / "workspaces";
    std::error_code ec;
    if (PathExists(workspaces_root) && std::filesystem::is_directory(workspaces_root, ec)) {
      for (std::filesystem::directory_iterator it(workspaces_root, ec), end; it != end && !ec;
           it.increment(ec)) {
        if (!it->is_directory(ec) || ec) {
          ec.clear();
          continue;
        }
        const auto offline = it->path() / "offline";
        if (PathExists(offline)) {
          roots.push_back(offline);
        }
      }
    }
    return roots;
  }
  if (category == kStorageCategoryQuickResumeState) {
    const auto workspaces_root = appdata_dir / "workspaces";
    std::error_code ec;
    if (PathExists(workspaces_root) && std::filesystem::is_directory(workspaces_root, ec)) {
      for (std::filesystem::directory_iterator it(workspaces_root, ec), end; it != end && !ec;
           it.increment(ec)) {
        if (!it->is_directory(ec) || ec) {
          ec.clear();
          continue;
        }
        const auto quick_resume = it->path() / "quick_resume";
        if (PathExists(quick_resume)) {
          roots.push_back(quick_resume);
        }
      }
    }
    return roots;
  }
  if (category == kStorageCategorySnapshotsWorkspace) {
    const auto p = appdata_dir / "workspace" / "snapshots";
    if (PathExists(p)) {
      roots.push_back(p);
    }
    return roots;
  }
  if (category == kStorageCategorySnapshotsPane) {
    const auto p = appdata_dir / "workspace" / "pane_snapshots";
    if (PathExists(p)) {
      roots.push_back(p);
    }
    return roots;
  }
  if (category == kStorageCategoryEnvPackagesMetadata) {
    const auto p = appdata_dir / "env_packages" / "metadata";
    if (PathExists(p)) {
      roots.push_back(p);
    }
    return roots;
  }
  if (category == kStorageCategoryEnvPackagesSessionBlobs) {
    const auto p = appdata_dir / "env_packages" / "session_blobs";
    if (PathExists(p)) {
      roots.push_back(p);
    }
    return roots;
  }
  if (category == kStorageCategoryPluginStorage) {
    const auto p = appdata_dir / "plugins" / "storage";
    if (PathExists(p)) {
      roots.push_back(p);
    }
    return roots;
  }
  if (category == kStorageCategoryAuditLogs) {
    const auto logs_dir = appdata_dir / "logs";
    if (PathExists(logs_dir)) {
      roots.push_back(logs_dir);
    }
    const auto actions_log = appdata_dir / "actions.log";
    if (PathExists(actions_log)) {
      roots.push_back(actions_log);
    }
    return roots;
  }
  if (category == kStorageCategoryCollabCache) {
    const auto p = appdata_dir / "collab_cache";
    if (PathExists(p)) {
      roots.push_back(p);
    }
    return roots;
  }
  if (category == kStorageCategoryTempCache) {
    const auto p = appdata_dir / "temp_cache";
    if (PathExists(p)) {
      roots.push_back(p);
    }
    return roots;
  }
  return roots;
}

bool DeletePathPreferRecycleBin(const std::filesystem::path& path,
                                bool prefer_recycle_bin,
                                std::string* error) {
  std::error_code ec;
  if (!std::filesystem::exists(path, ec) || ec) {
    return true;
  }
#ifdef _WIN32
  if (prefer_recycle_bin) {
    std::wstring from = path.wstring();
    from.push_back(L'\0');
    SHFILEOPSTRUCTW op{};
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT;
    const int rc = SHFileOperationW(&op);
    if (rc != 0 || op.fAnyOperationsAborted) {
      if (error) {
        *error = "failed to move path to recycle bin: " + path.string();
      }
      return false;
    }
    return true;
  }
#else
  (void)prefer_recycle_bin;
#endif

  if (std::filesystem::is_directory(path, ec) && !ec) {
    std::filesystem::remove_all(path, ec);
  } else {
    std::filesystem::remove(path, ec);
  }
  if (ec) {
    if (error) {
      *error = ec.message();
    }
    return false;
  }
  return true;
}

uint64_t ClampNonNegativeInt64(int64_t v, uint64_t fallback_value) {
  if (v <= 0) {
    return fallback_value;
  }
  return static_cast<uint64_t>(v);
}

}  // namespace

std::vector<std::string> StorageCategories() {
  return std::vector<std::string>(kCategories.begin(), kCategories.end());
}

StorageQuotaConfig DefaultStorageQuotaConfig() {
  StorageQuotaConfig cfg;
  cfg.category_limits_bytes = {
      {kStorageCategoryOfflineAssets, 1024ull * 1024ull * 1024ull},
      {kStorageCategoryQuickResumeState, 256ull * 1024ull * 1024ull},
      {kStorageCategorySnapshotsWorkspace, 512ull * 1024ull * 1024ull},
      {kStorageCategorySnapshotsPane, 256ull * 1024ull * 1024ull},
      {kStorageCategoryEnvPackagesMetadata, 64ull * 1024ull * 1024ull},
      {kStorageCategoryEnvPackagesSessionBlobs, 256ull * 1024ull * 1024ull},
      {kStorageCategoryPluginStorage, 256ull * 1024ull * 1024ull},
      {kStorageCategoryAuditLogs, 256ull * 1024ull * 1024ull},
      {kStorageCategoryCollabCache, 256ull * 1024ull * 1024ull},
      {kStorageCategoryTempCache, 256ull * 1024ull * 1024ull},
  };
  cfg.scopes = json::object({
      {"global_limit_bytes", cfg.global_limit_bytes},
      {"workspace_limit_bytes", cfg.global_limit_bytes},
      {"env_limit_bytes", cfg.global_limit_bytes},
      {"plugin_limit_bytes", cfg.global_limit_bytes},
  });
  return cfg;
}

StorageQuotaConfig ParseStorageQuotaConfig(const nlohmann::json& settings) {
  auto cfg = DefaultStorageQuotaConfig();
  if (!settings.is_object()) {
    return cfg;
  }
  const auto storage = settings.contains("storage_governance") && settings.at("storage_governance").is_object()
                           ? settings.at("storage_governance")
                           : json::object();
  if (storage.contains("global_limit_bytes") && storage.at("global_limit_bytes").is_number_integer()) {
    cfg.global_limit_bytes = ClampNonNegativeInt64(storage.at("global_limit_bytes").get<int64_t>(),
                                                   cfg.global_limit_bytes);
  }
  if (storage.contains("gc_interval_hours") && storage.at("gc_interval_hours").is_number_integer()) {
    const int raw = storage.at("gc_interval_hours").get<int>();
    cfg.gc_interval_hours = std::clamp(raw, 1, 24 * 30);
  }
  cfg.silent_gc = storage.value("silent_gc", false);
  cfg.degraded_mode = storage.value("degraded_mode", false);
  if (storage.contains("limits") && storage.at("limits").is_object()) {
    const auto& limits = storage.at("limits");
    for (const auto& category : kCategories) {
      if (limits.contains(category) && limits.at(category).is_number_integer()) {
        cfg.category_limits_bytes[category] =
            ClampNonNegativeInt64(limits.at(category).get<int64_t>(),
                                  cfg.category_limits_bytes[category]);
      }
    }
  }
  if (storage.contains("scopes") && storage.at("scopes").is_object()) {
    cfg.scopes = storage.at("scopes");
  }
  return cfg;
}

nlohmann::json SerializeStorageQuotaConfig(const StorageQuotaConfig& config) {
  json limits = json::object();
  for (const auto& [category, bytes] : config.category_limits_bytes) {
    limits[category] = static_cast<int64_t>(bytes);
  }
  json out = json::object();
  out["global_limit_bytes"] = static_cast<int64_t>(config.global_limit_bytes);
  out["gc_interval_hours"] = config.gc_interval_hours;
  out["silent_gc"] = config.silent_gc;
  out["degraded_mode"] = config.degraded_mode;
  out["limits"] = limits;
  out["scopes"] = config.scopes.is_object() ? config.scopes : json::object();
  return out;
}

bool ValidateStorageQuotaHierarchy(const nlohmann::json& scopes, std::string* error) {
  if (!scopes.is_object()) {
    return true;
  }
  auto read_int = [&](const char* key) -> std::optional<int64_t> {
    if (!scopes.contains(key) || !scopes.at(key).is_number_integer()) {
      return std::nullopt;
    }
    return scopes.at(key).get<int64_t>();
  };
  const auto global_limit = read_int("global_limit_bytes");
  const auto workspace_limit = read_int("workspace_limit_bytes");
  const auto env_limit = read_int("env_limit_bytes");
  const auto plugin_limit = read_int("plugin_limit_bytes");
  if (global_limit && workspace_limit && *workspace_limit > *global_limit) {
    if (error) {
      *error = "workspace limit must not exceed global limit";
    }
    return false;
  }
  if (global_limit && env_limit && *env_limit > *global_limit) {
    if (error) {
      *error = "env limit must not exceed global limit";
    }
    return false;
  }
  if (global_limit && plugin_limit && *plugin_limit > *global_limit) {
    if (error) {
      *error = "plugin limit must not exceed global limit";
    }
    return false;
  }
  return true;
}

StorageUsageSnapshot ComputeStorageUsage(const std::filesystem::path& appdata_dir) {
  StorageUsageSnapshot usage;
  for (const auto& category : kCategories) {
    uint64_t category_total = 0;
    for (const auto& root : CategoryRoots(appdata_dir, category)) {
      category_total += FileOrDirBytes(root);
    }
    usage.by_category_bytes[category] = category_total;
    usage.total_bytes += category_total;
  }
  return usage;
}

StorageGcPlan BuildStorageGcPlan(const std::filesystem::path& appdata_dir,
                                 const StorageQuotaConfig& config) {
  StorageGcPlan plan;
  const auto usage = ComputeStorageUsage(appdata_dir);
  plan.total_bytes = usage.total_bytes;
  plan.global_limit_bytes = config.global_limit_bytes;
  plan.by_category_bytes = usage.by_category_bytes;

  bool category_over_limit = false;
  for (const auto& category : kCategories) {
    const auto used = usage.by_category_bytes.contains(category)
                          ? usage.by_category_bytes.at(category)
                          : 0;
    const auto it = config.category_limits_bytes.find(category);
    if (it != config.category_limits_bytes.end() && used > it->second) {
      category_over_limit = true;
    }
  }

  plan.over_quota = usage.total_bytes > config.global_limit_bytes || category_over_limit;
  if (!plan.over_quota) {
    return plan;
  }
  if (usage.total_bytes > config.global_limit_bytes) {
    plan.bytes_to_free = usage.total_bytes - config.global_limit_bytes;
  }

  for (const auto& category : kGcPriority) {
    for (const auto& root : CategoryRoots(appdata_dir, category)) {
      const auto bytes = FileOrDirBytes(root);
      if (bytes == 0) {
        continue;
      }
      StorageGcCandidate candidate;
      candidate.category = category;
      candidate.path = root;
      candidate.bytes = bytes;
      plan.candidates.push_back(std::move(candidate));
    }
  }

  return plan;
}

bool ApplyStorageGcPlan(const StorageGcPlan& plan,
                        bool prefer_recycle_bin,
                        size_t* deleted_entries,
                        uint64_t* freed_bytes,
                        std::string* error) {
  if (deleted_entries) {
    *deleted_entries = 0;
  }
  if (freed_bytes) {
    *freed_bytes = 0;
  }
  if (!plan.over_quota) {
    return true;
  }

  uint64_t released = 0;
  size_t deleted = 0;
  for (const auto& candidate : plan.candidates) {
    std::string delete_err;
    if (!DeletePathPreferRecycleBin(candidate.path, prefer_recycle_bin, &delete_err)) {
      if (error) {
        *error = delete_err.empty() ? "failed to delete gc candidate" : delete_err;
      }
      return false;
    }
    released += candidate.bytes;
    deleted += 1;
    if (released >= plan.bytes_to_free) {
      break;
    }
  }
  if (deleted_entries) {
    *deleted_entries = deleted;
  }
  if (freed_bytes) {
    *freed_bytes = released;
  }
  return true;
}

bool ShouldBlockNewPersistentAssets(const StorageQuotaConfig& config) {
  return config.degraded_mode;
}

}  // namespace aw::integrations
