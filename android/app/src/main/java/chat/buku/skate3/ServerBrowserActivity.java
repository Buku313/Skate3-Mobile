package chat.buku.skate3;

import android.app.Activity;
import android.app.AlertDialog;
import android.graphics.Color;
import android.os.Bundle;
import android.os.SystemClock;
import android.view.Gravity;
import android.widget.*;
import org.json.JSONArray;
import org.json.JSONObject;
import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URI;
import java.nio.charset.StandardCharsets;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** Dedicated game servers. Discovery never signs a player into a game session. */
public final class ServerBrowserActivity extends Activity {
    private final ExecutorService network = Executors.newFixedThreadPool(2);
    private LinearLayout rows;
    private int generation;
    private static final int MAX_RESPONSE_BYTES = 64 * 1024;

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setPadding(dp(24), dp(20), dp(24), dp(20));
        page.setBackgroundColor(Color.rgb(10, 10, 12));
        TextView title = label("MULTIPLAYER SERVERS", 25);
        page.addView(title);
        page.addView(label("Choose a world and skate together.", 16));
        LinearLayout actions = new LinearLayout(this);
        actions.addView(button("QUICK JOIN", () -> FullMapLaunch.quickPlay(this)));
        actions.addView(button("NICKNAME", this::editNickname));
        actions.addView(button("REFRESH", this::refresh));
        actions.addView(button("ADD", this::addServer));
        actions.addView(button("BACK", this::finish));
        page.addView(actions);
        ScrollView scroll = new ScrollView(this);
        rows = new LinearLayout(this);
        rows.setOrientation(LinearLayout.VERTICAL);
        scroll.addView(rows);
        page.addView(scroll, new LinearLayout.LayoutParams(-1, 0, 1));
        setContentView(page);
        refresh();
    }

    private void refresh() {
        int requestGeneration = ++generation;
        rows.removeAllViews();
        JSONArray favorites;
        try {
            favorites = new JSONArray(getPreferences(MODE_PRIVATE).getString("servers", "[\"http://178.156.220.61:27280\"]"));
        } catch (Exception invalid) { favorites = new JSONArray(); }
        if (favorites.length() == 0) {
            rows.addView(label("No saved servers. Add a server address to get started.", 17));
        }
        for (int i = 0; i < favorites.length(); ++i) {
            String address = favorites.optString(i);
            LinearLayout card = new LinearLayout(this);
            card.setOrientation(LinearLayout.VERTICAL);
            card.setPadding(dp(16), dp(12), dp(16), dp(12));
            card.setBackgroundColor(Color.rgb(35, 35, 40));
            TextView status = label(address + "\nChecking server…", 18);
            card.addView(status);
            Button join = button("JOIN", () -> joinServer(address));
            join.setEnabled(false);
            card.addView(join);
            Button remove = button("REMOVE", () -> removeServer(address));
            card.addView(remove);
            LinearLayout.LayoutParams spacing = new LinearLayout.LayoutParams(-1, -2);
            spacing.topMargin = dp(12);
            rows.addView(card, spacing);
            network.execute(() -> {
                try {
                    long start = SystemClock.elapsedRealtime();
                    JSONObject server = new JSONObject(read(address + "/api/server-info"));
                    long ping = SystemClock.elapsedRealtime() - start;
                    if (!"skate3-fullmap".equals(server.getString("game"))) {
                        throw new IllegalArgumentException("This is not a Skate 3 multiplayer server.");
                    }
                    String name = server.getString("name");
                    String map = server.getString("map_name");
                    int players = server.getInt("players");
                    int capacity = server.getInt("capacity");
                    boolean compatible = server.getInt("protocol") == 12 && server.optInt("frame_schema", 0) == 1;
                    boolean ready = server.optBoolean("ready", false);
                    runOnUiThread(() -> {
                        if (isFinishing() || requestGeneration != generation) return;
                        status.setText(name + "\n" + map + "  ·  " + players + "/" + capacity
                            + " skaters  ·  " + ping + " ms"
                            + (!compatible ? "\nDifferent game version" : !ready ? "\nServer is preparing" : ""));
                        // Never offer admission to a full, incompatible, or unavailable server.
                        join.setEnabled(compatible && ready && players < capacity && FullMapLaunch.isAvailable());
                        if (compatible && ready && !FullMapLaunch.isAvailable())
                            join.setText("CLIENT UPDATE REQUIRED");
                    });
                } catch (Exception error) {
                    runOnUiThread(() -> {
                        if (isFinishing() || requestGeneration != generation) return;
                        status.setText(address + "\nUnavailable — " + readable(error));
                    });
                }
            });
        }
    }

    private void joinServer(String address) {
        FullMapLaunch.join(this, address);
    }
    private void editNickname() {
        String current = getSharedPreferences("online_profile", MODE_PRIVATE)
            .getString("nickname", android.os.Build.MODEL);
        EditText entry = new EditText(this);
        entry.setSingleLine(true);
        entry.setText(current);
        entry.setFilters(new android.text.InputFilter[]{new android.text.InputFilter.LengthFilter(24)});
        new AlertDialog.Builder(this).setTitle("Your skater nickname").setView(entry)
            .setNegativeButton("Cancel", null)
            .setPositiveButton("Save", (d, w) -> {
                String name = entry.getText().toString().trim();
                if (name.isEmpty() || name.getBytes(StandardCharsets.UTF_8).length > 32) {
                    Toast.makeText(this, "Choose a shorter nickname.", Toast.LENGTH_SHORT).show();
                    return;
                }
                getSharedPreferences("online_profile", MODE_PRIVATE).edit().putString("nickname", name).apply();
                Toast.makeText(this, "Nickname saved: " + name, Toast.LENGTH_SHORT).show();
            }).show();
    }
    private void addServer() {
        EditText input = new EditText(this);
        input.setSingleLine(true);
        input.setHint("server-ip or https://server.example:27280");
        new AlertDialog.Builder(this).setTitle("Add server").setView(input)
            .setNegativeButton("Cancel", null).setPositiveButton("Add", (dialog, which) -> {
                try {
                    String address = normalizeAddress(input.getText().toString());
                    JSONArray saved = new JSONArray(getPreferences(MODE_PRIVATE).getString("servers", "[\"" + FullMapLaunch.DEFAULT_SERVER + "\"]"));
                    for (int i = 0; i < saved.length(); ++i) if (address.equals(saved.getString(i))) return;
                    if (saved.length() >= 32) throw new IllegalArgumentException("Remove a server before adding another.");
                    saved.put(address);
                    getPreferences(MODE_PRIVATE).edit().putString("servers", saved.toString()).apply();
                    refresh();
                } catch (Exception error) { Toast.makeText(this, readable(error), Toast.LENGTH_LONG).show(); }
            }).show();
    }
    private void removeServer(String address) {
        try {
            JSONArray saved = new JSONArray(getPreferences(MODE_PRIVATE).getString("servers", "[\"" + FullMapLaunch.DEFAULT_SERVER + "\"]"));
            JSONArray next = new JSONArray();
            for (int i = 0; i < saved.length(); ++i) if (!address.equals(saved.getString(i))) next.put(saved.getString(i));
            getPreferences(MODE_PRIVATE).edit().putString("servers", next.toString()).apply();
            refresh();
        } catch (Exception ignored) { }
    }
    static String normalizeAddress(String value) throws Exception {
        String trimmed = value == null ? "" : value.trim();
        if (trimmed.isEmpty()) throw new IllegalArgumentException("Enter a server IP or URL.");
        if (!trimmed.contains("://")) trimmed = "http://" + trimmed;
        URI uri = new URI(trimmed);
        int port = uri.getPort() == -1 ? 27280 : uri.getPort();
        if (!("https".equals(uri.getScheme()) || "http".equals(uri.getScheme()))
            || uri.getHost() == null || uri.getUserInfo() != null || uri.getQuery() != null
            || uri.getFragment() != null || port > 65535 || port <= 0
            || !(uri.getPath().isEmpty() || uri.getPath().equals("/")))
            throw new IllegalArgumentException("Enter a valid server IP or URL (e.g. 1.2.3.4:27280).");
        return new URI(uri.getScheme(), null, uri.getHost(), port, null, null, null).toASCIIString();
    }
    static String read(String address) throws Exception {
        HttpURLConnection connection = (HttpURLConnection)new URI(address).toURL().openConnection();
        connection.setConnectTimeout(4000);
        connection.setReadTimeout(4000);
        connection.setInstanceFollowRedirects(false);
        try {
            if (connection.getResponseCode() != 200) throw new IllegalArgumentException("Server did not answer the browser request.");
            try (InputStream input = connection.getInputStream(); ByteArrayOutputStream body = new ByteArrayOutputStream()) {
                byte[] buffer = new byte[4096];
                int count;
                while ((count = input.read(buffer)) != -1) {
                    if (body.size() + count > MAX_RESPONSE_BYTES) throw new IllegalArgumentException("Server response is too large.");
                    body.write(buffer, 0, count);
                }
                return body.toString(StandardCharsets.UTF_8.name());
            }
        } finally { connection.disconnect(); }
    }
    private static String readable(Exception error) { return error.getMessage() == null ? "Connection failed" : error.getMessage(); }
    private int dp(int value) { return Math.round(value * getResources().getDisplayMetrics().density); }
    private TextView label(String text, int size) {
        TextView view = new TextView(this); view.setText(text); view.setTextSize(size); view.setTextColor(Color.WHITE);
        view.setPadding(0, dp(6), 0, dp(6)); return view;
    }
    private Button button(String text, Runnable action) {
        Button view = new Button(this); view.setText(text); view.setMinHeight(dp(48));
        view.setOnClickListener(v -> action.run()); return view;
    }
    @Override protected void onDestroy() { ++generation; network.shutdownNow(); super.onDestroy(); }
}
