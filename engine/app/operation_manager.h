#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "nlohmann/json.hpp"

namespace aw::app
{

    // Thread-safe in-memory operation tracker for user-facing long-running actions
    // (e.g., freeze snapshot, reindex logs). Designed to be safe-by-default:
    // - no blocking waits on UI/CEF thread
    // - deterministic terminal states (success/failed) with an error message
    class OperationManager
    {
    public:
        struct Status
        {
            std::string op_id;
            std::string kind;  // e.g. "freeze", "reindex"
            std::string state; // "pending" | "running" | "success" | "failed"

            int64_t started_at_ms = 0;
            int64_t updated_at_ms = 0;
            int64_t ended_at_ms = 0;

            std::string message;
            nlohmann::json details = nlohmann::json::object();

            int error_code = 0;
            std::string error;
        };

        OperationManager();

        // Creates an op in "running" state and returns its op_id.
        std::string Start(std::string kind,
                          std::string message,
                          nlohmann::json details = nlohmann::json::object());

        void UpdateMessage(const std::string &op_id, std::string message);
        void UpdateDetails(const std::string &op_id, nlohmann::json details_patch);

        void Succeed(const std::string &op_id,
                     std::string message,
                     nlohmann::json details_patch = nlohmann::json::object());

        void Fail(const std::string &op_id,
                  int error_code,
                  std::string error,
                  std::string message = "",
                  nlohmann::json details_patch = nlohmann::json::object());

        std::optional<Status> Get(const std::string &op_id) const;

    private:
        static int64_t NowUnixMs();
        std::string NextId(const std::string &kind);
        void PruneIfNeededLocked();

        mutable std::mutex mu_;
        std::unordered_map<std::string, Status> ops_;
        std::vector<std::string> order_;
        std::atomic<uint64_t> seq_{0};

        size_t max_ops_ = 256;
    };

} // namespace aw::app
