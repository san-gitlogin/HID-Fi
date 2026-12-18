package in.hidfi.pocket;

import android.content.Context;
import android.content.SharedPreferences;
import android.net.Uri;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/** The boards this phone knows, as a computer's HID-Fi Companion handed them over (hidfi://add?...), and their state. */
public final class Boards {
    private Boards() {}

    /** A check gives up after this: a board that does not answer must never hold the others (measured on iOS: 40-75 s). */
    public static final int TIMEOUT_MS = 3000;
    static final int MAX_BOARDS = 16;

    public static final class Board {
        public final String mac, label, host, computer, ai;
        /** Last check: null = not checked yet. */
        public String state;
        public boolean online;
        public long checkedAt;

        Board(String mac, String label, String host, String computer, String ai) {
            this.mac = mac; this.label = label; this.host = host; this.computer = computer; this.ai = ai;
        }

        public String url() { return "http://" + host + "/"; }
    }

    /** What a hidfi://add link hands over, checked strictly: anything odd is dropped, never guessed. */
    public static List<Board> parse(Uri u) {
        List<Board> out = new ArrayList<>();
        if (u == null || !"hidfi".equals(u.getScheme()) || !"add".equals(u.getHost())) return out;
        if (!"1".equals(u.getQueryParameter("v"))) return out;
        String computer = clean(u.getQueryParameter("c"), 64);
        String ai = clean(u.getQueryParameter("ai"), 32);
        for (String b : u.getQueryParameters("b")) {
            String[] p = b.split("\\|", -1);
            if (p.length != 3) continue;
            String mac = p[0].toUpperCase(Locale.ROOT), label = clean(p[1], 64), host = p[2].toLowerCase(Locale.ROOT);
            if (!mac.matches("[0-9A-F]{12}")) continue;
            // Only a board's own name on the home network: esp-hid-xxxxxx.local, its last 6 digits.
            if (!host.equals("esp-hid-" + mac.substring(6).toLowerCase(Locale.ROOT) + ".local")) continue;
            if (label.isEmpty()) label = "HID-Fi " + mac.substring(6);
            out.add(new Board(mac, label, host, computer, ai));
            if (out.size() >= MAX_BOARDS) break;
        }
        return out;
    }

    /** One line of text people can read: no control characters, at most `max` characters. */
    static String clean(String s, int max) {
        if (s == null) return "";
        StringBuilder b = new StringBuilder();
        for (int i = 0; i < s.length() && b.length() < max; i++) {
            char c = s.charAt(i);
            if (c >= 0x20 && c != 0x7f) b.append(c);
        }
        return b.toString().trim();
    }

    private static SharedPreferences prefs(Context c) {
        return c.getSharedPreferences("boards", Context.MODE_PRIVATE);
    }

    public static List<Board> load(Context c) {
        List<Board> out = new ArrayList<>();
        try {
            JSONArray a = new JSONArray(prefs(c).getString("list", "[]"));
            for (int i = 0; i < a.length(); i++) {
                JSONObject o = a.getJSONObject(i);
                Board b = new Board(o.getString("mac"), o.getString("label"), o.getString("host"),
                        o.optString("computer"), o.optString("ai"));
                b.state = o.has("state") ? o.getString("state") : null;
                b.online = o.optBoolean("online");
                b.checkedAt = o.optLong("at");
                out.add(b);
            }
        } catch (Exception e) {
            // A store that cannot be read is started again rather than half-used.
        }
        return out;
    }

    public static void save(Context c, List<Board> list) {
        JSONArray a = new JSONArray();
        try {
            for (Board b : list) {
                JSONObject o = new JSONObject().put("mac", b.mac).put("label", b.label).put("host", b.host)
                        .put("computer", b.computer).put("ai", b.ai).put("online", b.online).put("at", b.checkedAt);
                if (b.state != null) o.put("state", b.state);
                a.put(o);
            }
        } catch (Exception e) {
            return;
        }
        prefs(c).edit().putString("list", a.toString()).apply();
    }

    /** Adds or updates (by MAC): a board handed over again keeps its place and takes the new name. Returns how many were new. */
    public static int merge(List<Board> have, List<Board> got) {
        int added = 0;
        for (Board g : got) {
            int at = -1;
            for (int i = 0; i < have.size(); i++) if (have.get(i).mac.equals(g.mac)) at = i;
            if (at >= 0) have.set(at, g);
            else if (have.size() < MAX_BOARDS) { have.add(g); added++; }
        }
        return added;
    }

    /** Asks one board how it is (its public status, as anyone on its network can). Fills state/online; never throws. */
    public static void check(Board b) {
        HttpURLConnection h = null;
        try {
            h = (HttpURLConnection) new URL("http://" + b.host + "/api/status").openConnection();
            h.setConnectTimeout(TIMEOUT_MS);
            h.setReadTimeout(TIMEOUT_MS);
            h.setUseCaches(false);
            if (h.getResponseCode() != 200) throw new Exception("HTTP " + h.getResponseCode());
            JSONObject s = new JSONObject(read(h.getInputStream(), 64 * 1024));
            String mac = s.optString("mac").replace(":", "").toUpperCase(Locale.ROOT);
            if (!mac.equals(b.mac)) {
                // Another board at this name: never shown as this one.
                b.online = false;
                b.state = "Another board answers at this address";
            } else {
                b.online = true;
                String fw = s.optString("firmware").replace("hid_fi_", "");
                String net = s.optBoolean("wifi_connected") ? clean(s.optString("wifi_ssid"), 40) : "";
                b.state = "Online" + (fw.isEmpty() ? "" : " · " + fw) + (net.isEmpty() ? "" : " · WiFi " + net);
            }
        } catch (Exception e) {
            b.online = false;
            b.state = "Not reachable - is this phone on the board's WiFi?";
        } finally {
            if (h != null) h.disconnect();
            b.checkedAt = System.currentTimeMillis();
        }
    }

    static String read(InputStream in, int max) throws Exception {
        ByteArrayOutputStream o = new ByteArrayOutputStream();
        byte[] buf = new byte[4096];
        int n;
        while ((n = in.read(buf)) > 0) {
            o.write(buf, 0, n);
            if (o.size() > max) throw new Exception("too long");
        }
        return o.toString("UTF-8");
    }

    /** The dashboard with words for its AI tab (D-36's #voice=): nothing runs until the person taps Run there. */
    public static String askUrl(Board b, String words) {
        return b.url() + "#voice=" + Uri.encode(clean(words, 300));
    }
}
