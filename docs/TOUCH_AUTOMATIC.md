# Automatic touch controls and size

Implemented in private Android review `2.1.0-review-touch-auto1` (2026-11-17).
Open the launcher's **Touch Controls** button to choose **Automatic** or **Off**,
and set **Control size** from 70% to 130%. Save applies the choices; Cancel
leaves them unchanged. Existing explicit Off settings are retained. Previous On
and unset settings use Automatic.

Automatic starts hidden when a physical controller is detected and visible on
a phone without one. Connecting or using a controller hides and disconnects
the virtual pad, releasing held buttons/sticks. Touching the screen reveals it;
the revealing gesture is consumed so an invisible button is not pressed. The
next touch operates the controls. Minor stick drift and unrelated device-change
notifications preserve the player's touch choice. Disconnecting the physical
controller restores touch controls. Off disables both the controls and floating
Touch pill, even when the screen is touched.

The size setting scales control artwork, hit areas, sticks and D-pad together.
It persists across restarts and applies when returning from the launcher.

Validation: production touch classes and session policy pass regression checks
for controller/touch transitions, persistent Off, multitouch release and all 48
size/density/screen combinations. Android assemble and lint pass. Device testing
of this update is pending: Honor disconnected before installation and RG is
unavailable. These host checks do not establish Android dispatch or physical
controller behavior on hardware. The native Rayman libraries are unchanged from
the prior device review.

Save transfer is separate future work: see [plan](SAVE_TRANSFER_PLAN.md).
