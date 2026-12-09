# Transfer saves between devices — future work

Requested 2026-11-17. This is planned work; export/import is not implemented.

## Player flow

Add **Saves → Export save / Import save** to the launcher. Export creates one
portable save archive through Android's file picker, with a Share action for
Quick Share, USB, or a file provider. Import accepts that archive through the
file picker, shows the player/profile and save date, and offers a clear restore
action. No hand-edited paths, ADB, root, or copying the entire game installation.
Use the same archive format for Android and the existing desktop ports.

## Preserve identity and progress

Inventory the real guest save containers and associated profile identity before
implementation. The current review uses files/skate3/<XUID>/454108E6. Package
only the selected player's save data and the minimum identity metadata needed
by the guest content system, preserving directory structure. Do not include
retail game files, mod assets, shader caches, device graphics settings, logs,
authentication credentials, or unrelated profiles.

Include a versioned manifest with title ID, save/profile identity, title-update
version, timestamps, file sizes and SHA-256 hashes. Decide explicitly how to
restore into an existing profile versus retain the exported identity; do not
silently rewrite XUIDs or present incompatible saves as usable.

## Safe restore

Export/import only while the game is closed, so saves cannot change mid-copy.
Validate archive version, title, compatibility, checksums, file count and total
expanded size. Reject traversal, absolute paths, symlinks, duplicates and
malformed archives. Stage a complete import, retain a recoverable backup of any
existing save, then publish atomically. Never partially overwrite live saves.
Cancellation, low storage, revoked file-provider access and interrupted writes
must leave the original save usable. Show conflicts before replacing progress.

## Acceptance

Transfer RG → Honor and Honor → RG. Verify the selected profile, career progress,
team/skater details, challenge unlocks and saved replays actually load in-game;
make new progress and transfer it back. Verify a desktop round trip using the
same archive. Test an existing destination save, incompatible title update,
corrupt/truncated archive, cancellation and rollback. Stable/review packages
must both use the explicit picker flow without bypassing Android app isolation.
