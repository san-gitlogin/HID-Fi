package in.hidfi.pocket;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Intent;
import android.content.pm.ShortcutInfo;
import android.content.pm.ShortcutManager;
import android.content.res.ColorStateList;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.Icon;
import android.graphics.drawable.RippleDrawable;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.speech.RecognizerIntent;
import android.text.InputType;
import android.text.SpannableStringBuilder;
import android.text.TextUtils;
import android.text.style.ForegroundColorSpan;
import android.text.style.TypefaceSpan;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.PopupMenu;
import android.widget.ScrollView;
import android.widget.TextView;

import java.util.ArrayList;
import java.util.List;

import static in.hidfi.pocket.Ui.*;

/** The boards, how each is, and one tap to its dashboard - the Companion's window, on a phone. In HID-Fi's own look:
 *  its tokens (Ui), its icons (generated from the dashboard's sprite), one primary action per card, destructive actions
 *  behind the card's ⋯ button, feedback in a snackbar that screen readers announce. */
public class MainActivity extends Activity {
    static final int FG = Ui.FG, FG2 = Ui.FG2;   // the widget's row colours
    static final int SPEAK = 7;

    private List<Boards.Board> boards = new ArrayList<>();
    private LinearLayout list;
    private EditText askField;
    private TextView snack;
    private Boards.Board pending;
    private final Typeface medium = Typeface.create("sans-serif-medium", Typeface.NORMAL);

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
        // Handled when the person answers - not when the dialog shows: a rotation or a text-size change recreates
        // the page, and the dialog with it (found 2026-12-18: the boards were never offered again).
        final Runnable done = () -> setIntent(new Intent(this, MainActivity.class));
        final List<Boards.Board> got = Boards.parse(u);
        if (got.isEmpty()) {
            done.run();
            new AlertDialog.Builder(this).setTitle("Nothing to add")
                    .setMessage("This link has no board this app can use. On the computer, open HID-Fi Companion, tap "
                            + "“Add to your phone” and scan the new code.")
                    .setPositiveButton("OK", null).show();
            return;
        }
        StringBuilder names = new StringBuilder();
        for (Boards.Board g : got) names.append("\n•  ").append(g.label);
        String from = got.get(0).computer.isEmpty() ? "" : " from " + got.get(0).computer;
        new AlertDialog.Builder(this).setTitle("Add " + got.size() + (got.size() == 1 ? " board" : " boards") + from + "?")
                .setMessage(names.toString().trim() + "\n\nNo PIN or password comes to this phone - each dashboard asks as usual.")
                .setPositiveButton("Add", (d, w) -> {
                    done.run();
                    int n = Boards.merge(boards, got);
                    Boards.save(this, boards);
                    afterChange();
                    say(n == got.size() ? (n == 1 ? "Board added" : n + " boards added")
                            : n == 0 ? "Updated - already here" : "Added " + n + ", updated the rest", false);
                    checkAll();
                })
                .setNegativeButton("Not now", (d, w) -> done.run())
                .setOnCancelListener(d -> done.run()).show();
    }

    private void afterChange() {
        render();
        BoardWidget.updateAll(this);
        shortcuts();
    }

    // ---- building blocks ------------------------------------------------------------------------------------------

    private int dp(float v) {
        return Math.round(TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, v, getResources().getDisplayMetrics()));
    }

    private TextView text(CharSequence s, float sp, int color, boolean strong) {
        TextView t = new TextView(this);
        t.setText(s);
        t.setTextSize(TypedValue.COMPLEX_UNIT_SP, sp);
        t.setTextColor(color);
        if (strong) t.setTypeface(medium);
        return t;
    }

    private GradientDrawable shape(int fill, int stroke, float radius) {
        GradientDrawable g = new GradientDrawable();
        g.setColor(fill);
        g.setCornerRadius(dp(radius));
        if (stroke != 0) g.setStroke(dp(1), stroke);
        return g;
    }

    private Drawable pressable(int fill, float radius, int ripple) {
        return new RippleDrawable(ColorStateList.valueOf(ripple), shape(fill, 0, radius), shape(0xFFFFFFFF, 0, radius));
    }

    private Drawable icon(int res, int color, int sizeDp) {
        Drawable d = getDrawable(res).mutate();
        d.setTint(color);
        d.setBounds(0, 0, dp(sizeDp), dp(sizeDp));
        return d;
    }

    /** A 48 dp button, its label on one line. Primary: filled with the accent. Otherwise: tonal. */
    private Button button(String label, int iconRes, boolean primary, View.OnClickListener l) {
        Button b = new Button(this);
        b.setText(label);
        b.setAllCaps(false);
        b.setSingleLine(true);
        b.setEllipsize(TextUtils.TruncateAt.END);
        b.setTypeface(medium);
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15);
        int fg = primary ? ON_ACC : FG;
        b.setTextColor(fg);
        b.setBackground(pressable(primary ? ACC : TONAL, 12, primary ? 0x33001018 : 0x22FFFFFF));
        b.setStateListAnimator(null);
        b.setMinHeight(dp(48));
        b.setMinimumHeight(dp(48));
        b.setPadding(dp(14), 0, dp(14), 0);
        if (iconRes != 0) {
            // The icon travels with the label, centred as one group (a compound drawable sits at the edge).
            SpannableStringBuilder t = new SpannableStringBuilder("\u2060  " + label);
            t.setSpan(new android.text.style.ImageSpan(icon(iconRes, fg, 18),
                    Build.VERSION.SDK_INT >= 29 ? android.text.style.DynamicDrawableSpan.ALIGN_CENTER
                            : android.text.style.DynamicDrawableSpan.ALIGN_BASELINE), 0, 1, 0);
            b.setText(t);
            b.setContentDescription(label);
        }
        b.setGravity(Gravity.CENTER);
        b.setOnClickListener(l);
        return b;
    }

    private ImageView iconButton(int res, String description, View.OnClickListener l) {
        ImageView v = new ImageView(this);
        v.setImageDrawable(icon(res, FG2, 22));
        v.setScaleType(ImageView.ScaleType.CENTER);
        v.setContentDescription(description);
        v.setBackground(new RippleDrawable(ColorStateList.valueOf(0x22FFFFFF), null, shape(0xFFFFFFFF, 0, 22)));
        v.setOnClickListener(l);
        v.setLayoutParams(new LinearLayout.LayoutParams(dp(44), dp(44)));
        return v;
    }

    private View dot(int color) {
        View v = new View(this);
        GradientDrawable g = new GradientDrawable();
        g.setShape(GradientDrawable.OVAL);
        g.setColor(color);
        v.setBackground(g);
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(dp(9), dp(9));
        p.rightMargin = dp(10);
        v.setLayoutParams(p);
        return v;
    }

    private static LinearLayout.LayoutParams wrap() {
        return new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
    }

    private static LinearLayout.LayoutParams fill() {
        return new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
    }

    // ---- the screen -------------------------------------------------------------------------------------------------

    private void render() {
        FrameLayout frame = new FrameLayout(this);
        frame.setBackgroundColor(BG);
        ScrollView sv = new ScrollView(this);
        sv.setFillViewport(true);
        frame.addView(sv);
        final LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        // The margins first: before Android 15 the insets callback does not always come on the first layout
        // (seen on Android 8 and 13: cards against the screen edges, 2026-12-18).
        root.setPadding(dp(20), dp(16), dp(20), dp(28));
        sv.addView(root);

        root.addView(header());
        list = new LinearLayout(this);
        list.setOrientation(LinearLayout.VERTICAL);
        LinearLayout.LayoutParams lp = fill();
        lp.topMargin = dp(20);
        root.addView(list, lp);
        if (boards.isEmpty()) list.addView(empty());
        for (Boards.Board b : boards) list.addView(card(b));

        TextView note = text("Each dashboard still asks for its PIN", 13, FG3, false);
        note.setCompoundDrawables(icon(R.drawable.ic_lock, FG3, 15), null, null, null);
        note.setCompoundDrawablePadding(dp(8));
        note.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout.LayoutParams np = wrap();
        np.topMargin = dp(16);
        np.gravity = Gravity.CENTER_HORIZONTAL;
        root.addView(note, np);

        snack = text("", 15, FG, false);
        snack.setPadding(dp(16), dp(14), dp(16), dp(14));
        snack.setBackground(shape(SNACK, LINE, 12));
        snack.setElevation(dp(6));
        snack.setCompoundDrawablePadding(dp(10));
        snack.setGravity(Gravity.CENTER_VERTICAL);
        snack.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
        snack.setVisibility(View.GONE);
        final FrameLayout.LayoutParams sp = new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.BOTTOM);
        frame.addView(snack, sp);

        // Android 15+ draws every app edge to edge: keep clear of the status bar, a notch and the gesture bar
        // (seen on Android 16: the title under the clock, 2026-12-18).
        frame.setOnApplyWindowInsetsListener((v, in) -> {
            int l, t, r, bt;
            if (Build.VERSION.SDK_INT >= 30) {
                android.graphics.Insets i = in.getInsets(android.view.WindowInsets.Type.systemBars()
                        | android.view.WindowInsets.Type.displayCutout());
                l = i.left; t = i.top; r = i.right; bt = i.bottom;
            } else {
                l = in.getSystemWindowInsetLeft(); t = in.getSystemWindowInsetTop();
                r = in.getSystemWindowInsetRight(); bt = in.getSystemWindowInsetBottom();
            }
            root.setPadding(dp(20) + l, dp(16) + t, dp(20) + r, dp(28) + bt);
            sp.setMargins(dp(16) + l, 0, dp(16) + r, dp(16) + bt);
            snack.setLayoutParams(sp);
            return in;
        });
        setContentView(frame);
        frame.requestApplyInsets();
    }

    private View header() {
        LinearLayout h = new LinearLayout(this);
        h.setOrientation(LinearLayout.HORIZONTAL);
        h.setGravity(Gravity.CENTER_VERTICAL);
        // The brand mark, as the dashboard draws it: the logo on the accent gradient.
        ImageView mark = new ImageView(this);
        mark.setImageDrawable(icon(R.drawable.ic_logo, ON_ACC, 24));
        mark.setScaleType(ImageView.ScaleType.CENTER);
        GradientDrawable g = new GradientDrawable(GradientDrawable.Orientation.TL_BR, new int[]{ACC, ACC2});
        g.setCornerRadius(dp(12));
        mark.setBackground(g);
        mark.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
        h.addView(mark, new LinearLayout.LayoutParams(dp(44), dp(44)));
        LinearLayout t = new LinearLayout(this);
        t.setOrientation(LinearLayout.VERTICAL);
        t.addView(text("HID-Fi", 22, FG, true));
        String sub = boards.isEmpty() ? "Your boards, in your pocket"
                : boards.size() + (boards.size() == 1 ? " board" : " boards") + computers();
        TextView s = text(sub, 14, FG2, false);
        s.setSingleLine(true);
        s.setEllipsize(TextUtils.TruncateAt.END);
        t.addView(s);
        LinearLayout.LayoutParams tp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1);
        tp.leftMargin = dp(14);
        h.addView(t, tp);
        if (!boards.isEmpty()) h.addView(iconButton(R.drawable.ic_refresh, "Check every board now", v -> {
            for (Boards.Board b : boards) b.state = null;
            for (Boards.Board b : boards) showState(b);
            checkAll();
        }));
        return h;
    }

    /** " · Santhu's MacBook" when every board came from one computer; else nothing (each card names its own). */
    private String computers() {
        String c = boards.get(0).computer;
        for (Boards.Board b : boards) if (!b.computer.equals(c)) return "";
        return c.isEmpty() ? "" : " · " + c;
    }

    private View empty() {
        LinearLayout e = new LinearLayout(this);
        e.setOrientation(LinearLayout.VERTICAL);
        e.setPadding(dp(20), dp(22), dp(20), dp(22));
        e.setBackground(shape(CARD, LINE, 16));
        e.addView(text("Add your boards", 20, FG, true));
        TextView lead = text("On the computer a board is plugged into:", 15, FG2, false);
        lead.setPadding(0, dp(4), 0, dp(10));
        e.addView(lead);
        String[] steps = {"Open HID-Fi Companion", "Tap “Add to your phone”",
                "Scan the code with this phone’s camera, then tap “Add to the HID-Fi app”"};
        for (int i = 0; i < steps.length; i++) {
            LinearLayout row = new LinearLayout(this);
            row.setOrientation(LinearLayout.HORIZONTAL);
            row.setPadding(0, dp(8), 0, dp(8));
            TextView n = text(String.valueOf(i + 1), 14, ACC, true);
            n.setGravity(Gravity.CENTER);
            n.setBackground(shape(TONAL, 0, 14));
            row.addView(n, new LinearLayout.LayoutParams(dp(28), dp(28)));
            TextView s = text(steps[i], 16, FG, false);
            s.setLineSpacing(0, 1.15f);
            LinearLayout.LayoutParams sp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1);
            sp.leftMargin = dp(14);
            sp.topMargin = dp(3);
            row.addView(s, sp);
            e.addView(row);
        }
        return e;
    }

    private View card(final Boards.Board b) {
        LinearLayout c = new LinearLayout(this);
        c.setOrientation(LinearLayout.VERTICAL);
        c.setPadding(dp(16), dp(10), dp(8), dp(16));
        c.setBackground(shape(CARD, LINE, 16));
        LinearLayout.LayoutParams lp = fill();
        lp.bottomMargin = dp(12);
        c.setLayoutParams(lp);
        c.setTag(b.mac);

        LinearLayout top = new LinearLayout(this);
        top.setOrientation(LinearLayout.HORIZONTAL);
        top.setGravity(Gravity.CENTER_VERTICAL);
        View d = dot(stateColor(b));
        d.setTag("dot");
        top.addView(d);
        TextView name = text(shownName(b), 18, FG, true);
        name.setSingleLine(true);
        name.setEllipsize(TextUtils.TruncateAt.END);
        top.addView(name, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        top.addView(iconButton(R.drawable.ic_more, "More for " + b.label, v -> more(v, b)));
        c.addView(top);

        // Status: one short word, then the quiet details; a hint only when something needs the person.
        LinearLayout body = new LinearLayout(this);
        body.setOrientation(LinearLayout.VERTICAL);
        body.setPadding(dp(19), 0, dp(8), 0);       // under the name, past the dot
        TextView state = text("", 14, FG2, false);
        state.setTag("state");
        state.setSingleLine(true);
        state.setEllipsize(TextUtils.TruncateAt.END);
        body.addView(state);
        TextView hint = text("", 13, FG3, false);
        hint.setTag("hint");
        hint.setPadding(0, dp(2), 0, 0);
        body.addView(hint);
        c.addView(body);

        // Side by side while each button gets 140 dp; stacked below that, never squeezed to "As...".
        boolean stack = !b.ai.isEmpty() && getResources().getConfiguration().screenWidthDp - 40 - 24 - 10 < 2 * 140;
        LinearLayout row = new LinearLayout(this);
        row.setOrientation(stack ? LinearLayout.VERTICAL : LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams rp = fill();
        rp.topMargin = dp(14);
        rp.rightMargin = dp(8);
        Button open = button("Open", R.drawable.ic_open, true, v -> open(b.url()));
        open.setContentDescription("Open " + b.label + "'s dashboard");
        row.addView(open, stack ? new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(48))
                : new LinearLayout.LayoutParams(0, dp(48), 1));
        if (!b.ai.isEmpty()) {
            Button ask = button("Ask " + b.ai, R.drawable.ic_ask, false, v -> ask(b));
            LinearLayout.LayoutParams p = stack ? new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(48))
                    : new LinearLayout.LayoutParams(0, dp(48), 1);
            if (stack) p.topMargin = dp(10); else p.leftMargin = dp(10);
            row.addView(ask, p);
        }
        c.addView(row, rp);
        fillState(c, b);
        return c;
    }

    /** Its name; when another board here has the same name, its short ID too, so two "Desk"s can be told apart. */
    private String shownName(Boards.Board b) {
        for (Boards.Board o : boards)
            if (o != b && o.label.equalsIgnoreCase(b.label)) return b.label + " \u00b7 " + b.mac.substring(6);
        return b.label;
    }

    private static int stateColor(Boards.Board b) {
        return b.state == null ? FG3 : b.online ? OK : WARN;
    }

    private void fillState(View c, Boards.Board b) {
        TextView state = c.findViewWithTag("state"), hint = c.findViewWithTag("hint");
        View d = c.findViewWithTag("dot");
        ((GradientDrawable) d.getBackground()).setColor(stateColor(b));
        SpannableStringBuilder s = new SpannableStringBuilder();
        String word, details = "", why = "";
        if (b.state == null) {
            word = "Checking…";
        } else if (b.online) {
            word = "Online";
            details = b.state.startsWith("Online") ? b.state.substring(6) : "";
        } else if (b.state.startsWith("Another device")) {
            word = "Moved?";
            why = "Another device answers at its address. Scan a new code in HID-Fi Companion.";
        } else {
            word = "Not reachable";
            why = "Is this phone on the board's WiFi?";
        }
        s.append(word);
        s.setSpan(new ForegroundColorSpan(stateColor(b)), 0, word.length(), 0);
        s.setSpan(new TypefaceSpan("sans-serif-medium"), 0, word.length(), 0);
        s.append(details);
        state.setText(s);
        hint.setText(why);
        hint.setVisibility(why.isEmpty() ? View.GONE : View.VISIBLE);
        state.setContentDescription(b.label + ": " + word + details + (why.isEmpty() ? "" : ". " + why));
    }

    private void more(View anchor, final Boards.Board b) {
        PopupMenu m = new PopupMenu(this, anchor);
        m.getMenu().add(0, 1, 0, "Copy address");
        m.getMenu().add(0, 2, 1, "Remove from this phone");
        m.setOnMenuItemClickListener(it -> {
            if (it.getItemId() == 1) {
                ClipboardManager cm = getSystemService(ClipboardManager.class);
                if (cm != null) cm.setPrimaryClip(ClipData.newPlainText("HID-Fi address", b.url()));
                say("Address copied", false);
            } else {
                remove(b);
            }
            return true;
        });
        m.show();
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
        if (c != null) fillState(c, b);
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
                    say(b.label + " removed from this phone", false);
                })
                .setNegativeButton("Keep", null).show();
    }

    private void ask(final Boards.Board b) {
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(dp(22), dp(4), dp(22), 0);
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
        AlertDialog.Builder d = new AlertDialog.Builder(this)
                .setTitle("Ask " + b.ai + " on " + (b.computer.isEmpty() ? "the computer" : b.computer))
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

    /** What just happened: a snackbar over the page, announced to screen readers, gone after a few seconds. */
    private void say(String s, boolean bad) {
        if (snack == null) return;
        snack.setText(s);
        snack.setCompoundDrawables(icon(bad ? R.drawable.ic_info : R.drawable.ic_check, bad ? WARN : OK, 20), null, null, null);
        snack.setVisibility(View.VISIBLE);
        snack.setAlpha(0f);
        snack.setTranslationY(dp(12));
        snack.animate().alpha(1f).translationY(0).setDuration(180).start();
        final String shown = s;
        snack.postDelayed(() -> {
            if (shown.contentEquals(snack.getText())) snack.animate().alpha(0f).setDuration(200)
                    .withEndAction(() -> snack.setVisibility(View.GONE)).start();
        }, 6000);
    }
}
