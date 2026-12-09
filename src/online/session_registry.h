#pragma once

#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <vector>

// Host-side session lifecycle for the original online implementation.
// Not an authentication service or a substitute for guest XSession marshalling.
namespace skate3::online {
enum class SessionState { lobby, playing, ended };
enum class SessionResult { ok, missing, invalid, full, wrong_state, not_member };
struct Session {
  uint64_t id;
  uint64_t host;
  uint32_t capacity;
  SessionState state = SessionState::lobby;
  std::vector<uint64_t> members;
};

class SessionRegistry {
 public:
  std::optional<uint64_t> Create(uint64_t host, uint32_t capacity) {
    std::lock_guard lock(mutex_);
    // Bound both individual sessions and registry growth before accepting data.
    if (!host || !capacity || capacity > 64 || sessions_.size() >= 256 || !next_id_)
      return std::nullopt;
    uint64_t id = next_id_++;
    sessions_.emplace(id, Session{id, host, capacity, SessionState::lobby, {host}});
    return id;
  }

  SessionResult Join(uint64_t id, uint64_t member) {
    std::lock_guard lock(mutex_);
    auto it = sessions_.find(id);
    if (it == sessions_.end()) return SessionResult::missing;
    if (!member) return SessionResult::invalid;
    auto& s = it->second;
    if (s.state != SessionState::lobby) return SessionResult::wrong_state;
    for (auto existing : s.members) if (existing == member) return SessionResult::ok;
    if (s.members.size() >= s.capacity) return SessionResult::full;
    s.members.push_back(member);
    return SessionResult::ok;
  }

  SessionResult Transition(uint64_t id, uint64_t actor, SessionState next) {
    std::lock_guard lock(mutex_);
    auto it = sessions_.find(id);
    if (it == sessions_.end()) return SessionResult::missing;
    auto& s = it->second;
    if (actor != s.host) return SessionResult::not_member;
    if (!((s.state == SessionState::lobby && next == SessionState::playing) ||
          (s.state == SessionState::playing && next == SessionState::ended) ||
          (s.state == SessionState::ended && next == SessionState::lobby)))
      return SessionResult::wrong_state;
    s.state = next;
    return SessionResult::ok;
  }

  SessionResult Leave(uint64_t id, uint64_t member) {
    std::lock_guard lock(mutex_);
    auto it = sessions_.find(id);
    if (it == sessions_.end()) return SessionResult::missing;
    auto& s = it->second;
    for (auto m = s.members.begin(); m != s.members.end(); ++m) {
      if (*m != member) continue;
      if (member == s.host) sessions_.erase(it); // No implicit, untested host migration.
      else s.members.erase(m);
      return SessionResult::ok;
    }
    return SessionResult::not_member;
  }

  std::optional<Session> Details(uint64_t id) const {
    std::lock_guard lock(mutex_);
    auto it = sessions_.find(id);
    if (it == sessions_.end()) return std::nullopt;
    return it->second; // Snapshot: callers never retain registry-owned pointers.
  }

  std::vector<Session> Search() const {
    std::lock_guard lock(mutex_);
    std::vector<Session> result;
    for (const auto& [id, s] : sessions_)
      if (s.state == SessionState::lobby && s.members.size() < s.capacity)
        result.push_back(s);
    return result;
  }

 private:
  mutable std::mutex mutex_;
  uint64_t next_id_ = 1;
  std::map<uint64_t, Session> sessions_;
};
} // namespace skate3::online
