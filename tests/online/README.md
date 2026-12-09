# Original multiplayer implementation tests

The session registry is an isolated first component, not playable multiplayer.
It is not yet wired into the runtime, a server, or the original game UI.

Run from the repository root:

```sh
clang++ -std=c++20 -O1 -g -fsanitize=address,undefined -pthread tests/online/session_registry_test.cpp -o /tmp/skate3-session-test
/tmp/skate3-session-test
```

Coverage: create/search/details, unique process-local IDs, join idempotence,
capacity enforcement, start/end/rematch transitions, snapshot ownership,
host departure, stale handles, concurrent joins and bounded registry growth.

Current limitations and integration requirements:

- IDs are process-local. A backend must allocate globally meaningful identities.
- Caller identity must come from an authenticated connection, not an arbitrary
  request field. The registry is not an authentication boundary.
- Capacity bounds are defensive implementation limits, not verified game limits.
- Public/private slots, invited members, reservations, session properties,
  matchmaking filters and disconnect expiry still need implementation.
- No guest ABI buffers or asynchronous XSession completion are implemented yet.
- Host departure closes the session; migration must not be advertised.
- No network transport, challenge replication or two-device test exists yet.

Do not enable an Online button or change sign-in status based on these tests.
The next integration gate is a trace of the original Xbox client connection
path, followed by tested guest ABI adapters and a compatible private backend.

## DNS implementation

The runtime research branch now implements `NetDll_XNetDnsLookup` using the
host IPv4 resolver when `xnet_host_dns = true`. The default remains false.
Results are bounded to eight unique IPv4 addresses; guest result memory is
initialized and published before its completion event is signaled. Invalid
event handles and allocation failures return errors instead of asserting.
The resolver reports Xbox/WinSock status values, not platform errno values.

```sh
clang++ -std=c++20 -fsanitize=address,undefined tests/online/dns_test.cpp -o /tmp/skate3-dns-test
/tmp/skate3-dns-test
python3 tests/online/check-dns-bridge.py
```

Both host tests pass. The resolver test also compiles to an Android ARM64
object using NDK 27.2.12479018, API 33. The bridge test compiles the actual
production function with host memory/event doubles; it is not a full runtime
build or on-device integration test.

This first resolver is synchronous and may block on a real DNS lookup. Before
enabling it for players, implement bounded asynchronous resolution with shutdown
and cancellation ownership. It does not implement authentication, matchmaking,
XSession ABI integration, player replication, or original challenges. No new
multiplayer APK has been produced, and public builds remain unchanged.
