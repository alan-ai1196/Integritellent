#include "app/operation_manager.h"

#include <chrono>
#include <utility>

namespace aw::app
{
    namespace
    {
        int64_t NowUnixMsImpl()
        {
            using namespace std::chrono;
            return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
        }
    } // namespace

    OperationManager::OperationManager() = default;

    int64_t OperationManager::NowUnixMs() { return NowUnixMsImpl(); }

    std::string OperationManager::NextId(const std::string &kind)
    {
        const uint64_t n = ++seq_;
        return kind + "-" + std::to_string(NowUnixMs()) + "-" + std::to_string(n);
    }

    void OperationManager::PruneIfNeededLocked()
    {
        if (order_.size() <= max_ops_)
        {
            return;
        }
        const size_t drop = order_.size() - max_ops_;
        for (size_t i = 0; i < drop; i++)
        {
            ops_.erase(order_[i]);
        }
        order_.erase(order_.begin(), order_.begin() + static_cast<std::ptrdiff_t>(drop));
    }

    std::string OperationManager::Start(std::string kind,
                                        std::string message,
                                        nlohmann::json details)
    {
        Status st;
        st.kind = std::move(kind);
        st.op_id = NextId(st.kind);
        st.state = "running";
        st.started_at_ms = NowUnixMs();
        st.updated_at_ms = st.started_at_ms;
        st.message = std::move(message);
        st.details = std::move(details);

        std::lock_guard<std::mutex> lock(mu_);
        ops_[st.op_id] = st;
        order_.push_back(st.op_id);
        PruneIfNeededLocked();
        return st.op_id;
    }

    void OperationManager::UpdateMessage(const std::string &op_id, std::string message)
    {
        std::lock_guard<std::mutex> lock(mu_);
        auto it = ops_.find(op_id);
        if (it == ops_.end())
        {
            return;
        }
        it->second.message = std::move(message);
        it->second.updated_at_ms = NowUnixMs();
    }

    void OperationManager::UpdateDetails(const std::string &op_id, nlohmann::json details_patch)
    {
        std::lock_guard<std::mutex> lock(mu_);
        auto it = ops_.find(op_id);
        if (it == ops_.end())
        {
            return;
        }
        if (!it->second.details.is_object())
        {
            it->second.details = nlohmann::json::object();
        }
        if (details_patch.is_object())
        {
            for (auto &kv : details_patch.items())
            {
                it->second.details[kv.key()] = kv.value();
            }
        }
        it->second.updated_at_ms = NowUnixMs();
    }

    void OperationManager::Succeed(const std::string &op_id,
                                   std::string message,
                                   nlohmann::json details_patch)
    {
        std::lock_guard<std::mutex> lock(mu_);
        auto it = ops_.find(op_id);
        if (it == ops_.end())
        {
            return;
        }
        it->second.state = "success";
        it->second.ended_at_ms = NowUnixMs();
        it->second.updated_at_ms = it->second.ended_at_ms;
        if (!message.empty())
        {
            it->second.message = std::move(message);
        }
        if (details_patch.is_object())
        {
            for (auto &kv : details_patch.items())
            {
                it->second.details[kv.key()] = kv.value();
            }
        }
    }

    void OperationManager::Fail(const std::string &op_id,
                                int error_code,
                                std::string error,
                                std::string message,
                                nlohmann::json details_patch)
    {
        std::lock_guard<std::mutex> lock(mu_);
        auto it = ops_.find(op_id);
        if (it == ops_.end())
        {
            return;
        }
        it->second.state = "failed";
        it->second.error_code = error_code;
        it->second.error = std::move(error);
        it->second.ended_at_ms = NowUnixMs();
        it->second.updated_at_ms = it->second.ended_at_ms;
        if (!message.empty())
        {
            it->second.message = std::move(message);
        }
        if (details_patch.is_object())
        {
            for (auto &kv : details_patch.items())
            {
                it->second.details[kv.key()] = kv.value();
            }
        }
    }

    std::optional<OperationManager::Status> OperationManager::Get(const std::string &op_id) const
    {
        std::lock_guard<std::mutex> lock(mu_);
        auto it = ops_.find(op_id);
        if (it == ops_.end())
        {
            return std::nullopt;
        }
        return it->second;
    }

} // namespace aw::app
