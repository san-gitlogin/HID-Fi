# AI control research: pilot experiments

Scripts behind docs/AI_CONTROL_RESEARCH.md section 2. macOS. Each prints **metrics only** - counts,
sizes, timings, app names - never text from the screen. They need the Accessibility permission for
the terminal that runs them; none captures the screen.

| Script | Experiment | Run |
|---|---|---|
| `axsurvey.swift` | E1/E5/E6: accessibility tree size, labels, walk time, locator time, menu bar catalogue | `swiftc -O axsurvey.swift -o /tmp/axs && /tmp/axs` |
| `chromium.swift` | E7: does asking Chrome/Electron for accessibility expose the page? (sets the flag, then clears it) | same pattern |
| `axevents.swift` | E4: accessibility events in 20 s, per type and per app, with the human idle time | same pattern |
| `termread.swift` | E8: can a terminal's text be read back through accessibility, and how fast? (sizes only) | same pattern |
| `causal_exp.py` | R2: board input vs every OS notification; caused vs live vs background (types into its own TextEdit document) | `python3 causal_exp.py 80` with the broker running |
| `win_markers.py` | R9: end markers through real PowerShell 5.1 and cmd.exe in the Windows VM | `python3 win_markers.py` with the VM up |
| `image_tokens.py` | E2: what a screenshot of the screen and of each window costs, logical vs Retina | `python3 image_tokens.py` |
