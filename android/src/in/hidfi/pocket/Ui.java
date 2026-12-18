package in.hidfi.pocket;

/** HID-Fi's design tokens (hid_fi/web_ui.h :root), as Android colours. Text/background pairs are held to WCAG AA by
 *  tests/static/test_android_design.py - change a colour here and that test says whether it still reads. */
final class Ui {
    private Ui() {}
    static final int BG = 0xFF07090F;        // --bg
    static final int CARD = 0xFF151922;      // --bg2 with --surface over it
    static final int TONAL = 0xFF1E232D;     // --surface2: a quiet button
    static final int LINE = 0xFF252B35;      // --line over --bg2
    static final int FG = 0xFFEAF2F7;        // --fg
    static final int FG2 = 0xFF93A4B3;       // --fg2: secondary text
    static final int FG3 = 0xFF768898;       // --fg3 lifted to 4.8:1 on CARD (WCAG AA), still quieter than FG2
    static final int ACC = 0xFF00D2FF;       // --acc
    static final int ACC2 = 0xFF3A7BD5;      // --acc2
    static final int ON_ACC = 0xFF001018;    // text on --acc
    static final int OK = 0xFF22D39A;        // --ok
    static final int WARN = 0xFFFFB02E;      // --warn
    static final int BAD = 0xFFFF5A5A;       // --bad
    static final int SNACK = 0xFF1B2130;
}
