# Original online sessions and challenges

Target confirmed by Buku on 2026-11-16: the original game's online sessions
and challenges, with a straightforward create/join flow. A free-skate ghost or
pose relay does not satisfy this target. This document is an implementation
plan, not a claim that multiplayer currently works.

## What the current code supports

The reviewed app uses runtime `edd4344723ecac3ffa18c5dcd2fcc268f468ff9e`.
Read these paths relative to `third_party/rexglue-sdk`:

| Area | Source | Observed gap |
| --- | --- | --- |
| Addressing | `src/kernel/xam/xam_net.cpp`, `NetDll_XNetGetTitleXnAddr_entry` | Loopback address, zero online address/port, fixed MAC and STATIC status |
| Address translation | same file, XnAddr/InAddr conversions | Error returns; InAddrToString writes a placeholder |
| Connectivity and DNS | same file, GetEthernetLinkStatus / DnsLookup | No link; DNS allocates an error result and signals completion without resolving |
| Session lifecycle | `src/kernel/xam/apps/xgi_app.cpp` | Create, join, start, search and details cases log/read parameters and return success without maintaining the required session data |

These are inspected implementation gaps, not proof that every function is
required on Skate 3's selected online path. Trace the game before deciding which
ones to implement first. Do not make every stub return success or globally mark
the profile signed in: that can advance the game into invalid state.

The pre-existing local multiplayer experiment exchanges skater poses through a
relay. It does not replicate the game's online challenge lifecycle or scores.
Preserve that work, but do not ship it under an "original multiplayer" label.

## Existing projects to learn from

[Skate3BlazeServer](https://github.com/skate6743/Skate3BlazeServer) documents
matchmaking, friends-list invitations, lobby relays and park sharing for
RPCS3/PS3. At source commit `f248282ce91f856cbeb2f623adc966df0adfe0e3`:

- `Blaze/Routers/AuthenticationRouter.cs` handles `ps3Login`, not Xbox login.
- `Servers/Models/UserPlatform.cs` lists RPCS3 and PS3.
- An `XboxLoginRequest` model exists, but that alone is not an implemented login path.

These files are under `Skate Custom Server/`. The Xbox 360 recompile cannot be
assumed to work by pointing its DNS at this service. Determine the Xbox auth,
address and game-session differences first. No public service has been probed
with a game client or modified as part of this review. No server code has been
copied; confirm licensing and obtain any needed permission before reuse.

[Xenia netplay](https://github.com/AdrianCassar/xenia-canary) is another relevant
reference for Xbox session/service behavior. Its published compatibility list
reviewed on this date did not provide a Skate 3 entry. It is not evidence that
this Android port's online path already works.

## Implementation order and acceptance gates

### 1. Trace the original connection attempt

Use a separate opt-in research build on a developer device. Record call names,
return codes, guest call sites, completion order, and transitions from opening
the original Online menu to failure. Start with profile sign-in, service
discovery, DNS, sockets, Blaze requests and XSession calls. Do not log tickets,
tokens, passwords, chat, or packet bodies. Keep offline behavior unchanged.

Deliverable: a reproducible trace and call-order map that identifies the first
actual blocking call. Static stubs alone cannot establish the complete flow.

### 2. Implement the required Xbox compatibility services

Implement only the services exercised by the trace, including guest-memory
ownership and correct asynchronous completion. Add host tests for buffer sizes,
endianness, cancellation, stale handles, failed DNS, timeout and disconnect.
Session search must return valid initialized result buffers, not an empty
success. IDs must be unique and session membership must have a real lifecycle.

Gate: create/query/join/leave paths behave consistently against a controlled
test backend, including failures; existing offline and startup tests still pass.

### 3. Connect a compatible community backend

Use a local/private test service first. Map the Xbox Blaze login and game-manager
messages from observed client traffic. Use explicit community identities; do
not pretend an EA/Xbox account has authenticated. Keep any endpoint override
scoped to the game's networking layer, not the Android system DNS settings.

Gate: two independent ARM64 devices authenticate to the test service, discover
one original game session, join and leave repeatedly with correct membership.
The existing game must create remote players and boards; no NPC puppet substitute.

### 4. Complete an original challenge

Verify both players see the same challenge, countdown, scores, completion,
rematch and return-to-session state. Test map transitions and spawn locations.
Require compatible title updates and multiplayer-relevant physics settings;
allow different graphics quality when it does not change simulation behavior.
Character mods must not change the simulation or leave missing remote models.

Gate: two devices complete a repeatable challenge test, with synchronized
results, then continue skating. Test host departure, pause/background, lost
Wi-Fi, reconnect, latency, jitter and packet loss. No save corruption.

### 5. Make joining simple

Wrap the working original session system with Create Session / Join Session,
friend invites or a short join code. Do not make users type IPs, edit config
files or forward ports. Relay deployment, bandwidth, abuse controls and account
privacy need a separate operational review before a public service is launched.

Release gate: same-network and separate-network tests, at least one RG-class
Mali device and one Snapdragon device, sustained challenge play, and an offline
regression pass. Until those gates pass, keep multiplayer out of the stable
download and do not advertise working original online play or cross-play.
