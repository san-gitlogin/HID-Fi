package in.hidfi.pocket;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.content.pm.ShortcutInfo;
import android.content.pm.ShortcutManager;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.Icon;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.speech.RecognizerIntent;
import android.text.InputType;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.util.ArrayList;
import java.util.List;

/** The boards, how each is, and one tap to its dashboard - the Companion's window, on a phone. */
public class MainActivity extends Activity {
    static final int BG = 0xFF07090F, CARD = 0xFF111722, FG = 0xFFEAF2F7, FG2 = 0xFFA9B6C3, ACC = 0xFF00D2FF,
            LINE = 0xFF223042, OK = 0xFF6EE7BD, BAD = 0xFFFF8A8A;
    static final int SPEAK = 7;

    private List<Boards.Board> boards = new ArrayList<>();
    private LinearLayout list;
    private EditText askField;
    /** What just happened, in the page itself: stays readable and is announced (a toast does neither reliably). */
    private TextView banner;
    private String bannerText;
    private boolean bannerBad;

    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        getWindow().setStatusBarColor(BG);
        getWindow().setNavigationBarColor(BG);
        boards = Boards.load(this);
        render();
        handle(getIntent());
    }

    @Override protected void onNewIntent(Intent i) {
        super.onNewIntent(i);
        setIntent(i);
        handle(i);
    }

    @Override protected void onResume() {
        super.onResume();
        checkAll();
    }

    /** A hidfi://add link from the Companion's setup page: say what it adds before adding it. */
    private void handle(Intent i) {
        if (i == null || !Intent.ACTION_VIEW.equals(i.getAction()) || i.getData() == null) return;
        Uri u = i.getData();
        setIntent(new Intent(this, MainActivity.class));   // handled once, not again on rotation
        final List<Boards.Board> got = Boards.parse(u);
        if (got.isEmpty()) {
            new AlertDialog.Builder(this).setTitle("Nothing to add")
                    .setMessage("This link has no board this app can use. On the computer, open HID-Fi Companion, tap "
                            + "“Add to your phone” and scan the new code.")
                    .setPositiveButton("OK", null).show();
            return;
        }
        StringBuilder names = new StringBuilder();
        for (Boards.Board g : got) names.append("\n• ").append(g.label);
        String from = got.get(0).computer.isEmpty() ? "" : " from " + got.get(0).computer;
        new AlertDialog.Builder(this).setTitle("Add " + got.size() + (got.size() == 1 ? " board" : " boards") + from + "?")
                .setMessage(names.toString().trim() + "\n\nNo PIN or password comes to this phone - each dashboard asks as usual.")
                .setPositiveButton("Add", (d, w) -> {
                    int n = Boards.merge(boards, got);
                    Boards.save(this, boards);
                    afterChange();
                    toast(n == got.size() ? "Added" : n == 0 ? "Updated - already here" : "Added " + n + ", updated the rest");
                    checkAll();
                })
                .setNegativeButton("Not now", null).show();
    }

    private void afterChange() {
        render();
        BoardWidget.updateAll(this);
        shortcuts();
    }

    private int dp(int v) {
        return (int) TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, v, getResources().getDisplayMetrics());
    }

    private TextView text(String s, int sp, int color, boolean bold) {
        TextView t = new TextView(this);
        t.setText(s);
        t.setTextSize(TypedValue.COMPLEX_UNIT_SP, sp);
        t.setTextColor(color);
        if (bold) t.setTypeface(Typeface.DEFAULT_BOLD);
        return t;
    }

    private GradientDrawable box(int fill, int stroke) {
        GradientDrawable g = new GradientDrawable();
        g.setColor(fill);
        g.setCornerRadius(dp(14));
        if (stroke != 0) g.setStroke(dp(1), stroke);
        return g;
    }

    private Button button(String label, boolean primary, View.OnClickListener l) {
        Button b = new Button(this);
        b.setText(label);
        b.setAllCaps(false);
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15);
        b.setTextColor(primary ? 0xFF001018 : FG);
        b.setBackground(box(primary ? ACC : 0, primary ? 0 : LINE));
        b.setMinHeight(dp(48));          // a finger, not a pointer
        b.setOnClickListener(l);
        return b;
    }

    private void render() {
        ScrollView sv = new ScrollView(this);
        sv.setBackgroundColor(BG);
        sv.setFillViewport(true);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setPadding(dp(16), dp(20), dp(16), dp(28));
        sv.addView(root);
        // Android 15+ draws every app edge to edge: the status bar, a notch and the gesture bar sit over the page
        // unless it moves itself out of their way (seen on Android 16: the title under the clock, 2026-12-18).
        sv.setOnApplyWindowInsetsListener((v, in) -> {
            int l, t, r, bt;
            if (Build.VERSION.SDK_INT >= 30) {
                android.graphics.Insets i = in.getInsets(android.view.WindowInsets.Type.systemBars()
                        | android.view.WindowInsets.Type.displayCutout());
                l = i.left; t = i.top; r = i.right; bt = i.bottom;
            } else {
                l = in.getSystemWindowInsetLeft(); t = in.getSystemWindowInsetTop();
                r = in.getSystemWindowInsetRight(); bt = in.getSystemWindowInsetBottom();
            }
            root.setPadding(dp(16) + l, dp(20) + t, dp(16) + r, dp(28) + bt);
            return in;
        });
        root.addView(text("HID-Fi", 26, FG, true));
        String sub = boards.isEmpty() ? "No boards yet"
                : boards.size() + (boards.size() == 1 ? " board" : " boards");
        TextView st = text(sub, 15, FG2, false);
        st.setPadding(0, dp(2), 0, dp(12));
        root.addView(st);
        banner = text(bannerText == null ? "" : bannerText, 15, bannerBad ? BAD : OK, false);
        banner.setPadding(dp(12), dp(10), dp(12), dp(10));
        banner.setBackground(box(CARD, bannerBad ? BAD : OK));
        banner.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
        banner.setVisibility(bannerText == null ? View.GONE : View.VISIBLE);
        LinearLayout.LayoutParams bl = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT);
        bl.bottomMargin = dp(12);
        root.addView(banner, bl);
        list = new LinearLayout(this);
        list.setOrientation(LinearLayout.VERTICAL);
        root.addView(list);
        if (boards.isEmpty()) {
            TextView how = text("To add your boards: on the computer the board is plugged into, open HID-Fi Companion and "
                    + "tap “Add to your phone”. Point this phone's camera at the code, open the page, and tap "
                    + "“Add to the HID-Fi app”.", 16, FG, false);
            how.setLineSpacing(0, 1.2f);
            how.setPadding(dp(14), dp(14), dp(14), dp(14));
            how.setBackground(box(CARD, LINE));
            list.addView(how);
        }
        for (final Boards.Board b : boards) list.addView(card(b));
        TextView note = text("Nothing here unlocks a board: each dashboard asks for its PIN.", 13, FG2, false);
        note.setPadding(0, dp(18), 0, 0);
        root.addView(note);
        setContentView(sv);
    }

    private View card(final Boards.Board b) {
        LinearLayout c = new LinearLayout(this);
        c.setOrientation(LinearLayout.VERTICAL);
        c.setPadding(dp(14), dp(12), dp(14), dp(12));
        c.setBackground(box(CARD, LINE));
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.bottomMargin = dp(10);
        c.setLayoutParams(lp);
        c.setTag(b.mac);
        c.addView(text(b.label, 18, FG, true));
        c.addView(text(b.host + (b.computer.isEmpty() ? "" : " · " + b.computer), 13, FG2, false));
        TextView state = text(b.state == null ? "Checking..." : b.state, 14, b.state == null ? FG2 : b.online ? OK : BAD, false);
        state.setTag("state");
        state.setPadding(0, dp(6), 0, dp(8));
        state.setContentDescription(b.label + ": " + state.getText());
        c.addView(state);
        LinearLayout row = new LinearLayout(this);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        Button open = button("Open", true, v -> open(b.url()));
        open.setContentDescription("Open " + b.label + "'s dashboard");
        row.addView(open, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        if (!b.ai.isEmpty()) {
            Button ask = button("Ask " + b.ai, false, v -> ask(b));
            LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1);
            p.leftMargin = dp(8);
            row.addView(ask, p);
        }
        Button rm = button("Remove", false, v -> remove(b));
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT);
        p.leftMargin = dp(8);
        rm.setPadding(dp(14), 0, dp(14), 0);
        row.addView(rm, p);
        c.addView(row);
        return c;
    }

    /** Every board at once, each with its own time limit: one that is off never holds the others. */
    private void checkAll() {
        for (final Boards.Board b : boards) {
            new Thread(() -> {
                Boards.check(b);
                runOnUiThread(() -> {
                    showState(b);
                    Boards.save(this, boards);
                    BoardWidget.updateAll(this);
                });
            }, "check-" + b.mac).start();
        }
    }

    private void showState(Boards.Board b) {
        if (list == null) return;
        View c = list.findViewWithTag(b.mac);
        if (c == null) return;
        TextView t = c.findViewWithTag("state");
        t.setText(b.state);
        t.setTextColor(b.online ? OK : BAD);
        t.setContentDescription(b.label + ": " + b.state);
    }

    private void open(String url) {
        try {
            startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(url)));
        } catch (ActivityNotFoundException e) {
            say("No browser on this phone can open it", true);
        }
    }

    private void remove(final Boards.Board b) {
        new AlertDialog.Builder(this).setTitle("Remove " + b.label + "?")
                .setMessage("Only from this phone. The board and its computer keep everything; add it again from "
                        + "HID-Fi Companion's code any time.")
                .setPositiveButton("Remove", (d, w) -> {
                    boards.remove(b);
                    Boards.save(this, boards);
                    afterChange();
                })
                .setNegativeButton("Keep", null).show();
    }

    private void ask(final Boards.Board b) {
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(dp(20), dp(8), dp(20), 0);
        askField = new EditText(this);
        askField.setHint("e.g. what is my IP address");
        askField.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_CAP_SENTENCES);
        askField.setTag("ask");
        box.addView(askField);
        final TextView askErr = text("", 14, BAD, false);
        askErr.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
        askErr.setVisibility(View.GONE);
        box.addView(askErr);
        final boolean canSpeak = new Intent(RecognizerIntent.ACTION_RECOGNIZE_SPEECH)
                .resolveActivity(getPackageManager()) != null;
        AlertDialog.Builder d = new AlertDialog.Builder(this).setTitle("Ask " + b.ai + " on " + (b.computer.isEmpty() ? "the computer" : b.computer))
                .setMessage("Your words open in the dashboard's AI tab. Nothing runs until you tap Run there.")
                .setView(box)
                .setPositiveButton("Ask", null)
                .setNegativeButton("Cancel", null);
        if (canSpeak) d.setNeutralButton("Speak", (x, w) -> {
            pending = b;
            Intent s = new Intent(RecognizerIntent.ACTION_RECOGNIZE_SPEECH)
                    .putExtra(RecognizerIntent.EXTRA_LANGUAGE_MODEL, RecognizerIntent.LANGUAGE_MODEL_FREE_FORM)
                    .putExtra(RecognizerIntent.EXTRA_PROMPT, "What should " + b.ai + " do?");
            try { startActivityForResult(s, SPEAK); } catch (ActivityNotFoundException e) { say("Speech is not available on this phone - type it", true); }
        });
        final AlertDialog dlg = d.create();
        // The dialog stays open when there are no words yet, and says so inside itself.
        dlg.setOnShowListener(x -> dlg.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(v -> {
            String words = askField.getText().toString().trim();
            if (words.isEmpty()) {
                askErr.setText("Type or say what you want first");
                askErr.setVisibility(View.VISIBLE);
                return;
            }
            dlg.dismiss();
            open(Boards.askUrl(b, words));
        }));
        dlg.show();
    }

    private Boards.Board pending;

    @Override protected void onActivityResult(int req, int res, Intent data) {
        super.onActivityResult(req, res, data);
        if (req != SPEAK || pending == null) return;
        ArrayList<String> got = data == null ? null : data.getStringArrayListExtra(RecognizerIntent.EXTRA_RESULTS);
        if (res != RESULT_OK || got == null || got.isEmpty()) { say("Nothing was heard - try again or type it", true); return; }
        open(Boards.askUrl(pending, got.get(0)));
    }

    /** Long-press the app icon: each board, straight to its dashboard. */
    private void shortcuts() {
        if (Build.VERSION.SDK_INT < 25) return;
        ShortcutManager sm = getSystemService(ShortcutManager.class);
        if (sm == null) return;
        List<ShortcutInfo> s = new ArrayList<>();
        int max = Math.min(sm.getMaxShortcutCountPerActivity(), 4);
        for (Boards.Board b : boards) {
            if (s.size() >= max) break;
            s.add(new ShortcutInfo.Builder(this, b.mac).setShortLabel(b.label).setLongLabel("Open " + b.label)
                    .setIcon(Icon.createWithResource(this, R.drawable.icon))
                    .setIntent(new Intent(Intent.ACTION_VIEW, Uri.parse(b.url()))).build());
        }
        try { sm.setDynamicShortcuts(s); } catch (Exception e) { /* a launcher that refuses: the app still works */ }
    }

    private void toast(String s) { say(s, false); }

    private void say(String s, boolean bad) {
        bannerText = s;
        bannerBad = bad;
        if (banner == null) return;
        banner.setText(s);
        banner.setTextColor(bad ? BAD : OK);
        banner.setBackground(box(CARD, bad ? BAD : OK));
        banner.setVisibility(View.VISIBLE);
        final String shown = s;
        banner.postDelayed(() -> {
            if (shown.equals(bannerText)) { bannerText = null; banner.setVisibility(View.GONE); }
        }, 10000);
    }
}
