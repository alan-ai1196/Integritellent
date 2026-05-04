#pragma once

#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "integrations/collab_runtime.h"

namespace aw::integrations
{

  class CollabSessionRegistry
  {
  public:
    void Upsert(const CollabSessionState &session);
    [[nodiscard]] std::optional<CollabSessionState> Find(const std::string &session_id) const;
    [[nodiscard]] std::vector<CollabSessionState> List() const;
    bool Update(const std::string &session_id,
                const std::function<bool(CollabSessionState &session)> &mutator);

  private:
    mutable std::mutex mu_;
    std::unordered_map<std::string, CollabSessionState> sessions_;
  };

  CollabSessionRegistry &GlobalCollabSessionRegistry();

} // namespace aw::integrations
