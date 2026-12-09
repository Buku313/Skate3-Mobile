package chat.buku.skate3;

import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.hardware.input.InputManager;
import android.util.Log;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.ViewGroup;
import org.libsdl.app.SDLActivity;
import org.libsdl.app.SDLControllerManager;

import java.io.File;

public class Skate3Activity extends SDLActivity {
    private static final String INPUT_TAG = "Skate3Input";
    private static volatile boolean sessionActive;
    private TouchControllerView touchController;
    private InputManager inputManager;
    private TouchInputMode touchMode;
    private boolean revealingTouch;
    private int touchSizePercent = -1;
    private android.widget.TextView onlineStatus;
    private OnlineSessionPanel onlinePanel;
    private final Handler onlineHandler = new Handler(Looper.getMainLooper());
    private static native String nativeOnlineStatus();
    static native boolean nativeOnlineSend(String event, String arguments);
    static native String[] nativeOnlinePoll();
    private final Runnable refreshOnline = new Runnable() {
        @Override public void run() {
            if (onlineStatus == null) return;
            onlineStatus.setText(nativeOnlineStatus());
            if (onlinePanel != null) onlinePanel.poll();
            onlineStatus.bringToFront();
            onlineHandler.postDelayed(this, 1000);
        }
    };
    private final InputManager.InputDeviceListener inputListener = new InputManager.InputDeviceListener() {
        @Override public void onInputDeviceAdded(int id) { refreshAutomaticTouchControls(); }
        @Override public void onInputDeviceRemoved(int id) { refreshAutomaticTouchControls(); }
        @Override public void onInputDeviceChanged(int id) { refreshAutomaticTouchControls(); }
    };

    static boolean isSessionActive() {
        return sessionActive;
    }

    @Override
    protected String[] getLibraries() {
        return new String[] { "c++_shared", "rexruntime", "skate3" };
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        sessionActive = true;
        String files = getFilesDir().getAbsolutePath();
        nativeSetenv("XDG_DATA_HOME", files);
        nativeSetenv("HOME", files);
        nativeSetenv("SKATE3_INTERNAL_FILES_DIR", files);
        String fullmapHost = getIntent().getStringExtra("fullmap_host");
        nativeSetenv("SKATE3_FULLMAP_HOST", fullmapHost == null ? "" : fullmapHost);
        nativeSetenv("SKATE3_FULLMAP_PORT", Integer.toString(getIntent().getIntExtra("fullmap_port", 0)));
        nativeSetenv("SKATE3_NATIVE_LIBRARY_DIR", getApplicationInfo().nativeLibraryDir);
        CustomGpuDriver.Driver driver = CustomGpuDriver.installed(this);
        if (driver != null && driver.enabled) {
            nativeSetenv("SKATE3_VULKAN_DRIVER_DIR",
                         driver.directory.toAbsolutePath().toString() + File.separator);
            nativeSetenv("SKATE3_VULKAN_DRIVER_NAME", driver.libraryName);
            Log.i("Skate3GpuDriver", "Selected custom driver: " + driver.label());
        } else {
            nativeSetenv("SKATE3_VULKAN_DRIVER_DIR", "");
            nativeSetenv("SKATE3_VULKAN_DRIVER_NAME", "");
            Log.i("Skate3GpuDriver", "Selected system driver");
        }
        touchMode = new TouchInputMode(TouchControllerView.hasPhysicalController());
        updateTouchController();
        if (fullmapHost != null && !fullmapHost.isEmpty() && mLayout != null) {
            onlineStatus = new android.widget.TextView(this);
            onlineStatus.setTextColor(android.graphics.Color.WHITE);
            onlineStatus.setBackgroundColor(0xB0000000);
            onlineStatus.setTextSize(12);
            onlineStatus.setPadding(12, 6, 12, 6);
            onlineStatus.setMinHeight((int)(48 * getResources().getDisplayMetrics().density));
            onlineStatus.setGravity(android.view.Gravity.CENTER);
            onlinePanel = new OnlineSessionPanel(this);
            onlineStatus.setOnClickListener(v -> {
                if (touchController != null) touchController.clearInput();
                onlinePanel.show();
            });
            android.widget.RelativeLayout.LayoutParams params = new android.widget.RelativeLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            params.addRule(android.widget.RelativeLayout.ALIGN_PARENT_BOTTOM);
            params.addRule(android.widget.RelativeLayout.CENTER_HORIZONTAL);
            mLayout.addView(onlineStatus, params);
        }
        inputManager = getSystemService(InputManager.class);
        if (inputManager != null) inputManager.registerInputDeviceListener(inputListener,
            new Handler(Looper.getMainLooper()));
    }

    private void refreshAutomaticTouchControls() {
        if (touchMode == null) return;
        touchMode.devicesChanged(TouchControllerView.hasPhysicalController());
        updateTouchController();
    }

