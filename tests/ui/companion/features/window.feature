Feature: The Companion's window - a card per board
  The window on macOS (WebKit), Windows (WebView2, Chromium) and Linux (the
  browser) shows this computer and every board as a card in a grid. Each
  scenario runs in Chromium and in WebKit, with the states the app's own model
  produces (tests/golden/companion_window_states.tsv). docs/COMPANION_WINDOW.md.

  # ---- it fits, at every size ----

  Scenario Outline: "<state>" fits a <width> px window
    Given the window is <width> px wide
    When the app shows "<state>"
    Then nothing scrolls sideways and no text is cut off
    And every button is inside its card or panel and at least 34 px tall
    And the page reported no error

    Examples:
      | state            | width |
      | looking          | 380   |
      | not-plugged      | 380   |
      | not-plugged      | 1280  |
      | one-online       | 380   |
      | one-online       | 880   |
      | one-live         | 600   |
      | pairing-code     | 380   |
      | waiting-for-pair | 600   |
      | screen-recording | 380   |
      | two-boards       | 380   |
      | two-boards       | 880   |
      | mixed            | 380   |
      | mixed            | 600   |
      | mixed            | 880   |
      | mixed            | 1280  |
      | companion-ready  | 600   |
      | sound-blocked    | 380   |
      | other-ai         | 380   |
      | other-ai         | 880   |
      | updating         | 380   |
      | updating         | 880   |
      | fifty            | 380   |
      | fifty            | 1280  |
      | markup           | 380   |
      | recovery-open    | 380   |
      | recovery-open    | 1280  |
      | recovery-erases  | 380   |
      | recovery-asking  | 600   |
      | agent-link-on    | 380   |
      | recovery-two-boards | 380 |
      | recovery-two-boards | 1280 |
      | factory-running  | 380   |
      | factory-waiting  | 380   |
      | factory-done     | 380   |
      | factory-failed   | 380   |
      | factory-unreachable | 380 |
      | mini-new         | 380  |
      | mini-no-hidfi-yet | 380  |
      | minis-many       | 340  |
      | minis-many       | 880  |
      | minis-many       | 1280 |
      | minis-damaged    | 380  |
      | minis-new-keys | 380 |
      | minis-new-keys | 1280 |
      | minis-47 | 380 |
      | minis-47 | 1280 |
      | minis-home-elsewhere | 380 |
      | minis-home-saved | 380 |
      | minis-home-saved | 1280 |
      | minis-old | 380 |
      | minis-update-coming | 380 |
      | minis-update-one-back | 380 |
      | minis-update-done | 880 |
      | minis-new-chips | 380 |
      | minis-new-chips | 1280 |
      | minis-there-or-not | 380 |
      | minis-there-or-not | 880 |
      | minis-not-told-yet | 380 |
      | mini-choose-hidfi | 380 |
      | mini-hidfi-elsewhere | 380 |
      | mini-hidfi-elsewhere | 880 |
      | minis-second-hidfi | 380 |
      | minis-hidfi-forgot | 380 |
      | minis-hidfi-forgot | 880 |

  Scenario Outline: The grid uses the width it has
    Given the window is <width> px wide
    When the app shows "mixed"
    Then the boards are in <columns> column(s)

    Examples:
      | width | columns |
      | 380   | 1       |
      | 700   | 2       |
      | 1000  | 3       |
      | 1440  | 4       |

  # ---- what a card says ----

  Scenario: An online board shows its address, version and round trip
    When the app shows "one-online"
    Then the card "HID-Fi 0A0BB8" reads "Online"
    And the card "HID-Fi 0A0BB8" shows "192.168.0.104"
    And the card "HID-Fi 0A0BB8" shows "v4.1"
    And the round trip of "HID-Fi 0A0BB8" reads "12 ms" and is good

  Scenario: The round trip's colour follows how quick it is
    When the app shows "mixed"
    Then the round trip of "HID-Fi 0A0BB8" reads "12 ms" and is good
    And the round trip of "HID-Fi 09F7C8" reads "64 ms" and is fair
    And the round trip of "HID-Fi DA1A2C" reads "184 ms" and is poor
    And the round trip of "HID-Fi 113355" reads "No reply" and is poor
    And the card "HID-Fi 113355" reads "Not answering"
    And the card "HID-Fi AA0001" has no round trip

  Scenario: A board being watched is live, with its count
    When the app shows "one-live"
    Then the card "HID-Fi 0A0BB8" reads "Live"
    And the card "HID-Fi 0A0BB8" shows "2 watching"
    And this computer reads "shown on 2 dashboards"

  Scenario: The pairing code is in the card that asks for it
    When the app shows "pairing-code"
    Then the card "HID-Fi 0A0BB8" shows the code "042 117"
    And the card "HID-Fi 0A0BB8" reads "Type the code"

  Scenario: A paired board that is not plugged in is shown, dimmed, last
    When the app shows "mixed"
    Then the last card is "HID-Fi BEEF01"
    And the card "HID-Fi BEEF01" reads "Not plugged in"
    And the card "HID-Fi BEEF01" has the button "Forget pairing"

  Scenario: What needs the person comes first
    When the app shows "mixed"
    Then the first card is "HID-Fi AA0002"
    And the counts read "1 needs you", "3 online" and "3 offline"

  Scenario: No board yet: what to do, step by step
    When the app shows "not-plugged"
    Then the window reads "Plug HID-Fi into this computer"
    And the window reads "2 HID-Fi boards are on the network"
    And there are 3 steps and no card

  Scenario: Still looking
    When the app shows "looking"
    Then the window reads "Looking for HID-Fi"

  Scenario: Names and messages are shown as text, never run
    When the app shows "markup"
    Then this computer reads "<script>window.__pwned=1</script>Mac"
    And the card "HID-Fi 0A0BB8" shows "<img src=x onerror=window.__pwned=1>"
    And nothing in the page ran from a name

  # ---- buttons do what they say ----

  Scenario: Open the dashboard
    When the app shows "two-boards"
    And I click "Open dashboard" on "HID-Fi 0A0BB8"
    Then the app is asked "act:open:DCB4D90A0BB8"
    And a note says "Opening the dashboard"

  Scenario: Pair again after a request ran out
    When the app shows "mixed"
    And I click "Pair again" on "HID-Fi AA0002"
    Then the app is asked "act:pair:DCB4D9AA0002"

  Scenario: On the home's other network, the board is brought to this computer's network
    When the app shows "two-networks"
    Then the card "HID-Fi 09F7C8" reads "Other network"
    And the card "HID-Fi 09F7C8" shows "This computer is on ARVISANTU C6, the board is on ARVISANTU: two networks"
    When I click "Bring it to this network" on "HID-Fi 09F7C8"
    Then the app is asked "act:bring:DCB4D909F7C8"

  Scenario: Someone using the board on its network is asked about before it moves
    When the app shows "two-networks-busy"
    Then the card "HID-Fi 09F7C8" shows "Someone is using the board on ARVISANTU right now"
    When I click "Move it anyway" on "HID-Fi 09F7C8"
    Then the app is asked "act:bring-force:DCB4D909F7C8"

  Scenario: A computer network the board never joined offers no move, only how to add it
    When the app shows "two-networks-unknown"
    Then the card "HID-Fi 09F7C8" has no button "Bring it to this network"
    And the card "HID-Fi 09F7C8" shows "Add this computer's WiFi to the board"

  Scenario: A board last seen on the home's other network is not set up from scratch
    When the app shows "not-reachable-last-on"
    Then the card "HID-Fi 09F7C8" shows "The board was last on ARVISANTU C6"

  Scenario: Forgetting is under Details and asks first
    When the app shows "one-online"
    Then the card "HID-Fi 0A0BB8" has no button "Forget pairing" in view
    When I open the details of "HID-Fi 0A0BB8"
    And I click "Forget pairing" on "HID-Fi 0A0BB8"
    Then a dialog asks "Forget this pairing?" naming "HID-Fi 0A0BB8"
    And the app was asked nothing
    When I answer "Cancel"
    Then the app was asked nothing
    And the focus is back on "Forget pairing"
    When I click "Forget pairing" on "HID-Fi 0A0BB8"
    And I answer "Forget"
    Then the app is asked "act:forget:DCB4D90A0BB8"

  Scenario: Escape closes the dialog without forgetting
    When the app shows "mixed"
    And I click "Forget pairing" on "HID-Fi BEEF01"
    And I press "Escape"
    Then no dialog is open
    And the app was asked nothing

  Scenario: Updating a board, and how far it is
    When the app shows "mixed"
    Then the card "HID-Fi 0A0BB8" shows "Update 4.2"
    And the card "HID-Fi 0A0BB8" shows "from 4.1 · 1.8 MB · over WiFi"
    And the card "HID-Fi 09F7C8" shows "Downloading update · 42%"
    And the card "HID-Fi DA1A2C" shows "Security update 4.2"
    When I click "Update to 4.2" on "HID-Fi 0A0BB8"
    Then the app is asked "act:update:DCB4D90A0BB8"
    When I click "Update to 4.2 by cable" on "HID-Fi DA1A2C"
    Then the app is asked "act:update-cable:DCB4D9DA1A2C"
    When I click "Cancel update" on "HID-Fi 09F7C8"
    Then the app is asked "act:cancel:DCB4D909F7C8"

  Scenario: A downloaded update: restart now, or keep this version
    When the app shows "updating"
    And I click "Restart now" on "HID-Fi 0A0BB8"
    Then the app is asked "act:restart:DCB4D90A0BB8"
    When I click "Keep this version" on "HID-Fi 0A0BB8"
    Then the app is asked "act:cancel:DCB4D90A0BB8"
    When I click "Resume update" on "HID-Fi 09F7C8"
    Then the app is asked "act:update-cable:DCB4D909F7C8"

  Scenario: This computer's sound and microphone switches
    When the app shows "one-online"
    Then the switch "Sound" is on and "Microphone" is off
    When I click the switch "Sound"
    Then the app is asked "act:sound-system"
    When I click the switch "Microphone"
    Then the app is asked "act:sound-mic"

  Scenario: Other AI apps are let in by a switch, and the texts to connect one are a click away
    When the app shows "one-online"
    Then the switch "Other AI apps" is off
    When I click the switch "Other AI apps"
    Then the app is asked "act:other-ai"
    When the app shows "other-ai"
    Then the switch "Other AI apps" is on
    And the window reads "anything that changes something asks you first"
    When I click "Copy the setup for Cursor or Claude Desktop"
    Then the app is asked to copy a text with "mcpServers" and "--mcp"
    And a note says "Paste it into the app's MCP settings"
    When I click "Copy the command for Claude Code"
    Then the app is asked to copy a text with "claude mcp add" and "--mcp"

  Scenario: Why sound cannot be shared, and the way to fix it
    When the app shows "sound-blocked"
    Then the window reads "The microphone cannot be shared"
    When I click "Allow microphone access"
    Then the app is asked "act:allow-mic"

  Scenario: Checking for updates now
    When the app shows "one-online"
    And I click "Check for updates"
    Then the app is asked "act:check-updates"
    When the app shows "checking"
    Then "Checking…" cannot be clicked

  Scenario: Check for updates always gets an answer
    # Owner, 2026-12-23: "the companion check for updates doesnt say anything if the app is already up to date".
    When the app shows "checked-up-to-date"
    Then the window reads "HID-Fi Companion"
    And the window reads "is up to date"
    And the window reads "are up to date"
    When the app shows "check-failed"
    Then the window reads "Could not check for updates"
    And the window reads "internet connection"
    When the app shows "one-online"
    Then the window does not read "Could not check"

  Scenario: A board that vanishes during its update is said to be gone, not left at a frozen percentage
    When the app shows "update-lost"
    Then the window reads "Board not answering"
    And the window reads "stopped answering at 42% of the update"
    When I click "Cancel update"
    Then the app is asked "act:cancel:DCB4D909F7C8"

  Scenario: An update a power cut stopped says so, and is offered again on the same card
    # Owner, 2026-12-23: cables pulled at mid-download. The card said "Update rolled back" and had nothing to press.
    When the app shows "checked-after-a-cut-update"
    Then the window reads "Update did not finish"
    And the window reads "lost power or restarted during the download"
    And the window does not read "rolled back"
    And the window reads "still runs the version it had"
    And the window reads "can update to 4.2"
    When I click "Update to 4.2"
    Then the app is asked "act:update:DCB4D909F7C8"

  Scenario: What concerns the computer is a banner, once
    When the app shows "screen-recording"
    Then there is a banner "Allow Screen Recording"
    And no card mentions "Screen Recording"
    When I click "Allow Screen Recording"
    Then the app is asked "act:allow-screen"
    When the app shows "mixed"
    And I click "Open network settings"
    Then the app is asked "act:net-settings"

  Scenario: The Companion's own update
    When the app shows "mixed"
    And I click "Download Companion 4.2.0"
    Then the app is asked "act:companion-get"
    When the app shows "companion-ready"
    And I click "Install 4.2.0 and restart"
    Then the app is asked "act:companion-install"

  Scenario: Copying a board's address from its details
    When the app shows "one-online"
    And I open the details of "HID-Fi 0A0BB8"
    And I copy "MAC" of "HID-Fi 0A0BB8"
    Then a note says "Copied DC:B4:D9:0A:0B:B8"

  Scenario: In a browser (Linux), copying uses the browser's own clipboard
    Given the window is open in a browser, not the app
    When the app shows "one-online"
    And I open the details of "HID-Fi 0A0BB8"
    And I copy "Address" of "HID-Fi 0A0BB8"
    Then a note says "Copied 192.168.0.104"
    And the clipboard holds "192.168.0.104" where the browser lets a test read it
    And the app was asked nothing

  Scenario: Details show the round trip and when it last answered
    Given the clock is 3 seconds after the last answer
    When the app shows "one-online"
    And I open the details of "HID-Fi 0A0BB8"
    Then the details of "HID-Fi 0A0BB8" read "Round trip" as "12 ms (median of the last 5; last 15 ms, spread 4 ms)"
    And the details of "HID-Fi 0A0BB8" read "Answer time" as "28 ms for a whole request"
    And the details of "HID-Fi 0A0BB8" read "Last answer" as "3 s ago"
    When 5 seconds pass
    Then the details of "HID-Fi 0A0BB8" read "Last answer" as "8 s ago"
    When I close the details of "HID-Fi 0A0BB8"
    Then the details of "HID-Fi 0A0BB8" are closed

  # ---- selecting, one or several ----

  Scenario: A click selects one card, a second click lets it go
    When the app shows "two-boards"
    And I click the card "HID-Fi 0A0BB8"
    Then only "HID-Fi 0A0BB8" is selected
    And the selection bar reads "1 selected"
    When I click the card "HID-Fi 09F7C8"
    Then only "HID-Fi 09F7C8" is selected
    When I click the card "HID-Fi 09F7C8"
    Then nothing is selected
    And the selection bar is hidden

  Scenario: Command or Control adds a card, Shift selects a range, the box toggles
    When the app shows "mixed"
    And I click the card "HID-Fi AA0002"
    And I click the card "HID-Fi 09F7C8" holding the add key
    Then "HID-Fi AA0002" and "HID-Fi 09F7C8" are selected
    When I click the card "HID-Fi 113355" holding Shift
    Then 4 cards are selected
    When I tick the box of "HID-Fi DA1A2C"
    Then 3 cards are selected
    When I click "Clear" in the selection bar
    Then nothing is selected

  Scenario: The selection bar offers only what every selected board can do
    When the app shows "mixed"
    And I click the card "HID-Fi 0A0BB8"
    And I click the card "HID-Fi 09F7C8" holding the add key
    Then the selection bar offers "Open dashboards" and "Forget"
    When I click the card "HID-Fi BEEF01" holding the add key
    Then the selection bar offers "Forget" only
    When I click "Forget" in the selection bar
    Then a dialog asks "Forget 3 pairings?" naming "HID-Fi 0A0BB8", "HID-Fi 09F7C8" and "HID-Fi BEEF01"
    When I answer "Forget"
    Then the app is asked "act:forget:DCB4D90A0BB8", "act:forget:DCB4D909F7C8" and "act:forget:DCB4D9BEEF01"
    And nothing is selected

  Scenario: Opening several dashboards at once, and updating several boards
    When the app shows "fifty"
    And I select every card with Command or Control A
    Then 50 cards are selected
    When I click "Clear" in the selection bar
    And I click the card "HID-Fi 000002"
    And I click the card "HID-Fi 000003" holding the add key
    And I click "Open dashboards" in the selection bar
    Then the app is asked "act:open:DCB4D9000002" and "act:open:DCB4D9000003"
    When the app shows "updating"
    And I click the card "HID-Fi DA1A2C"
    And I click the card "HID-Fi 113355" holding the add key
    And I click "Update" in the selection bar
    Then the app is asked "act:update:DCB4D9DA1A2C" and "act:update:DCB4D9113355"
    When I click the card "HID-Fi 0A0BB8" holding the add key
    Then the selection bar offers "Open dashboards" and "Forget"

  Scenario: Pairing several boards again at once
    When the app shows "pair-again-two"
    And I click the card "HID-Fi 0A0BB8"
    And I click the card "HID-Fi 09F7C8" holding the add key
    Then the selection bar offers "Open dashboards" and "Pair again"
    When I click "Pair again" in the selection bar
    Then the app is asked "act:pair:DCB4D90A0BB8" and "act:pair:DCB4D909F7C8"
    And a note says "Pairing again"

  Scenario: The keyboard does everything the mouse does
    Given the window is 1280 px wide
    When the app shows "mixed"
    And I click the card "HID-Fi AA0002"
    And I press "ArrowRight"
    Then "HID-Fi 0A0BB8" has the focus
    When I press "ArrowDown"
    Then the card below has the focus
    When I press "Home"
    Then "HID-Fi AA0002" has the focus
    When I press "End"
    Then "HID-Fi BEEF01" has the focus
    When I press "ArrowLeft"
    And I press "Space"
    Then "HID-Fi AA0002" and "HID-Fi AA0001" are selected
    When I press "Shift+ArrowLeft"
    Then 3 cards are selected
    When I press "Enter"
    Then the details of "HID-Fi 113355" are open
    When I press "Escape"
    Then nothing is selected
    When I press "Escape"
    Then the details of "HID-Fi 113355" are closed
    When I press "Escape"
    Then the app is asked "close"
    When I press "ArrowUp"
    And I press "Shift+Space"
    And I press "Meta+A"
    Then 7 cards are selected

  # ---- many boards ----

  Scenario: With four boards or more, a filter with counts
    When the app shows "fifty"
    Then the filter reads "All 50", "Needs you 8", "Online 35" and "Offline 7"
    When I filter "Needs you"
    Then 8 cards are shown
    When I filter "Offline"
    Then 7 cards are shown
    When I filter "Online"
    Then 35 cards are shown
    When I filter "All"
    Then 50 cards are shown

  Scenario: A selection survives a filter that hides it, and a filter can match nothing
    When the app shows "mixed"
    And I click the card "HID-Fi AA0002"
    And I filter "Online"
    Then 3 cards are shown
    And the selection bar reads "1 selected"
    When the app shows "mixed-no-attention"
    And I filter "Needs you"
    Then the window reads "No HID-Fi matches this filter"

  Scenario: Two boards need no filter
    When the app shows "two-boards"
    Then there is no filter

  # ---- updates keep what the person was doing ----

  Scenario: An update to the window keeps details open, selection and focus
    When the app shows "mixed"
    And I open the details of "HID-Fi 09F7C8"
    And I click the card "HID-Fi 0A0BB8"
    And I put the focus on "Update to 4.2" of "HID-Fi 0A0BB8"
    When the app shows "mixed" with every round trip 10 ms slower
    Then the round trip of "HID-Fi 0A0BB8" reads "22 ms" and is good
    And the details of "HID-Fi 09F7C8" are open
    And only "HID-Fi 0A0BB8" is selected
    And "Update to 4.2" of "HID-Fi 0A0BB8" has the focus
    And no card was built again

  Scenario: A board that leaves takes its selection with it
    When the app shows "two-boards"
    And I click the card "HID-Fi 09F7C8"
    And I put the focus on the card "HID-Fi 09F7C8"
    When the app shows "one-online"
    Then nothing is selected
    And the selection bar is hidden
    And "HID-Fi 0A0BB8" has the focus

  Scenario: A board that arrives slides in
    When the app shows "one-online"
    And the app shows "two-boards"
    Then the card "HID-Fi 09F7C8" arrives with an animation

  # ---- fast, accessible, calm ----

  @timing
  Scenario: Fifty boards draw and update quickly
    Given the window is 1280 px wide
    When the app shows "fifty"
    Then drawing took under 40 ms
    When the app shows "fifty" 20 times with new round trips
    Then each update fits in one frame of a 60 Hz screen

  Scenario: Every control has a name a screen reader can say
    When the app shows "mixed"
    Then every button has an accessible name
    And the grid is a list where several can be selected
    And every card says its board and state
    And the switches say whether they are on

  Scenario: Reduced motion means no movement
    Given the person asked for reduced motion
    When the app shows "one-live"
    Then nothing on the page moves

  # ---- recovery mode: BOOT held 8 s on a board (docs/RECOVERY_MODE.md) ----

  Scenario: A board in recovery mode says so, with what can be done
    When the app shows "recovery-open"
    Then the card "HID-Fi 09F7C8" shows "Recovery mode is open"
    And the card "HID-Fi 09F7C8" shows "Closes by itself in 4:47"
    And the card "HID-Fi 09F7C8" shows "access PIN set"
    And the card "HID-Fi 09F7C8" does not show "k7m2"

  Scenario: Asking the board whether it is in recovery mode
    When the app shows "recovery-asking"
    Then the card "HID-Fi 09F7C8" shows "Asking the board"
    And the card "HID-Fi 09F7C8" has no button "Show WiFi password"

  # D-22: the state comes from the app's real recovery worker asking a board whose USB serial is the agent link
  Scenario: A board with the AI agent link on is not shown as recovery mode
    When the app shows "agent-link-on"
    Then the card "HID-Fi 09F7C8" does not show "Recovery mode"
    And the card "HID-Fi 09F7C8" does not show "This board is not in recovery mode."

  Scenario: The WiFi password is shown only when asked, and hidden again
    When the app shows "recovery-open"
    And I click "Show WiFi password" on "HID-Fi 09F7C8"
    Then the app is asked for recovery {"mac":"DCB4D909F7C8","op":"reveal"}
    And the card "HID-Fi 09F7C8" does not show "k7m2-x9qp-4tre"
    When the app answers {"mac":"DCB4D909F7C8","op":"reveal","ok":true,"ssid":"ESP32-HID-09F7C8","password":"k7m2-x9qp-4tre","open":false}
    Then the card "HID-Fi 09F7C8" shows "k7m2-x9qp-4tre"
    When I click "Hide" on "HID-Fi 09F7C8"
    Then the card "HID-Fi 09F7C8" does not show "k7m2-x9qp-4tre"

  Scenario: A new WiFi password, typed twice
    When the app shows "recovery-open"
    And I click "New WiFi password" on "HID-Fi 09F7C8"
    And I type "a-new-pass-1" into "New WiFi password (8 to 63 characters)" on "HID-Fi 09F7C8"
    And I type "a-new-pass-2" into "Type it again" on "HID-Fi 09F7C8"
    And I click "Set the new password" on "HID-Fi 09F7C8"
    Then the card "HID-Fi 09F7C8" shows "They did not match. Nothing changed."
    And the app is not asked for recovery
    When I type "a-new-pass-1" into "Type it again" on "HID-Fi 09F7C8"
    And I click "Set the new password" on "HID-Fi 09F7C8"
    Then the app is asked for recovery {"mac":"DCB4D909F7C8","op":"set_password","value":"a-new-pass-1"}
    When the app answers {"mac":"DCB4D909F7C8","op":"set_password","ok":true,"text":"Done. Join 'ESP32-HID-09F7C8' with the new password."}
    Then the card "HID-Fi 09F7C8" shows "Done. Join"

  Scenario: A WiFi password the radio cannot use is never sent
    When the app shows "recovery-open"
    And I click "New WiFi password" on "HID-Fi 09F7C8"
    And I type "short" into "New WiFi password (8 to 63 characters)" on "HID-Fi 09F7C8"
    And I type "short" into "Type it again" on "HID-Fi 09F7C8"
    And I click "Set the new password" on "HID-Fi 09F7C8"
    Then the card "HID-Fi 09F7C8" shows "A WiFi password needs 8 to 63 characters"
    And the app is not asked for recovery
    When I click "Cancel" on "HID-Fi 09F7C8"
    Then the card "HID-Fi 09F7C8" has no button "Set the new password"

  Scenario: Resetting the PIN keeps a vault that has its own vault PIN
    When the app shows "recovery-open"
    And I click "Reset access PIN" on "HID-Fi 09F7C8"
    Then the card "HID-Fi 09F7C8" has no field "Type ERASE to reset the PIN and erase them"
    When I type "1357" into "New 4 digit access PIN, or empty to turn the PIN off" on "HID-Fi 09F7C8"
    And I click "Reset the PIN" on "HID-Fi 09F7C8"
    Then the app is asked for recovery {"mac":"DCB4D909F7C8","op":"reset_pin","value":"1357","erase":false}

  Scenario: An unguarded vault is erased only after ERASE is typed
    When the app shows "recovery-erases"
    And I click "Reset access PIN" on "HID-Fi 09F7C8"
    Then the card "HID-Fi 09F7C8" shows "WILL BE ERASED"
    When I type "12a4" into "New 4 digit access PIN, or empty to turn the PIN off" on "HID-Fi 09F7C8"
    And I click "Reset the PIN" on "HID-Fi 09F7C8"
    Then the card "HID-Fi 09F7C8" shows "A PIN is four digits. Nothing changed."
    And the app is not asked for recovery
    When I type "1357" into "New 4 digit access PIN, or empty to turn the PIN off" on "HID-Fi 09F7C8"
    And I type "ERASE" into "Type ERASE to reset the PIN and erase them" on "HID-Fi 09F7C8"
    And I click "Reset the PIN" on "HID-Fi 09F7C8"
    Then the app is asked for recovery {"mac":"DCB4D909F7C8","op":"reset_pin","value":"1357","erase":true}
    When the app answers {"mac":"DCB4D909F7C8","op":"reset_pin","ok":false,"text":"2 stored password(s) WILL BE ERASED - they were guarded by the access PIN. Type ERASE to go ahead."}
    Then the card "HID-Fi 09F7C8" shows "Type ERASE to go ahead"

  Scenario: Closing recovery mode
    When the app shows "recovery-open"
    And I click "Close recovery mode" on "HID-Fi 09F7C8"
    Then the app is asked for recovery {"mac":"DCB4D909F7C8","op":"close"}
    When the app shows "one-online"
    Then the window reads "HID-Fi"

  # ---- which board is in recovery mode, among several ----

  Scenario: A board in recovery mode says so on its card and comes first
    When the app shows "recovery-two-boards"
    Then the first card is "HID-Fi 09F7C8"
    And the card "HID-Fi 09F7C8" reads "Recovery mode"
    And the card "HID-Fi 0A0BB8" reads "Online"
    And the window reads "1 in recovery mode"

  # ---- factory reset (docs/FACTORY_RESET.md) ----

  Scenario: Factory reset asks first: what goes, what stays, which way, and a box to tick
    Given the window's clock can be fast-forwarded
    When the app shows "factory-paired"
    And I open the details of "HID-Fi 09F7C8"
    And I click "Factory reset…" on "HID-Fi 09F7C8"
    Then the factory-reset dialog reads "Everything on this board will be erased"
    And the factory-reset dialog reads "Stored passwords (the vault)"
    And the factory-reset dialog reads "It keeps its own WiFi name"
    And the factory-reset dialog reads "the erase goes down this USB cable"
    And the dialog's "Factory reset" cannot be clicked
    When I tick "I understand everything on this board will be erased" in the dialog
    And I click "Factory reset" in the dialog
    Then the dialog has the button "Cancel (10)"
    When 10 seconds pass in the window
    Then the app is sent "act:reset:DCB4D909F7C8"

  Scenario: The countdown can be cancelled, and nothing is sent
    Given the window's clock can be fast-forwarded
    When the app shows "factory-paired"
    And I open the details of "HID-Fi 09F7C8"
    And I click "Factory reset…" on "HID-Fi 09F7C8"
    And I tick "I understand everything on this board will be erased" in the dialog
    And I click "Factory reset" in the dialog
    And 3 seconds pass in the window
    Then the dialog has the button "Cancel (7)"
    When I click "Cancel (7)" in the dialog
    Then the window reads "Cancelled - nothing was changed"
    When 10 seconds pass in the window
    Then the app is not sent "act:reset:DCB4D909F7C8"
    And the factory-reset dialog is closed

  Scenario: Escape cancels the countdown too
    Given the window's clock can be fast-forwarded
    When the app shows "factory-paired"
    And I open the details of "HID-Fi 09F7C8"
    And I click "Factory reset…" on "HID-Fi 09F7C8"
    And I tick "I understand everything on this board will be erased" in the dialog
    And I click "Factory reset" in the dialog
    And I press "Escape"
    And 10 seconds pass in the window
    Then the app is not sent "act:reset:DCB4D909F7C8"
    And the factory-reset dialog is closed

  Scenario: A computer that is not paired says the phone will ask
    When the app shows "factory-request"
    And I open the details of "HID-Fi 09F7C8"
    And I click "Factory reset…" on "HID-Fi 09F7C8"
    Then the factory-reset dialog reads "its dashboard will ask you to approve, with the access PIN"
    When I click "Cancel" in the dialog
    Then the factory-reset dialog is closed

  Scenario: A board this computer cannot reach says where else to go, and cannot be started
    When the app shows "factory-unreachable"
    And I open the details of "HID-Fi 09F7C8"
    And I click "Factory reset…" on "HID-Fi 09F7C8"
    Then the factory-reset dialog reads "Settings, Factory reset in its dashboard"
    And the dialog has no button "Factory reset"

  Scenario: A reset that runs shows its steps, in the dialog and on the card
    When the app shows "factory-running"
    Then the card "HID-Fi 09F7C8" reads "Factory reset"
    And the card "HID-Fi 09F7C8" shows "Factory reset: Erasing over USB"
    When I open the details of "HID-Fi 09F7C8"
    And I click "Factory reset…" on "HID-Fi 09F7C8"
    Then the step "Restarting with its USB link" is done
    And the step "Erasing over USB" is under way
    And the step "Restarting as new" is to come
    When I click "Hide - it carries on" in the dialog
    Then the factory-reset dialog is closed

  Scenario: Waiting for the phone says what to do and how long is left
    When the app shows "factory-waiting"
    And I open the details of "HID-Fi 09F7C8"
    And I click "Factory reset…" on "HID-Fi 09F7C8"
    Then the factory-reset dialog reads "1:35 left to approve"
    And the factory-reset dialog reads "Nothing changes until you do"

  Scenario: The result says what happened, and Done clears it
    When the app shows "factory-done"
    Then the card "HID-Fi 09F7C8" shows "Factory reset: erased"
    When I open the details of "HID-Fi 09F7C8"
    And I click "Factory reset…" on "HID-Fi 09F7C8"
    Then the factory-reset dialog reads "join its WiFi ESP32-HID-09F7C8 again"
    When I click "Done" in the dialog
    Then the app is sent "act:reset-clear:DCB4D909F7C8"
    And the factory-reset dialog is closed

  Scenario: A refused reset says nothing was changed
    When the app shows "factory-failed"
    Then the card "HID-Fi 09F7C8" shows "Factory reset: nothing was changed"
    When I open the details of "HID-Fi 09F7C8"
    And I click "Factory reset…" on "HID-Fi 09F7C8"
    Then the step "Asking the board" failed
    And the factory-reset dialog reads "Nothing was changed"

  Scenario: Recovery mode's panel offers factory reset too
    When the app shows "recovery-open"
    And I click "Factory reset" on "HID-Fi 09F7C8"
    Then the factory-reset dialog reads "Recovery mode is open, so the erase goes down this board's USB link"
    When I click the dialog's background
    Then the factory-reset dialog is closed


  Scenario: The select box says what it is for
    When the app shows "two-boards"
    Then the card "HID-Fi 0A0BB8" has a select box titled "Select, to act on several boards at once"

  # ---- D-36: voice on this computer ----
  Scenario: The computer's card says whether voice is ready, getting ready, or why not
    When the app shows "two-boards"
    Then this computer reads "Voice is ready"
    When the app shows "voice-preparing"
    Then this computer reads "downloading the speech model once (148 MB)"
    When the app shows "voice-unavailable"
    Then this computer reads "Voice is not available: the speech model could not be downloaded"

  # ---- The board's WiFi (owner 2026-12-18: "show which wifi network the board is connected to") ----
  Scenario: Each board shows its WiFi at a glance, the signal and whose network it is on hover
    When the app shows "wifi-same-and-other"
    Then the card "HID-Fi 0A0BB8" has the WiFi chip "ARVISANTU" saying "strong signal (-48 dBm) - same network as this computer"
    And the card "HID-Fi 09F7C8" has the WiFi chip "ARVISANTU_EXT" saying "weak signal (-81 dBm) - not this computer's network"
    And the WiFi chip on "HID-Fi 09F7C8" warns

  Scenario: A board on its own WiFi only, a long or odd network name, and one not answered yet
    When the app shows "wifi-own-long-unknown"
    Then the card "HID-Fi 0A0BB8" has the WiFi chip "Own WiFi only" saying "on its own WiFi ESP32-HID-4C39EC"
    And the WiFi chip on "HID-Fi 09F7C8" shows its name as text and fits the card
    And the card "HID-Fi DA1A2C" has no WiFi chip
    And the details of "HID-Fi DA1A2C" read "WiFi" as "Checking..."

  # ---- A name people recognise (owner 2026-12-18: "people can't remember MAC much") ----
  Scenario: A named board is shown by its name, with its WiFi name kept in the details
    When the app shows "board-names"
    Then the card "Studio" shows "Online"
    And the details of "Studio" read "Board" as "HID-Fi 0A0BB8"
    And the name box on "Studio" says "Named “Studio” - every dashboard and phone shows it"

  Scenario: Naming a board sends the name to the board, and a name it would refuse is caught first
    When the app shows "board-names"
    And I open the details of "HID-Fi 09F7C8"
    And I give "HID-Fi 09F7C8" the name "Office PC"
    Then the app is sent the name "Office PC" for "DCB4D909F7C8"
    And the name box on "HID-Fi 09F7C8" says "Saving on the board..."
    When I type "My office desk computer with emojis 😀😀" into "e.g. Studio, Office PC" on "HID-Fi 09F7C8"
    Then the name box on "HID-Fi 09F7C8" says "Too long by"
    And the name box on "HID-Fi 09F7C8" cannot be saved

  Scenario: One tap names the board after this computer, another clears the name
    When the app shows "board-names"
    And I open the details of "Studio"
    And I tap the name link "Use this computer's name" on "Studio"
    Then the app is sent the computer's name for "DCB4D90A0BB8"
    When I tap the name link "Clear name" on "Studio"
    Then the app is sent a cleared name for "DCB4D90A0BB8"

  Scenario: A rename the board refused says why; a board not paired here cannot be named from here
    When the app shows "board-names"
    Then the details of "HID-Fi DA1A2C" read "Pairing" as "Pairing: waiting for Pair on the dashboard"
    And the name box on "HID-Fi DA1A2C" cannot be used and says "Pair this computer with the board to name it from here."

  # ---- HID-Fi Pocket: a code a phone scans (owner 2026-12-18) ----
  Scenario: Asking for a phone code sends it to the app, and preparing says what is happening
    When the app shows "one-online"
    And I click "Add to your phone"
    Then the app is sent "pocket:on"
    When the app shows "pocket-preparing"
    Then the window reads "Preparing the phone setup..."
    And the window reads "Making the HID-Fi Shortcut for your boards"
    And the phone code is not shown

  Scenario: A ready code shows the code, how long it works, and what the phone gets - and can be closed
    When the app shows "pocket-ready"
    Then the phone code is shown, black on white, at least 160 pixels wide
    And the phone code, as drawn, decodes to the address shown under it
    And the window reads "Scan this with the phone's camera"
    And the window reads "works for 10 more minutes and carries no PIN or password"
    And the window reads "see how it is, ask Claude"
    And the window reads "an icon on the Home Screen for each board"
    When I click "Copy the address"
    Then the app is sent "copy:http://192.168.0.100:47803/p/0123456789abcdef0123456789abcdef/"
    When I click "Close"
    Then the app is sent "pocket:off"

  Scenario: Without a Shortcut from this computer the window says why, and the icons still come
    When the app shows "pocket-ready-no-shortcut"
    Then the window reads "no Shortcut from here - Only a Mac can sign a Shortcut"
    And the window reads "works for 2 more minutes"
    And the window reads "an icon on the Home Screen for each board"

  Scenario: A code that ran out says so and makes a new one in one click
    When the app shows "pocket-ran-out"
    Then the window reads "The code ran out"
    And the phone code is not shown
    When I click "Make a new code"
    Then the app is sent "pocket:on"

  Scenario: A setup that could not start says why and offers to try again
    When the app shows "pocket-failed"
    Then the window reads "The phone setup could not start"
    And the window reads "Let a board join your WiFi"
    When I click "Try again"
    Then the app is sent "pocket:on"

  Scenario: Typing a name and tapping Save sends it; Save stays off until the name changed
    When the app shows "board-names"
    And I open the details of "HID-Fi 09F7C8"
    Then the name box on "HID-Fi 09F7C8" cannot be saved
    When I type "Desk" into "e.g. Studio, Office PC" on "HID-Fi 09F7C8"
    And I tap Save in the name box on "HID-Fi 09F7C8"
    Then the app is sent the name "Desk" for "DCB4D909F7C8"

  Scenario: Without a Mini the window says nothing about Minis
    When the app shows "one-online"
    Then nothing about Minis is shown

  Scenario: A new Mini gets a name and a room and joins the home
    When the app shows "mini-new"
    Then the Mini "New Mini" shows "0A:0B:0C:00:00:01"
    When I click "Set it up" on the Mini "New Mini"
    And I write "Hall" as the name of the Mini "New Mini"
    And I write "Upstairs" as the room of the Mini "New Mini"
    And I click "Add to my home" on the Mini "New Mini"
    Then the app is asked about a Mini {"op": "setup", "mac": "0A0B0C000001", "name": "Hall", "room": "Upstairs", "yes": false}

  Scenario: A Mini without a name is not added, and the window says why
    When the app shows "mini-new"
    And I click "Set it up" on the Mini "New Mini"
    And I click "Add to my home" on the Mini "New Mini"
    Then the Mini "New Mini" shows "Give it a name first."
    And the app is asked nothing about a Mini

  Scenario: What I am typing stays when the window is drawn again
    When the app shows "mini-new"
    And I click "Set it up" on the Mini "New Mini"
    And I write "Kitch" as the name of the Mini "New Mini"
    And the app shows "minis-many"
    And the app shows "mini-new"
    Then the name of the Mini "New Mini" is "Kitch"

  Scenario: Before a HID-Fi belongs to the home, a Mini cannot be added and the window says what is missing
    When the app shows "mini-no-hidfi-yet"
    Then the Mini "New Mini" shows "Choose a HID-Fi for your Minis first"
    And the Mini "New Mini" has no button "Set it up"

  Scenario: A Mini of another home is moved only after a yes
    When the app shows "minis-many"
    And I click "Move it to my home" on the Mini "Mini of another home"
    And I write "Attic" as the name of the Mini "Mini of another home"
    And I click "Move to my home" on the Mini "Mini of another home"
    Then a dialog asks "Move this Mini to your home?" naming "stop working there"
    And the app is asked nothing about a Mini
    When I answer "Cancel"
    Then the app is asked nothing about a Mini
    When I click "Move to my home" on the Mini "Mini of another home"
    And I answer "Move it"
    Then the app is asked about a Mini {"op": "setup", "mac": "0A0B0C000002", "name": "Attic", "room": "", "yes": true}

  Scenario: While a Mini is being set up it cannot be asked twice
    When the app shows "minis-many"
    Then the Mini "New Mini" shows "Setting up…"
    And the Mini "New Mini" has no button "Set it up"
    When I click "Cancel" on the Mini "New Mini"
    Then the app is asked about a Mini {"op": "stop", "mac": "0A0B0C000001"}

  Scenario: Setting up a Mini can be left again without anything happening
    When the app shows "mini-new"
    And I click "Set it up" on the Mini "New Mini"
    And I write "Wrong" as the name of the Mini "New Mini"
    And I click "Cancel" on the Mini "New Mini"
    Then the Mini "New Mini" has no button "Add to my home"
    And the app is asked nothing about a Mini
    When I click "Set it up" on the Mini "New Mini"
    Then the name of the Mini "New Mini" is ""
    When I press "Escape"
    Then the Mini "New Mini" has no button "Add to my home"
    And the window is not closed

  Scenario: Which one is this: its light blinks, and the window says to look for it
    When the app shows "minis-there-or-not"
    And I click "Blink" on the Mini "Hall"
    Then the app is asked about a Mini {"op": "blink", "mac": "0A0B0C000011", "on": true}
    When the app shows "minis-which-one"
    Then the Mini "Hall" shows "Look for the one whose light blinks."
    When I click "Stop" on the Mini "Hall"
    Then the app is asked last about a Mini {"op": "blink", "mac": "0A0B0C000011", "on": false}

  Scenario: Which HID-Fi is this
    When the app shows "mini-new"
    And I click "Blink" on "HID-Fi 0A0BB8"
    Then the app is asked "act:blink:DCB4D90A0BB8"
    When the app shows "hidfi-blink-asked"
    Then the window reads "Asking…"
    When the app shows "hidfi-blinks"
    Then the window reads "Look for the board whose light blinks."
    When I click "Stop" on "HID-Fi 0A0BB8"
    Then the app is sent "act:blink-off:DCB4D90A0BB8"
    When the app shows "hidfi-cannot-blink"
    Then the window reads "Update this HID-Fi first."

  Scenario: The details of a Mini name it exactly
    When the app shows "minis-which-one"
    Then the Mini "Hall" has no button "Remove"
    When I open the details of the Mini "Hall"
    Then the Mini "Hall" shows "0A:0B:0C:00:00:11"
    And the Mini "Hall" shows "Mini 1 of your home"
    When I click "Copy MAC" on the Mini "Hall"
    Then the app is sent "copy:0A:0B:0C:00:00:11"

  Scenario: A board I hid by mistake comes back
    When the app shows "minis-which-one"
    And I click "Show the board you hid"
    Then the app is asked about a Mini {"op": "show_hidden"}

  Scenario: Choosing a HID-Fi can be cancelled while it is being set up
    When the app shows "minis-second-hidfi"
    And I click "Cancel" on the Mini "Add another HID-Fi"
    Then the app is asked about a Mini {"op": "stop", "mac": "DCB4D909F7C8"}

  Scenario: Opening another home can be left again
    When the app shows "minis-home-here"
    And I open "Move or protect your home"
    And I click "Open another home here"
    And I click "Cancel"
    Then the window does not read "The saved home (a file that ends in .hidfi-home)"

  Scenario: Only those that need me, or those in reach
    When the app shows "minis-47"
    And I show the Minis "Needs you"
    Then 1 Minis are shown
    When I show the Minis "In reach"
    Then 46 Minis are shown
    When I show the Minis "All"
    Then 47 Minis are shown

  Scenario: Thousands of Minis open as quickly as a few, and all can be reached by scrolling
    When the app shows 3000 Minis
    Then drawing took under 200 ms
    And at most 200 Minis are drawn
    When I look for the Mini "mini 2999"
    Then the Minis shown are "Mini 2999"
    When I look for the Mini " "
    And I scroll to the end again and again
    Then the last Mini is "Mini 3000"

  Scenario: Each Mini shows its room, what is on it, and what became of it
    When the app shows "minis-many"
    Then the Mini "Hall" shows "Plugged in"
    And the Mini "Hall" shows "Microphone"
    And the Mini "Hall" shows "Hall belongs to your home now. You can unplug it."
    And the Mini "Living room by the big window" shows "Living room upstairs"
    And the Mini "Living room by the big window" shows "and 5 more"
    And the Mini "Mini that cannot be reached" shows "Another program is using this Mini's cable"

  Scenario: Renaming a Mini starts from the name it has
    When the app shows "minis-many"
    And I open the details of the Mini "Hall"
    And I click "Rename" on the Mini "Hall"
    Then the name of the Mini "Hall" is "Hall"
    When I write "Entrance" as the name of the Mini "Hall"
    And I click "Save" on the Mini "Hall"
    Then the app is asked about a Mini {"op": "rename", "node": 1, "name": "Entrance", "room": "Hall"}

  Scenario: Cancel and Escape take a new name back, and Escape does not close the window
    When the app shows "minis-many"
    And I open the details of the Mini "Hall"
    And I click "Rename" on the Mini "Hall"
    And I write "Wrong" as the name of the Mini "Hall"
    And I press "Escape"
    Then the Mini "Hall" has no button "Save"
    And the window is not closed
    When I click "Rename" on the Mini "Hall"
    Then the name of the Mini "Hall" is "Hall"
    When I click "Cancel" on the Mini "Hall"
    Then the Mini "Hall" has no button "Save"
    And the app is asked nothing about a Mini

  Scenario: Removing a Mini asks first
    When the app shows "minis-many"
    And I open the details of the Mini "Buttons"
    And I click "Remove" on the Mini "Buttons"
    Then a dialog asks "Remove Buttons?" naming "add it again"
    When I answer "Remove"
    Then the app is asked about a Mini {"op": "remove", "node": 3}

  Scenario: What became of it is said once
    When the app shows "minis-many"
    Then there is no short message
    When the app says "Saved." about a Mini
    Then a short message says "Saved."

  Scenario: A damaged list of Minis is said, and nothing can be done by mistake
    When the app shows "minis-damaged"
    Then the window reads "The list of your Minis cannot be read"
    When the app shows "one-online"
    Then nothing about Minis is shown

  Scenario: The first step with a Mini is to choose the HID-Fi it works with
    When the app shows "mini-choose-hidfi"
    Then the Mini "Choose a HID-Fi for your Minis" shows "HID-Fi 0A0BB8"
    When I click "Use this one: HID-Fi 0A0BB8"
    Then the app is asked about a Mini {"op": "join", "mac": "DCB4D90A0BB8", "yes": false}

  Scenario: A HID-Fi of another home is moved only after a yes, and one that is too old says so
    When the app shows "mini-hidfi-elsewhere"
    Then the Mini "Choose a HID-Fi for your Minis" shows "needs an update before it can work with Minis"
    When I click "Move to my home: HID-Fi 0A0BB8"
    Then a dialog asks "Move HID-Fi 0A0BB8 to your home?" naming "stop working with it"
    And the app is asked nothing about a Mini
    When I answer "Move it"
    Then the app is asked about a Mini {"op": "join", "mac": "DCB4D90A0BB8", "yes": true}

  Scenario: No HID-Fi in reach: the window says what to do
    When the app shows "mini-no-hidfi-yet"
    Then the Mini "Choose a HID-Fi for your Minis" shows "Plug a HID-Fi in, or pair one with this computer"

  Scenario: A second HID-Fi is offered last, and not twice while it joins
    When the app shows "minis-second-hidfi"
    Then the Mini "Add another HID-Fi" shows "Setting up…"
    And the button for the second HID-Fi cannot be clicked

  Scenario: A HID-Fi that was reset is offered first, by its own words, and the way back is one click
    When the app shows "minis-hidfi-forgot"
    Then the first Mini card is "HID-Fi 0A0BB8 has forgotten your home"
    And the Mini "HID-Fi 0A0BB8 has forgotten your home" shows "your Minis, their names and buttons stay as they are"
    And the window does not read "Add another HID-Fi"
    And the window does not read "Your HID-Fi does not have the latest changes yet"
    When I click "Connect again: HID-Fi 0A0BB8" on the Mini "HID-Fi 0A0BB8 has forgotten your home"
    Then the app is asked about a Mini {"op": "join", "mac": "DCB4D90A0BB8", "yes": false}

  Scenario: A HID-Fi that is off does not know the latest changes, and the window says so
    When the app shows "minis-not-told-yet"
    Then the window reads "Your HID-Fi does not have the latest changes yet"
    When the app shows "minis-many"
    Then the window does not read "Your HID-Fi does not have the latest changes yet"

  Scenario: Whether this computer may be controlled by voice is a switch, and says what that means
    When the app shows "minis-not-told-yet"
    Then the switch "Control this computer by voice" is off
    And the window reads "Now your Minis only work your home."
    When I click the switch "Control this computer by voice"
    Then the app is asked about a Mini {"op": "tasks", "on": true}
    When the app shows "minis-second-hidfi"
    Then the switch "Control this computer by voice" is on
    And the window reads "Before anything is changed, the dashboard asks you."
    When the app shows "minis-many"
    Then the window does not read "Control this computer by voice"

  Scenario: A Mini was asked for something on this computer, which is not allowed yet: the window says so and offers it
    When the app shows "minis-last-request"
    Then the window reads "“Hall” was asked for something on this computer"
    And the window reads "nothing was done"
    And the Mini "Hall" shows "In reach of HID-Fi 0A0BB8"
    And the Mini "Kitchen" shows "did not understand"
    When I click "Allow it"
    Then the app is asked about a Mini {"op": "tasks", "on": true}
    When the app shows "minis-there-or-not"
    Then the window does not read "was asked for something on this computer"

  Scenario: The time of the last request is written with one clock, however many Minis there are
    Given the window counts the clocks it makes
    When the app shows "looking"
    And the app shows "minis-last-request" 5 times with new round trips
    Then it has made 1 clock and the times are right

  Scenario: Before a Mini is set up it is said which HID-Fi it will work with
    When the app shows "mini-new"
    And I click "Set it up"
    Then the window reads "It connects to"

  Scenario: Not now is an answer, too
    When the app shows "minis-last-request"
    And I click "Not now"
    Then the app is asked about a Mini {"op": "tasks", "on": false}

  Scenario: Is each Mini there, and whose microphone is on; what may need me comes first
    When the app shows "minis-there-or-not"
    Then the Minis stand in the order "Garden, Attic, Hall, Kitchen, Buttons"
    And the Mini "Garden" shows "Out of reach for 3 hours"
    And the Mini "Garden" shows "Does it have power"
    And the Mini "Garden" has no button "Mute"
    And the Mini "Attic" shows "Quiet for less than a minute"
    And the Mini "Attic" has no button "Mute"
    And the Mini "Hall" shows "In reach"
    And the Mini "Hall" shows "Microphone on"
    And the Mini "Kitchen" shows "Microphone muted"
    And the Mini "Buttons" has no button "Mute"

  Scenario: A microphone is muted and lets itself be heard again only by a click
    When the app shows "minis-there-or-not"
    And I click "Mute" on the Mini "Hall"
    Then the app is asked about a Mini {"op": "mic", "node": 1, "on": false}

  Scenario: A muted Mini listens again
    When the app shows "minis-there-or-not"
    And I click "Let it listen" on the Mini "Kitchen"
    Then the app is asked about a Mini {"op": "mic", "node": 2, "on": true}

  Scenario: A new chip becomes a Mini after a yes, and says how far it is
    When the app shows "minis-new-chips"
    Then the window reads "Writing its program, 42 %. Leave it plugged in."
    And the window reads "This is an ESP32-S3, a HID-Fi's chip."
    When I click the first "Make it a Mini"
    Then a dialog asks "Make this board a Mini?" naming "Everything on it is erased"
    And the app is asked nothing about a Mini
    When I answer "Make it a Mini"
    Then the app is asked about a Mini {"op": "make", "mac": "0A0B0C000021", "keep": false}

  Scenario: A board that is something else is not offered again
    When the app shows "minis-new-chips"
    And I click the first "Not this one"
    Then the app is asked about a Mini {"op": "not_this", "mac": "0A0B0C000021"}

  Scenario: A plugged-in Mini with an older program can be updated, and keeps its home
    When the app shows "minis-new-chips"
    And I click "Update to 0.2" on the Mini "Hall"
    Then the app is asked about a Mini {"op": "make", "mac": "0A0B0C000011", "keep": true}

  Scenario: All Minis get the new program over the air, and the window says how far it is
    When the app shows "minis-old"
    Then the window reads "3 Minis have an older program"
    And the window reads "New in 0.2: It hears better in a loud room."
    When I click "Update them to 0.2"
    Then the app is asked about a Mini {"op": "update_all", "on": true}
    When the app shows "minis-update-coming"
    Then the window reads "Bringing version 0.2 to your HID-Fi, 40 %"
    And the window reads "This computer has to stay on until it is there."
    When the app shows "minis-update-one-back"
    Then the window reads "Updating your Minis: 1 of 3"
    And the window reads "Kitchen has tried it and gone back to the old program, which works as before."
    And the first Mini is "Kitchen"
    And the window reads "Its update did not work"
    When the app shows "minis-update-done"
    Then the window reads "All your Minis have version 0.2"

  Scenario: An update of the Minis can be stopped
    When the app shows "minis-update-coming"
    And I click "Stop"
    Then the app is asked about a Mini {"op": "update_all", "on": false}

  Scenario: The home is saved for another computer, with a code that is shown once
    When the app shows "minis-home-here"
    And I open "Move or protect your home"
    And I click "Use your home on another computer"
    Then the app is sent "mini:{"op":"save_home"}"
    When the app shows "minis-home-saved"
    Then the window reads "7K2M-X4QR-0ABC-DEFG-HJKM"
    And the window reads "the file alone opens nothing"
    When I click "I have it"
    Then the app is sent "mini:{"op":"hide_code"}"

  Scenario: A HID-Fi has Minis that this computer does not know: their home is opened here
    When the app shows "minis-home-elsewhere"
    Then the window reads "HID-Fi 0A0BB8 has Minis"
    And the window reads "This code does not belong to this file. Look at both again."
    When I click "Open it here"
    Then the window reads "Choose the file first."
    And the app is asked nothing about a Mini
    When I choose a saved home and the code "7k2m x4qr"
    And I click "Open it here"
    Then the app is given the saved home with the code "7k2m x4qr", and it replaces nothing

  Scenario: Another home here takes the place of this one only after a yes
    When the app shows "minis-home-here"
    And I open "Move or protect your home"
    And I click "Open another home here"
    And I choose a saved home and the code "7K2M"
    And I click "Open it here"
    And the file has been read
    Then a dialog asks "Open another home here?" naming "takes its place"
    And the app is asked nothing about a Mini
    When I answer "Open it"
    Then the app is given the saved home with the code "7K2M", and it replaces the one here

  Scenario: Forty-seven Minis: what needs me is first, and the rest is found by typing
    When the app shows "minis-47"
    Then the first Mini is "Mini 30"
    When I look for the Mini "kitchen 8"
    Then the Minis shown are "Mini 8"
    When I look for the Mini "reading"
    Then the Minis shown are "Mini 20"
    When I look for the Mini "muted"
    Then the Minis shown are "Mini 8"
    When I look for the Mini "castle"
    Then the window reads "No Mini matches"
    When I press "Escape"
    Then 47 Minis are shown
    And the window is not closed

  Scenario: Forty-seven Minis draw and update quickly
    When the app shows "minis-47"
    Then drawing took under 200 ms

  Scenario: A few Minis need no search
    When the app shows "minis-many"
    Then there is no search for Minis

  Scenario: A HID-Fi was stolen: new keys only after a yes, and what follows is said
    When the app shows "minis-home-here"
    And I open "Move or protect your home"
    And I click "A HID-Fi was lost or stolen"
    Then a dialog asks "Give your home new keys?" naming "plug each Mini into this computer once"
    And the app is asked nothing about a Mini
    When I answer "New keys"
    Then the app is sent "mini:{"op":"renew_home","yes":true}"

  Scenario: A Mini with the key from before is plugged in: one click, and its name is there already
    When the app shows "minis-new-keys"
    Then the Minis shown are "Kitchen Mini: its new key, Hall Mini"
    And the window reads "still has the one from before. Plug it into this computer once."
    When I click "Give it its new key"
    Then the app is sent "mini:{"op":"setup","mac":"0A0B0C000012","name":"Kitchen Mini","room":"Kitchen","yes":true}"
