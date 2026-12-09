#include "../../src/online/session_registry.h"
#include <cassert>
#include <thread>
#include <iostream>
using namespace skate3::online;
int main() {
  SessionRegistry registry;
  assert(!registry.Create(0, 2));
  assert(!registry.Create(1, 0));
  assert(!registry.Create(1, 65));
  auto id = *registry.Create(1, 2);
  assert(registry.Search().size() == 1);
  assert(registry.Join(id, 0) == SessionResult::invalid);
  assert(registry.Join(id, 2) == SessionResult::ok);
  assert(registry.Join(id, 2) == SessionResult::ok);
  assert(registry.Join(id, 3) == SessionResult::full);
  assert(registry.Search().empty());
  auto snapshot = *registry.Details(id);
  assert(registry.Transition(id, 2, SessionState::playing) == SessionResult::not_member);
  assert(registry.Transition(id, 1, SessionState::ended) == SessionResult::wrong_state);
  assert(registry.Transition(id, 1, SessionState::playing) == SessionResult::ok);
  assert(registry.Join(id, 3) == SessionResult::wrong_state);
  assert(registry.Transition(id, 1, SessionState::ended) == SessionResult::ok);
  assert(registry.Transition(id, 1, SessionState::lobby) == SessionResult::ok);
  assert(registry.Leave(id, 2) == SessionResult::ok);
  assert(snapshot.members.size() == 2);
  assert(registry.Leave(id, 2) == SessionResult::not_member);
  assert(registry.Leave(id, 1) == SessionResult::ok);
  assert(!registry.Details(id));
  assert(registry.Join(id, 2) == SessionResult::missing);
  auto next = *registry.Create(10, 8);
  assert(next != id);
  std::vector<std::thread> clients;
  for (uint64_t i = 11; i < 111; ++i)
    clients.emplace_back([&, i] { registry.Join(next, i); });
  for (auto& t : clients) t.join();
  assert(registry.Details(next)->members.size() == 8);
  for (int i = 0; i < 255; ++i) assert(registry.Create(20 + i, 2));
  assert(!registry.Create(999, 2));
  std::cout << "PASS: lifecycle, capacity, duplicate joins, stale IDs, snapshots, host departure, concurrent joins, bounded growth\n";
}
