#include "integrations/snapshot_payload.h"

#include <filesystem>
#include <fstream>

#include "util/fs.h"
#include "util/hash.h"
#include "util/json_canon.h"

namespace aw::integrations {
namespace {

std::filesystem::path GetWorkspaceDir() {
  return util::GetAppDataDir() / "workspace";
}

std::filesystem::path GetSnapshotsDir() {
  return GetWorkspaceDir() / "snapshots";
}

std::string BuildPayloadRef(const std::string& snapshot_id) {
  return "snapshots/" + snapshot_id + ".json";
}

std::optional<std::filesystem::path> ResolvePayloadPath(const std::string& payload_ref,
                                                        std::string* error) {
  const auto root = GetWorkspaceDir();
  const auto candidate = root / util::Utf8ToPath(payload_ref);
  const auto canonical = util::TryCanonicalize(candidate);
  if (!canonical) {
    if (error) *error = "failed to canonicalize payload path";
    return std::nullopt;
  }
  if (!util::IsPathWithinRoot(*canonical, root)) {
    if (error) *error = "payload_ref escapes workspace";
    return std::nullopt;
  }
  return canonical;
}

bool WriteFile(const std::filesystem::path& path, const std::string& data,
               std::string* error) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out.is_open()) {
    if (error) *error = "failed to open snapshot payload file";
    return false;
  }
  out.write(data.data(), static_cast<std::streamsize>(data.size()));
  if (!out.good()) {
    if (error) *error = "failed to write snapshot payload file";
    return false;
  }
  return true;
}

}  // namespace

bool WriteSnapshotPayloadFile(const std::string& snapshot_id,
                              const nlohmann::json& payload,
                              SnapshotPayloadInfo* out,
                              std::string* error) {
  if (!out) {
    if (error) *error = "payload info output is null";
    return false;
  }
  if (snapshot_id.empty()) {
    if (error) *error = "snapshot_id is required";
    return false;
  }

  std::string canonical;
  try {
    canonical = util::DumpCanonical(payload);
  } catch (const std::exception& e) {
    if (error) *error = e.what();
    return false;
  }

  const std::string digest = util::Sha256Hex(canonical);
  if (digest.empty()) {
    if (error) *error = "failed to compute payload digest";
    return false;
  }

  const auto dir = GetSnapshotsDir();
  util::EnsureDir(dir);
  const auto path = dir / (snapshot_id + ".json");
  if (!WriteFile(path, canonical, error)) {
    return false;
  }

  out->payload_ref = BuildPayloadRef(snapshot_id);
  out->payload_digest = digest;
  out->payload_size = static_cast<int64_t>(canonical.size());
  return true;
}

bool ReadSnapshotPayloadFile(const std::string& payload_ref,
                             std::string* out_payload,
                             std::string* error) {
  if (!out_payload) {
    if (error) *error = "payload output is null";
    return false;
  }
  if (payload_ref.empty()) {
    if (error) *error = "payload_ref is required";
    return false;
  }

  const auto path = ResolvePayloadPath(payload_ref, error);
  if (!path) {
    return false;
  }

  const auto bytes = util::ReadFileBytes(*path);
  if (!bytes) {
    if (error) *error = "failed to read snapshot payload file";
    return false;
  }
  out_payload->assign(reinterpret_cast<const char*>(bytes->data()), bytes->size());
  return true;
}

}  // namespace aw::integrations
