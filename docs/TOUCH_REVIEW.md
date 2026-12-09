# Touch update review

Private review, 2026-11-16. This is not a published stable or QA update.
Base app: `e1b28c185d578c22e3a630f6f3b13ed123462a43`.
Pinned runtime: `edd4344723ecac3ffa18c5dcd2fcc268f468ff9e` (unchanged).

## Included

- The launcher ON/OFF switch from weeeeeeeeees1's [PR #440](https://github.com/Buku313/Skate3-Mobile/pull/440), head `9a3f5e6705a9743427b1fa5919bcfda4a1d250cf`.
- OFF removes the overlay, including the floating TOUCH button. Unset preferences default to OFF with a physical controller and ON without one. Explicit choices are preserved.
- Automatic mode reacts to controller add/remove events. Explicit OFF is not changed on disconnect.
- Turning ON also clears an earlier in-game Hide preference.
- u/antideodorant's ten supplied icons, traced as transparent SVG and Android vectors, with launcher and source credits. No image downloads at runtime.
- Combined LT+RT grab button. Separate triggers remain available and overlapping holds are combined.
- Input release on pause, cancel, resizing, detach and overlay removal. The compact hidden toggle keeps a minimum 48 dp hit area.

The review APK uses `chat.buku.skate3.pr123`, the existing isolated review
package, and a debug signature. It does not replace stable or QA. It may replace
an older private review app with this package and signing key. It does not
automatically update. Game data setup is separate from stable.

Native payload source: the published `v2.1.0/Skate3-Mobile-Android.apk`, SHA-256
`1a558122d7f88d0ce04a1660b3cbb26bb3efc6a44ebe6b64e8f18bd225d6b772`.
The post-build check compares all five libraries and bundled assets byte-for-byte.
No renderer, audio, game-code or native networking changes are included.

## PR review decisions

PR #440 also requests a process restart by launching the same Activity and then
unconditionally killing the current process. Its contributor has not tested
that path on a physical device. A successful Activity launch request does not
itself prove a new process is ready; the catch path kills the process too.
Keep that change separate until lifecycle and failed-start cases are tested.
The JNI APIs it calls do exist in the current pinned runtime; missing symbols
are not the reason for withholding it.

[PR #84](https://github.com/Buku313/Skate3-Mobile/pull/84) by darchap adds a Custom
graphics profile. It targets an older app base and changes the runtime pin to
`99fd4b6b15bbb44a6215cee2f2393359bd319481`, not the current v2.1 runtime.
Rebase and review that runtime delta before combining it with compatibility
fixes. Test preset transitions and saved Custom settings separately. It has
not been merged into this review.

Neither PR has been merged on GitHub by this work. No public update feeds,
download links or version numbers have been changed.

## Checks

- Android review Java/resource compilation and APK assembly pass.
- Android lint: no errors. Warnings remain, including traced vector path complexity and pre-existing SDL/Android warnings. Cached drawables avoid loading icons per frame; actual device frame cost still needs measurement.
- All ten host regression groups pass: startup, audio, shaders, I/O, guest guards, textures, release paths, updates, mod submissions and touch.
- Host touch tests exercise production Java with Android API test doubles. They do not validate Android dispatch, actual vector rasterization or physical controller hotplug.
- SVG source previews have been visually inspected.
- No device was attached during this review. No gameplay, hotplug, or real-device performance pass is claimed.

## Before public release

1. Phone without a controller: touch pad appears; A/X push, B/Y, both sticks, Back and Start retain their mappings. Check all artwork at normal play size.
2. Hold a stick plus a face button, both triggers, and combined grab plus either trigger. Releasing one finger must not release another finger's input.
3. Pause/background/resume, hide/show, resize, and rotate while holding input. Nothing stays pressed.
4. RG406V or another built-in-controller handheld: clean default screen. Explicit ON shows touch; explicit OFF removes every touch element. Repeat after relaunch.
5. Phone with USB/Bluetooth controller: connect and disconnect in automatic mode. Verify SDL events are not swallowed. Verify explicit OFF stays OFF and both input methods work when explicitly ON.
6. Recheck English/Portuguese launcher labels and artist credit, Seiyu selection and normal skater, stable/QA isolation, and the absence of a review auto-update.
7. Compare frame pacing and touch responsiveness against v2.1 on both device classes. Run repeated launches and a sustained play session before selecting a public version number.
