# Rayman-style Seiyu Android port status

The isolated `chat.buku.skate3.pr123` build `2.1.0-review-rayman5` now contains freshly compiled Android ARM64 native libraries and the matching three-file Rayman asset. It is installed on the RG406V and Honor NIC-LX3. Stable installs and the original dirty source checkout were preserved.

The bundled installer verifies the OBJ, SKIN2 and atlas, stages the complete set, and preserves the previous mod directory. Seiyu remains selectable; Original Skater is the default. Device testing exposed an incorrect cross-garment bone mapping, now replaced with live garment-owned palette entries and distant-NPC exclusion.

The RG displays Seiyu at the board and follows player movement. Honor has verified complete game data, completed first-run review setup, and reaches touch-controlled skating. Full trick/grab and visual acceptance is not yet established. See [device review](DEVICE_REVIEW_2026-11-16.md) for evidence and remaining issues.

The earlier touch-only APK remains a separate historical artifact with the published native libraries. It must not be confused with this build. Neither build implements original online sessions or challenges.
