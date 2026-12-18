package in.hidfi.pocket;

import android.app.PendingIntent;
import android.appwidget.AppWidgetManager;
import android.appwidget.AppWidgetProvider;
import android.content.BroadcastReceiver;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.net.Uri;
import android.view.View;
import android.widget.RemoteViews;

import java.util.List;

/** Home Screen widget: each board (up to 4), online or not, one tap to its dashboard; Refresh checks them now. */
public class BoardWidget extends AppWidgetProvider {
    static final int[] ROWS = {R.id.r0, R.id.r1, R.id.r2, R.id.r3}, DOTS = {R.id.d0, R.id.d1, R.id.d2, R.id.d3},
            NAMES = {R.id.n0, R.id.n1, R.id.n2, R.id.n3}, STATES = {R.id.s0, R.id.s1, R.id.s2, R.id.s3};
    static final int FLAGS = PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE;

    @Override public void onUpdate(Context c, AppWidgetManager m, int[] ids) {
        render(c, m, ids);
        Refresh.start(c);     // Android's own refresh (at most every 30 min): check, then draw again
    }

    static void updateAll(Context c) {
        AppWidgetManager m = AppWidgetManager.getInstance(c);
        int[] ids = m.getAppWidgetIds(new ComponentName(c, BoardWidget.class));
        if (ids.length > 0) render(c, m, ids);
    }

    static void render(Context c, AppWidgetManager m, int[] ids) {
        List<Boards.Board> boards = Boards.load(c);
        RemoteViews v = new RemoteViews(c.getPackageName(), R.layout.widget);
        v.setViewVisibility(R.id.empty, boards.isEmpty() ? View.VISIBLE : View.GONE);
        for (int i = 0; i < ROWS.length; i++) {
            if (i >= boards.size()) { v.setViewVisibility(ROWS[i], View.GONE); continue; }
            Boards.Board b = boards.get(i);
            int col = b.state == null ? Ui.FG3 : b.online ? Ui.OK : Ui.WARN;
            String state = b.state == null ? "Checking\u2026" : b.online ? "Online" : "Not reachable";
            v.setViewVisibility(ROWS[i], View.VISIBLE);
            v.setInt(DOTS[i], "setColorFilter", col);
            v.setTextViewText(NAMES[i], b.label);
            v.setTextViewText(STATES[i], state);
            v.setTextColor(STATES[i], col);
            v.setContentDescription(ROWS[i], b.label + ", " + state + ". Opens its dashboard.");
            v.setOnClickPendingIntent(ROWS[i], PendingIntent.getActivity(c, i,
                    new Intent(Intent.ACTION_VIEW, Uri.parse(b.url())), FLAGS));
        }
        v.setOnClickPendingIntent(R.id.head, PendingIntent.getActivity(c, 100, new Intent(c, MainActivity.class), FLAGS));
        v.setOnClickPendingIntent(R.id.refresh, PendingIntent.getBroadcast(c, 101, new Intent(c, Refresh.class), FLAGS));
        m.updateAppWidget(ids, v);
    }

    /** Refresh: every board checked at once with its own time limit, then the widget drawn again. */
    public static class Refresh extends BroadcastReceiver {
        @Override public void onReceive(Context c, Intent i) {
            final PendingResult r = goAsync();
            start(c, r);
        }

        static void start(Context c) { start(c, null); }

        static void start(final Context c, final PendingResult r) {
            final Context app = c.getApplicationContext();
            new Thread(() -> {
                List<Boards.Board> boards = Boards.load(app);
                Thread[] t = new Thread[boards.size()];
                for (int k = 0; k < t.length; k++) {
                    final Boards.Board b = boards.get(k);
                    t[k] = new Thread(() -> Boards.check(b));
                    t[k].start();
                }
                for (Thread x : t) {
                    try { x.join(Boards.TIMEOUT_MS * 3L); } catch (InterruptedException e) { break; }
                }
                Boards.save(app, boards);
                updateAll(app);
                if (r != null) r.finish();
            }, "widget-refresh").start();
        }
    }
}
