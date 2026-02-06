#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

#include "nlohmann/json.hpp"

namespace aw::integrations {

inline constexpr const char* kStorageCategoryOfflineAssets = "offline_assets";
inline constexpr const char* kStorageCategoryQuickResumeState = "quick_resume_state";
inline constexpr const char* kStorageCategorySnapshotsWorkspace = "snapshots_workspace";
inline constexpr const char* kStorageCategorySnapshotsPane = "snapshots_pane";
inline constexpr const char* kStorageCategoryEnvPackagesMetadata = "env_packages_metadata";
inline constexpr const char* kStorageCategoryEnvPackagesSessionBlobs = "env_packages_session_blobs";
inline constexpr const char* kStorageCategoryPluginStorage = "plugin_storage";
inline constexpr const char* kStorageCategoryAuditLogs = "audit_logs";
inline constexpr const char* kStorageCategoryCollabCache = "collab_cache";
inline constexpr const char* kStorageCategoryTempCache = "temp_cache";

struct StorageQuotaConfig {
  uint64_t global_limit_bytes = 2ull * 1024ull * 1024ull * 1024ull;
  int gc_interval_hours = 24;
  bool silent_gc = false;
  bool degraded_mode = false;
  std::unordered_map<std::string, uint64_t> category_limits_bytes;
  nlohmann::json scopes = nlohmann::json::object();
};

struct StorageUsageSnapshot {
  uint64_t total_bytes = 0;
  std::unordered_map<std::string, uint64_t> by_category_bytes;
};

struct StorageGcCandidate {
  std::string category;
  std::filesystem::path path;
  uint64_t bytes = 0;
};

struct StorageGcPlan {
  bool over_quota = false;
  uint64_t total_bytes = 0;
  uint64_t global_limit_bytes = 0;
  uint64_t bytes_to_free = 0;
  std::unordered_map<std::string, uint64_t> by_category_bytes;
  std::vector<StorageGcCandidate> candidates;
  std::string error;
};

std::vector<std::string> StorageCategories();
StorageQuotaConfig DefaultStorageQuotaConfig();
StorageQuotaConfig ParseStorageQuotaConfig(const nlohmann::json& settings);
nlohmann::json SerializeStorageQuotaConfig(const StorageQuotaConfig& config);
bool ValidateStorageQuotaHierarchy(const nlohmann::json& scopes, std::string* error);
StorageUsageSnapshot ComputeStorageUsage(const std::filesystem::path& appdata_dir);
StorageGcPlan BuildStorageGcPlan(const std::filesystem::path& appdata_dir,
                                 const StorageQuotaConfig& config);
bool ApplyStorageGcPlan(const StorageGcPlan& plan,
                        bool prefer_recycle_bin,
                        size_t* deleted_entries,
                        uint64_t* freed_bytes,
                        std::string* error);
bool ShouldBlockNewPersistentAssets(const StorageQuotaConfig& config);

}  // namespace aw::integrations

