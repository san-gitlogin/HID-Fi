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
        /** Its home-network address when the Companion knew it ("" if not), and the address that answered last. */
        public String ip = "", via = "";
        /** Last check: null = not checked yet. */
        public String state;
        public boolean online;
        public long checkedAt;

        Board(String mac, String label, String host, String computer, String ai) {
            this.mac = mac; this.label = label; this.host = host; this.computer = computer; this.ai = ai;
        }

        /** The dashboard where the board last answered: its name, else its address (Android before 12 has no .local). */
        public String url() { return "http://" + (via.isEmpty() ? host : via) + "/"; }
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
            if (p.length != 3 && p.length != 4) continue;
            String mac = p[0].toUpperCase(Locale.ROOT), label = clean(p[1], 64), host = p[2].toLowerCase(Locale.ROOT);
            if (!mac.matches("[0-9A-F]{12}")) continue;
            // Only a board's own name on the home network: esp-hid-xxxxxx.local, its last 6 digits.
            if (!host.equals("esp-hid-" + mac.substring(6).toLowerCase(Locale.ROOT) + ".local")) continue;
            if (label.isEmpty()) label = "HID-Fi " + mac.substring(6);
            Board nb = new Board(mac, label, host, computer, ai);
            if (p.length == 4 && privateIp(p[3])) nb.ip = p[3];
            out.add(nb);
            if (out.size() >= MAX_BOARDS) break;
        }
        return out;
    }

    /** A home-network IPv4 address (10/8, 172.16/12, 192.168/16), with a port at most: never a public host. */
    static boolean privateIp(String s) {
        if (s == null || !s.matches("\\d{1,3}(\\.\\d{1,3}){3}(:\\d{1,5})?")) return false;
        String[] hp = s.split(":");
        String[] o = hp[0].split("\\.");
        for (String x : o) if (Integer.parseInt(x) > 255) return false;
        if (hp.length == 2) { int port = Integer.parseInt(hp[1]); if (port < 1 || port > 65535) return false; }
        int a = Integer.parseInt(o[0]), b = Integer.parseInt(o[1]);
        return a == 10 || (a == 172 && b >= 16 && b <= 31) || (a == 192 && b == 168);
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
                b.ip = o.optString("ip");
                b.via = o.optString("via");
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
                        .put("computer", b.computer).put("ai", b.ai).put("online", b.online).put("at", b.checkedAt)
                        .put("ip", b.ip).put("via", b.via);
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
        // By its name, then by its address: Android before 12 cannot resolve a .local name.
        if (ask(b, b.host)) return;
        if (!b.ip.isEmpty()) ask(b, b.ip);
    }

    private static boolean ask(Board b, String where) {
        HttpURLConnection h = null;
        try {
            h = (HttpURLConnection) new URL("http://" + where + "/api/status").openConnection();
            h.setConnectTimeout(TIMEOUT_MS);
            h.setReadTimeout(TIMEOUT_MS);
            h.setUseCaches(false);
            if (h.getResponseCode() != 200) throw new Exception("HTTP " + h.getResponseCode());
            JSONObject s = new JSONObject(read(h.getInputStream(), 64 * 1024));
            String mac = s.optString("mac").replace(":", "").toUpperCase(Locale.ROOT);
            if (!mac.equals(b.mac)) {
                // Another device at this name or address: never shown as this board.
                b.online = false;
                b.state = "Another device answers at its address - it may have moved";
                return false;
            } else {
                b.online = true;
                b.via = where;
                String fw = s.optString("firmware").replace("hid_fi_", "");
                String net = s.optBoolean("wifi_connected") ? clean(s.optString("wifi_ssid"), 40) : "";
                b.state = "Online" + (fw.isEmpty() ? "" : " · " + fw) + (net.isEmpty() ? "" : " · WiFi " + net);
                return true;
            }
        } catch (Exception e) {
            b.online = false;
            b.state = "Not reachable - is this phone on the board's WiFi?";
            return false;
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
