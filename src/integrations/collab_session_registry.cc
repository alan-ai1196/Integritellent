#include "integrations/collab_session_registry.h"

namespace aw::integrations
{

  void CollabSessionRegistry::Upsert(const CollabSessionState &session)
  {
    std::scoped_lock lock(mu_);
    sessions_[session.session_id] = session;
  }

  std::optional<CollabSessionState> CollabSessionRegistry::Find(const std::string &session_id) const
  {
    std::scoped_lock lock(mu_);
    const auto it = sessions_.find(session_id);
    if (it == sessions_.end())
    {
      return std::nullopt;
    }
    return it->second;
  }

  std::vector<CollabSessionState> CollabSessionRegistry::List() const
  {
    std::scoped_lock lock(mu_);
    std::vector<CollabSessionState> out;
    out.reserve(sessions_.size());
    for (const auto &[_, session] : sessions_)
    {
      out.push_back(session);
    }
    return out;
  }

  bool CollabSessionRegistry::Update(
      const std::string &session_id,
      const std::function<bool(CollabSessionState &session)> &mutator)
  {
    std::scoped_lock lock(mu_);
    const auto it = sessions_.find(session_id);
    if (it == sessions_.end())
    {
      return false;
    }
    return mutator(it->second);
  }

  CollabSessionRegistry &GlobalCollabSessionRegistry()
  {
    static CollabSessionRegistry registry;
    return registry;
  }

} // namespace aw::integrations
