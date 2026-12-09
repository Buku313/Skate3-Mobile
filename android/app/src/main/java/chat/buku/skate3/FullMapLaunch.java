package chat.buku.skate3;

import android.app.Activity;
import android.content.Intent;
import android.content.SharedPreferences;
import android.widget.Toast;
import org.json.JSONObject;
import java.net.URI;
import java.net.Inet4Address;
import java.net.InetAddress;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

final class FullMapLaunch {
    static final String DEFAULT_SERVER = "http://178.156.220.61:27280";
    private static final String PREFS = "multiplayer_prefs";
    private static final String KEY_LAST_SERVER = "last_server";
    private static final ExecutorService network = Executors.newSingleThreadExecutor();
    private static volatile boolean joining;

    static boolean isAvailable() { return true; }

    static String preferredServer(Activity activity) {
        SharedPreferences prefs = activity.getSharedPreferences(PREFS, Activity.MODE_PRIVATE);
        String saved = prefs.getString(KEY_LAST_SERVER, DEFAULT_SERVER);
        return (saved == null || saved.trim().isEmpty()) ? DEFAULT_SERVER : saved;
    }

    static void rememberServer(Activity activity, String normalizedAddress) {
        activity.getSharedPreferences(PREFS, Activity.MODE_PRIVATE)
            .edit().putString(KEY_LAST_SERVER, normalizedAddress).apply();
    }

    /** One-tap multiplayer entry: joins the last used (or default) server, falling back to the browser on error. */
    static void quickPlay(Activity activity) {
        String target = preferredServer(activity);
        joinInternal(activity, target, true);
    }

    static void join(Activity activity, String address) {
        joinInternal(activity, address, false);
    }

    private static JSONObject probeServer(String normalized) throws Exception {
        JSONObject server = new JSONObject(ServerBrowserActivity.read(normalized + "/api/server-info"));
        if (!"skate3-fullmap".equals(server.getString("game")) || server.getInt("protocol") != 12
            || server.optInt("frame_schema", 0) != 1 || !server.optBoolean("ready"))
            throw new IllegalArgumentException("This server needs a different game build.");
        if (server.getInt("players") >= server.getInt("capacity"))
            throw new IllegalArgumentException("This server is full.");
        int port = server.getInt("game_port");
        if (port < 1 || port > 65535) throw new IllegalArgumentException("Invalid game port.");
        return server;
    }

    private static void joinInternal(Activity activity, String address, boolean fallbackToBrowser) {
        if (joining) return;
        joining = true;
        Toast.makeText(activity, "Connecting to multiplayer…", Toast.LENGTH_SHORT).show();
        network.execute(() -> {
            try {
                String normalized = ServerBrowserActivity.normalizeAddress(address);
                JSONObject server;
                try {
                    server = probeServer(normalized);
                } catch (Exception firstError) {
                    if (fallbackToBrowser && !DEFAULT_SERVER.equals(normalized)) {
                        normalized = ServerBrowserActivity.normalizeAddress(DEFAULT_SERVER);
                        server = probeServer(normalized);
                    } else {
                        throw firstError;
                    }
                }
                int port = server.getInt("game_port");
                String ipv4 = null;
                for (InetAddress candidate : InetAddress.getAllByName(new URI(normalized).getHost())) {
                    if (candidate instanceof Inet4Address) { ipv4 = candidate.getHostAddress(); break; }
                }
                if (ipv4 == null) throw new IllegalArgumentException("This server has no IPv4 address.");
                String host = ipv4;
                String finalNormalized = normalized;
                rememberServer(activity, finalNormalized);
                activity.runOnUiThread(() -> {
                    joining = false;
                    if (activity.isFinishing() || activity.isDestroyed()) return;
                    Intent game = new Intent(activity, Skate3Activity.class);
                    game.putExtra("fullmap_host", host);
                    game.putExtra("fullmap_port", port);
                    activity.startActivity(game);
                    if (activity instanceof ServerBrowserActivity) {
                        activity.finish();
                    }
                });
            } catch (Exception error) {
                activity.runOnUiThread(() -> {
                    joining = false;
                    if (activity.isFinishing() || activity.isDestroyed()) return;
                    String msg = error.getMessage() == null ? "Could not reach server." : error.getMessage();
                    Toast.makeText(activity, msg, Toast.LENGTH_LONG).show();
                    if (fallbackToBrowser && !(activity instanceof ServerBrowserActivity)) {
                        activity.startActivity(new Intent(activity, ServerBrowserActivity.class));
                    }
                });
            }
        });
    }
}
