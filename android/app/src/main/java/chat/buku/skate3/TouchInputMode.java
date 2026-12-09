package chat.buku.skate3;

/** Session-only input choice; explicit Off always takes precedence. */
final class TouchInputMode {
    private boolean controllerPresent;
    private boolean touchActive;

    TouchInputMode(boolean controllerPresent) {
        this.controllerPresent = controllerPresent;
        touchActive = !controllerPresent;
    }

    void devicesChanged(boolean present) {
        if (present != controllerPresent) touchActive = !present;
        controllerPresent = present;
    }

    void touched() { touchActive = true; }
    void controllerUsed() { touchActive = false; }
    boolean show(boolean automatic) { return automatic && touchActive; }
}