    private void updateTouchController() {
        if (mLayout == null) return; // SDL may have stopped early after a native-library error.
        boolean enabled = touchMode != null && touchMode.show(TouchControllerView.isEnabled(this));
        int sizePercent = TouchControllerView.sizePercent(this);
        if (touchController != null && touchSizePercent != sizePercent) {
            touchController.disconnect();
            mLayout.removeView(touchController);
            touchController = null;
        }
        touchSizePercent = sizePercent;
        if (enabled && touchController == null) {
            touchController = new TouchControllerView(this);
            mLayout.addView(touchController, new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        } else if (!enabled && touchController != null) {
            touchController.disconnect();
            mLayout.removeView(touchController);
            touchController = null;
        }
    }

    @Override
    protected void onResume() {
        super.onResume();
        refreshAutomaticTouchControls();
        onlineHandler.removeCallbacks(refreshOnline);
        onlineHandler.post(refreshOnline);
    }

    private void controllerUsed() {
        if (touchMode == null) return;
        touchMode.controllerUsed();
        updateTouchController(); // Disconnect also releases held virtual buttons.
    }

    @Override
    public boolean dispatchTouchEvent(MotionEvent event) {
        if ((event.getSource() & InputDevice.SOURCE_TOUCHSCREEN) == InputDevice.SOURCE_TOUCHSCREEN
                && event.getActionMasked() == MotionEvent.ACTION_DOWN
                && touchMode != null && TouchControllerView.isEnabled(this)) {
            revealingTouch = touchController == null || !touchController.areControlsVisible();
            touchMode.touched();
            updateTouchController();
            if (revealingTouch && touchController != null) touchController.reveal();
        }
        // The first gesture reveals the pad without accidentally pressing an
        // invisible button or passing an unmatched UP into the game surface.
        if (revealingTouch) {
            if (event.getActionMasked() == MotionEvent.ACTION_UP
                    || event.getActionMasked() == MotionEvent.ACTION_CANCEL) revealingTouch = false;
            return true;
        }
        return super.dispatchTouchEvent(event);
    }

    @Override
    protected void onPause() {
        onlineHandler.removeCallbacks(refreshOnline);
        revealingTouch = false;
        if (touchController != null) touchController.clearInput();
        super.onPause();
    }

    @Override
    protected void onDestroy() {
        onlineHandler.removeCallbacks(refreshOnline);
        onlineStatus = null;
        if (onlinePanel != null) onlinePanel.close();
        sessionActive = false;
        if (inputManager != null) inputManager.unregisterInputDeviceListener(inputListener);
        if (touchController != null) touchController.disconnect();
        super.onDestroy();
    }

    private static int getAllSources(int deviceId, int eventSource) {
        InputDevice device = InputDevice.getDevice(deviceId);
        return device == null ? eventSource : eventSource | device.getSources();
    }

    private static boolean isControllerEvent(int deviceId, int eventSource) {
        int sources = getAllSources(deviceId, eventSource);
        return (sources & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
            || (sources & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK
            || (sources & InputDevice.SOURCE_DPAD) == InputDevice.SOURCE_DPAD;
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        if (onlinePanel != null && event.getKeyCode() == KeyEvent.KEYCODE_BUTTON_SELECT) {
            if (event.getAction() == KeyEvent.ACTION_DOWN && event.getRepeatCount() == 0) {
                if (touchController != null) touchController.clearInput();
                onlinePanel.show();
            }
            return true;
        }
        int deviceId = event.getDeviceId();
        if (isControllerEvent(deviceId, event.getSource())) {
            boolean handled = false;
            if (event.getAction() == KeyEvent.ACTION_DOWN) {
                controllerUsed();
                handled = SDLControllerManager.onNativePadDown(deviceId, event.getKeyCode());
            } else if (event.getAction() == KeyEvent.ACTION_UP) {
                handled = SDLControllerManager.onNativePadUp(deviceId, event.getKeyCode());
            }
            Log.i(INPUT_TAG, "key action=" + event.getAction() +
                    " code=" + event.getKeyCode() + " device=" + deviceId +
                    " eventSources=0x" + Integer.toHexString(event.getSource()) +
                    " allSources=0x" + Integer.toHexString(getAllSources(deviceId, event.getSource())) +
                    " handled=" + handled);
            if (handled) {
                return true;
            }
        }
        return super.dispatchKeyEvent(event);
    }

    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent event) {
        if (isControllerEvent(event.getDeviceId(), event.getSource())) {
            // Neutral stick reports and small drift must not hide a pad that
            // the player has just revealed by touching the screen.
            for (int axis : new int[] {MotionEvent.AXIS_X, MotionEvent.AXIS_Y,
                    MotionEvent.AXIS_HAT_X, MotionEvent.AXIS_HAT_Y}) {
                InputDevice device = event.getDevice();
                InputDevice.MotionRange range = device == null ? null : device.getMotionRange(axis);
                float deadzone = range == null ? .25f : Math.max(.25f, range.getFlat());
                if (Math.abs(event.getAxisValue(axis)) > deadzone) { controllerUsed(); break; }
            }
            if (SDLControllerManager.handleJoystickMotionEvent(event)) return true;
        }
        return super.dispatchGenericMotionEvent(event);
    }

}
