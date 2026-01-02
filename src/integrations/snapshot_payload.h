#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "nlohmann/json.hpp"

namespace aw::integrations {

struct SnapshotPayloadInfo {
  std::string payload_ref;
  std::string payload_digest;
  int64_t payload_size = 0;
};

bool WriteSnapshotPayloadFile(const std::string& snapshot_id,
                              const nlohmann::json& payload,
                              SnapshotPayloadInfo* out,
                              std::string* error);

bool ReadSnapshotPayloadFile(const std::string& payload_ref,
                             std::string* out_payload,
                             std::string* error);

}  // namespace aw::integrations
