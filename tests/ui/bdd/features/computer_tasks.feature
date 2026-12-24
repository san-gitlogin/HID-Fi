Feature: Computer tasks - the computer's terminal from the phone (D-24, D-31, docs/TERMINAL_TASKS.md)
  The board opens a terminal on the computer, types one command and brings back what it printed - or a paired
  HID-Fi Companion runs it hidden. Everyday tasks are exact commands per OS; nothing needs an AI. A task is a row
  that says what it does; tapping it opens a sheet with Run, and the result shows there. Every way it can go wrong
  says what to do.

  Background:
    Given the board's agent link is on

  # ---- the everyday path --------------------------------------------------------------------------

  Scenario: Disk space on a Mac: the command is shown first, the output and the result come back
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I tap the task "Disk space"
    And I run it
    Then the board receives {"cmd": "term_run", "line": "df -h /", "title": "Disk space", "os": "mac"}
    And the task banner reads "Disk space"
    When the computer prints "/dev/disk3s1s1  460Gi  210Gi  250Gi  46%  /"
    And the computer finishes with code 0
    Then "#taskLines" contains "460Gi"
    And "#taskState" reads "Done"
    And the task banner is hidden

  Scenario Outline: Each computer gets its own command for the same task
    Given the board is plugged into a <os> computer
    And the dashboard is open
    When I open the "AI" tab
    And I tap the task "<task>"
    And I run it
    Then the board receives a term_run whose line starts with "<start>"

    Examples:
      | os      | task                    | start                  |
      | Mac     | What is slowing it down | ps -Aceo               |
      | Windows | What is slowing it down | Get-Process            |
      | Linux   | What is slowing it down | ps -eo                 |
      | Windows | My IP address           | Get-NetIPAddress       |
      | Linux   | Biggest downloads       | du -sh ~/Downloads     |

  Scenario: A task that needs a name asks for it, and the name goes into the command
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I tap the task "Find a file"
    And I type "tax return 2025" into "#taskArg"
    And I run it
    Then the board receives {"cmd": "term_run", "line": "mdfind -name 'tax return 2025' 2>/dev/null | head -20 | grep . || echo 'No file named like tax return 2025'", "title": "Find a file: tax return 2025"}

  Scenario: Your own command, typed
    Given the board is plugged into a Linux computer
    And the dashboard is open
    When I open the "AI" tab
    And I open "Run your own command"
    And I type "uname -a" into "#taskLine"
    And I tap the "#btnTaskLine" control
    And I run it
    Then the board receives {"cmd": "term_run", "line": "uname -a", "os": "linux"}

  # ---- what is refused before anything is typed -----------------------------------------------------

  Scenario: Tapping a task only shows it - closing the sheet sends nothing
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I tap the task "Disk space"
    Then the sheet says "Free space on the main disk"
    And the sheet says "Runs on the Mac"
    When I close the sheet
    Then the board does not receive "term_run"

  Scenario: A name that could become a second command is refused on the phone
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I tap the task "Quit an app"
    And I type "Safari'; rm -rf ~" into "#taskArg"
    And I run it
    Then I see the message "Letters, numbers, spaces, dots, dashes and underscores only"
    And the board does not receive "term_run"

  Scenario: Emptying the trash asks twice: the first Run only arms it
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I tap the task "Empty the trash"
    Then the sheet says "Deletes everything in the trash"
    When I tap the "#btnTaskGo" control
    Then "#btnTaskGo" reads "Tap again to run it"
    And the board does not receive "term_run"
    When I tap the "#btnTaskGo" control
    Then the board receives a term_run whose line starts with "osascript"

  Scenario: Empty command
    Given the dashboard is open
    When I open the "AI" tab
    And I open "Run your own command"
    And I tap the "#btnTaskLine" control
    Then I see the message "Type a command"
    And the board does not receive "term_run"

  # ---- what the board refuses, said so the person knows what to do ------------------------------------

  Scenario: With the agent link off, it says to switch it on
    Given the board's agent link is off
    And the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I tap the task "Disk space"
    And I run it
    Then "#taskWhy" contains "Switch on Settings > AI agent link"
    And the task banner is hidden

  Scenario: When the board does not know the computer, it says where to choose it
    Given the board cannot tell which computer it is plugged into
    And the dashboard is open
    When I open the "AI" tab
    And I tap the task "Disk space"
    And I run it
    Then "#taskWhy" contains "Choose it in Settings > Computer"

  Scenario: One task at a time
    Given the board is plugged into a Mac computer
    And another phone is running the task "Backup check"
    And the dashboard is open
    When I open the "AI" tab
    Then the task banner reads "Backup check"
    When I tap the task "Disk space"
    And I run it
    Then "#taskWhy" contains "Another task is still running"

  # ---- what comes back when it goes wrong -----------------------------------------------------------

  Scenario: A failing command shows its code and the last thing the computer said
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I tap the task "Quit an app"
    And I type "Photoshop" into "#taskArg"
    And I run it
    And the computer prints "29:41: execution error: Can't get application \"Photoshop\". (-1728)"
    And the computer finishes with code 1
    Then "#taskState" reads "Failed (code 1)"
    And "#taskWhy" contains "Can't get application"

  Scenario: Nothing comes back at all
    Given the board is plugged into a Windows computer
    And the dashboard is open
    When I open the "AI" tab
    And I tap the task "Disk space"
    And I run it
    And nothing comes back from the computer
    Then "#taskState" reads "No result"
    And "#taskWhy" contains "locked or asleep"
    And the task banner is hidden

  Scenario: It starts but never ends - waiting for a password, say
    Given the board is plugged into a Linux computer
    And the dashboard is open
    When I open the "AI" tab
    And I open "Run your own command"
    And I type "sudo apt update" into "#taskLine"
    And I tap the "#btnTaskLine" control
    Then the sheet says "This command changes or deletes things"
    When I run it
    And I run it
    And the computer prints "[sudo] password for sam:"
    And nothing more comes back from the computer
    Then "#taskState" reads "Still running"
    And "#taskWhy" contains "password"

  Scenario: Stop types Ctrl+C and says so
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I tap the task "Disk space"
    And I run it
    And I tap the "#btnTaskStop" control
    Then the board receives {"cmd": "term_stop"}
    And "#taskState" reads "Stopped"
    And the task banner is hidden

  Scenario: Every phone sees a task running, and any of them can stop it
    Given the board is plugged into a Mac computer
    And another phone is running the task "Backup check"
    And the dashboard is open
    When I tap the "#btnTaskBannerStop" control
    Then the board receives {"cmd": "term_stop"}
    And the task banner is hidden

  Scenario: A command that printed nothing and succeeded says so
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I tap the task "Lock the computer"
    And I run it
    And the computer finishes with code 0
    Then "#taskState" reads "Done"
    And "#taskWhy" contains "printed nothing"

  Scenario: Any letters can be in a command - the board types it safely encoded
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I open "Run your own command"
    And I type "echo café" into "#taskLine"
    And I tap the "#btnTaskLine" control
    And I run it
    Then the board receives {"cmd": "term_run", "line": "echo café"}

  Scenario: Typing that arrived changed never runs - the board retypes it slowly
    Given the board is plugged into a Windows computer
    And the dashboard is open
    When I open the "AI" tab
    And I tap the task "Disk space"
    And I run it
    And the computer says the typing arrived changed
    Then "#taskState" reads "Typing it again, more slowly..."
    And "#taskWhy" contains "nothing ran"
    And the task banner reads "Disk space"

  Scenario: Changed twice: it is not run, and says why
    Given the board is plugged into a Windows computer
    And the dashboard is open
    When I open the "AI" tab
    And I tap the task "Disk space"
    And I run it
    And the computer says the typing arrived changed
    And the computer says the typing arrived changed again
    Then "#taskState" reads "Not run"
    And "#taskWhy" contains "arrived changed twice"
    And the task banner is hidden

  Scenario: A board key is pressed at once - no terminal, nothing to confirm
    Given the dashboard is open
    When I open the "AI" tab
    And I tap the task "Volume up"
    Then the board receives {"cmd": "media", "key": "volume_up"}
    And I see the message "Volume up"
    And the board does not receive "term_run"

  Scenario: A board key the board refuses says so
    Given the dashboard is open
    And the board will refuse the next "media" with "No sound control here"
    When I open the "AI" tab
    And I tap the task "Mute"
    Then I see the message "No sound control here"


  # ---- D-31: the card, the sheet and the live panel -----------------------------------------------------

  Scenario: One kind of task at a time, chosen with tabs, and the choice is remembered
    Given the dashboard is open
    When I open the "AI" tab
    Then the task list shows "My IP address"
    And the task list does not show "Disk space"
    When I tap the task tab "Storage"
    Then the task list shows "Disk space"
    And the task tab "Storage" is selected
    When I reload the dashboard
    And I open the "AI" tab
    Then the task tab "Storage" is selected

  Scenario: The arrow keys move between the task tabs
    Given the dashboard is open
    When I open the "AI" tab
    And I focus the task tab "Network"
    And I press the "ArrowRight" key
    Then the task tab "System" is selected
    And the task list shows "Memory in use"

  Scenario: Searching finds tasks in every group, and offers Claude as well
    Given the dashboard is open
    When I open the "AI" tab
    And I type "memory" into "#taskAsk"
    Then the task list shows "Memory in use"
    And the task list shows "What uses the most memory"
    And the task list does not show "My IP address"
    And "#btnTaskAsk" contains "Or ask Claude"

  Scenario: Nothing matches: asking Claude is the way, and says so
    Given the dashboard is open
    When I open the "AI" tab
    And I type "rename my photos by date" into "#taskAsk"
    Then "#taskNone" is shown
    And "#btnTaskAsk" contains "Ask Claude: "
    And "#btnTaskAsk" contains "rename my photos by date"

  Scenario: The sheet says how it will run and how long typing takes, and shows the exact command
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I tap the task "My IP address"
    Then the sheet says "The board opens a terminal and types it - about"
    When I open "Show the exact command"
    Then the sheet says "ipconfig getifaddr en0"

  Scenario: With the Companion on the computer, the sheet says it runs hidden
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running with Claude answering "{}"
    When I open the "AI" tab
    And I tap the task "My IP address"
    Then the sheet says "through HID-Fi Companion on Studio - hidden, no window"

  Scenario: With the Companion on the computer, a task runs hidden - nothing typed, the result comes back
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running with Claude answering "{}"
    And the Companion on "Studio" runs commands and prints "192.168.0.103"
    When I open the "AI" tab
    And I tap the task "My IP address"
    And I run it
    Then the Companion on "Studio" ran "ipconfig getifaddr en0 || ipconfig getifaddr en1"
    And "#taskLines" contains "192.168.0.103"
    And "#taskState" reads "Done"
    And "#taskWhy" contains "Ran hidden on the computer"
    And the board does not receive "term_run"
    And "#termLog" contains "192.168.0.103"
    And "#termMode" eventually contains "Runs hidden through HID-Fi Companion"

  Scenario: When the Companion cannot run it, the board types it instead
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running with Claude answering "{}"
    And the Companion on "Studio" refuses to run commands
    When I open the "AI" tab
    And I tap the task "My IP address"
    And I run it
    Then the board receives {"cmd": "term_run", "line": "ipconfig getifaddr en0 || ipconfig getifaddr en1"}

  Scenario: While it runs the sheet shows the steps; a short answer shows large; Copy and Run again
    Given the board is plugged into a Mac computer
    And the computer takes the typing slowly
    And the dashboard is open
    When I open the "AI" tab
    And I tap the task "My IP address"
    And I run it
    Then the task step "Typing" is current
    And the typing progress shows
    When the typing has arrived
    Then the task step "Running" is current
    When the computer prints "192.168.0.103"
    And the computer finishes with code 0
    Then "#taskState" reads "Done"
    And the answer shows large
    When I tap the "#btnTaskCopy" control
    Then I see the message "Copied"
    When I tap the "#btnTaskAgain" control
    Then the board receives a 2nd term_run

  Scenario: Closing the sheet while it runs: the result keeps coming in the card, and can be cleared
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I tap the task "Disk space"
    And I run it
    And I close the sheet
    And the computer prints "/dev/disk3s1s1  460Gi  210Gi  250Gi  46%  /"
    And the computer finishes with code 0
    Then the task's result shows in the card
    And "#taskLines" contains "460Gi"
    When I tap the "#btnTaskClear" control
    Then "#taskOut" is hidden

  Scenario: Escape closes a task's sheet, and nothing runs
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I tap the task "Restart"
    And I press the "Escape" key
    Then the sheet is closed
    And the board does not receive "term_run"

  Scenario: Every task is a big target with a name a screen reader can say
    Given the dashboard is open
    When I open the "AI" tab
    Then every task row is at least 44 px tall and says its name and what it does

  Scenario: Closing a task's sheet puts the keyboard focus back on its row
    Given the dashboard is open
    When I open the "AI" tab
    And I tap the task "My public IP"
    And I press the "Escape" key
    Then the keyboard focus is on the task "My public IP"

  Scenario: A hidden run that fails says what the computer said
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running with Claude answering "{}"
    And the Companion on "Studio" runs commands and fails with code 1 saying "no such service"
    When I open the "AI" tab
    And I tap the task "My IP address"
    And I run it
    Then "#taskState" reads "Failed (code 1)"
    And "#taskWhy" contains "no such service"

  Scenario: The Companion's connection drops while it runs: no result, and it says so
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running with Claude answering "{}"
    And the Companion on "Studio" loses the connection while it runs
    When I open the "AI" tab
    And I tap the task "My IP address"
    And I run it
    Then "#taskState" reads "No result"
    And "#taskWhy" contains "connection to the HID-Fi Companion dropped"
    And the board does not receive "term_run"

  Scenario: A hidden run that never finishes says it may be waiting for something
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running with Claude answering "{}"
    And the Companion on "Studio" runs commands that never finish
    When I open the "AI" tab
    And I tap the task "My IP address"
    And I run it
    Then "#taskState" reads "Still running"
    And "#taskWhy" contains "password or a question"

  Scenario: Run again on a task that asks twice opens its sheet again rather than running it
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I tap the task "Put it to sleep"
    And I run it
    And I run it
    And the computer finishes with code 0
    And I tap the "#btnTaskAgain" control
    Then the sheet says "You will be asked twice"
    And the board receives a 1st term_run only

  Scenario: Home and End jump to the first and last kind of task
    Given the dashboard is open
    When I open the "AI" tab
    And I focus the task tab "System"
    And I press the "End" key
    Then the task tab "Board keys" is selected
    When I press the "Home" key
    Then the task tab "Network" is selected
    When I press the "ArrowLeft" key
    Then the task tab "Board keys" is selected

  # ---- D-35: Wake-on-LAN from the board ----------------------------------------------------------

  Scenario: A paired computer the board has seen on its network can be woken over WiFi
    Given the board is plugged into a Mac computer
    And the board is on the home network at "192.168.1.11"
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running with Claude answering "{}"
    When I open the "Session" tab
    And I tap "Wake Studio over WiFi"
    Then I see the message "Wake sent to Studio"
    And the board sent a wake packet to "Studio"

  Scenario: With no computer learned yet, the Power tab explains Wake over WiFi instead of offering it
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "Session" tab
    Then "#wolRow" is hidden

  # ---- D-36: voice, recorded on a secure page the Companion serves ------------------------------

  Scenario: The mic opens the Companion's voice page with a board ticket, and what was said becomes the search
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running with Claude answering "{}"
    When I open the "AI" tab
    And I tap the voice button
    Then a voice window opens at the Companion's secure address with a ticket
    And the board was asked for a voice ticket, never a screen one
    When the voice page says "show me my IP address"
    Then "#taskAsk" holds "show me my IP address"
    And the task "My IP address" is listed

  Scenario: Text from any other page is never taken for voice
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running with Claude answering "{}"
    When I open the "AI" tab
    And I tap the voice button
    And another site posts "rm -rf ~" as voice
    Then the search box is empty

  Scenario: Without HID-Fi Companion on the computer, the mic says what voice needs
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I tap the "#btnVoice" control
    Then I see the message "Voice needs HID-Fi Companion"

  Scenario: Search understands a whole sentence, as people say it
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I type "how much space is left on my disk" into "#taskAsk"
    Then the task "Disk space" is listed
    When I type "can you lock the screen please" into "#taskAsk"
    Then the task "Lock the computer" is listed

  Scenario: Back from voice by itself: the dashboard closes the voice tab and shows what was said
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running with Claude answering "{}"
    When I open the "AI" tab
    And I tap the voice button
    And the voice page says "lock the computer" and goes back
    Then the voice tab is closed
    And the task "Lock the computer" is listed

  Scenario: When the browser blocks the voice tab, one more tap opens it
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running with Claude answering "{}"
    And the browser blocks tabs a page opens by itself
    When I open the "AI" tab
    And I tap the voice button with the tab blocked
    Then the sheet says "choose Advanced, then Proceed"
    When I tap "Open voice" and the voice tab opens
    Then a voice window opens at the Companion's secure address with a ticket

  Scenario: The certificate hint uses the phone's own words (Safari on an iPhone, Chrome elsewhere)
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    When the voice tab is blocked on an iPhone
    Then the sheet says "tap Show Details, then visit this website"

  Scenario: A Companion from before voice: the mic says to update it, and never opens a page that cannot connect
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running a Companion from before voice
    When I open the "AI" tab
    And I tap the voice button expecting no voice tab
    Then the sheet says "does not have it yet"
    And the sheet says "Check for updates"

  Scenario: The voice page asks for a fresh ticket: the dashboard sends one to that page only
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running with Claude answering "{}"
    When I open the "AI" tab
    And I tap the voice button
    And the voice page asks for a fresh ticket
    Then the dashboard sent a fresh ticket to the voice page only
    When another page asks for a fresh ticket
    Then the dashboard sent nothing to it

  # ---- Voice alongside the rest of the dashboard (docs/TEST_PLAN_VOICE.md, section E) ----

  Scenario: E1 - Voice finds the task and nothing runs until it is tapped
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running with Claude answering "{}"
    When I open the "AI" tab
    And I tap the voice button
    And the voice page says "lock the computer"
    Then the task "Lock the computer" is listed
    And the board does not receive "term_run"

  Scenario: E2 - A dangerous task found by voice still asks twice
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running with Claude answering "{}"
    When I open the "AI" tab
    And I tap the voice button
    And the voice page says "empty the trash"
    And I tap the task "Empty the trash"
    Then the sheet says "Deletes everything in the trash"
    When I tap the "#btnTaskGo" control
    Then "#btnTaskGo" reads "Tap again to run it"
    And the board does not receive "term_run"

  Scenario: E3 - Nothing matches what was said: asking the AI is offered, never sent by itself
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running with Claude answering "{}"
    When I open the "AI" tab
    And I tap the voice button
    And the voice page says "rename my photos by date"
    Then "#taskNone" is shown
    And "#btnTaskAsk" contains "rename my photos by date"
    And the Companion on "Studio" was not asked anything

  Scenario: E4 - What was said is shown as text, never as page markup
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running with Claude answering "{}"
    When I open the "AI" tab
    And I tap the voice button
    And the voice page says "<img src=x onerror=window.__pwned=1> lock"
    Then "#taskAsk" holds "<img src=x onerror=window.__pwned=1> lock"
    And no markup from the voice text ran

  Scenario: E5 - Words arriving while another tab is open bring the AI tab forward
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running with Claude answering "{}"
    When I open the "AI" tab
    And I tap the voice button
    And I open the "Screen" tab
    And the voice page says "show me my IP address"
    Then the "AI" tab is shown
    And the task "My IP address" is listed

  Scenario: E6 - Two computers, only one has voice: that one is used
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Old" is paired and running a Companion from before voice
    And a computer "Studio" is paired and running with Claude answering "{}"
    When I open the "AI" tab
    And I tap the voice button
    Then a voice window opens at the Companion's secure address with a ticket
    And voice is on "Studio"

  Scenario: E7 - Signed out: a closed PIN prompt comes back for the next tap, and the mic never blames the Companion
    # Found by these tests, 2026-12-17: closing the PIN prompt left it "open" inside the page, so nothing that
    # needed the PIN ever asked again until a reload.
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open
    When I close the sheet
    Then the sheet is closed
    When I open the "AI" tab
    Then the sheet says "Enter its 4 digit PIN"
    When I close the sheet
    And the mic is tapped while signed out
    Then the sheet says "Enter its 4 digit PIN"
    And I do not see the message "Voice needs HID-Fi Companion running"

  Scenario: E8 - No Companion running: says so and opens nothing
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    When I open the "AI" tab
    And I tap the voice button expecting no voice tab
    Then I see the message "Voice needs HID-Fi Companion running on the computer this board is plugged into"

  # ---- Voice from any tab (the top bar's mic): the person stays where they are ----

  Scenario: S8 - The top bar's mic shows only when a computer with voice is online
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running with Claude answering "{}"
    When the dashboard checks for voice
    Then the top bar's mic is shown

  Scenario: S8b - No computer with voice: no mic in the top bar
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Old" is paired and running a Companion from before voice
    When the dashboard checks for voice
    Then the top bar's mic is hidden

  Scenario: B2b - Voice from the Screen tab: the words come back to the Screen tab, with what matched, nothing run
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running with Claude answering "{}"
    When I open the "Screen" tab
    And I tap the top bar's mic
    And the voice page says "show me my IP address"
    Then the "Screen" tab is shown
    And the sheet says "show me my IP address"
    And the sheet says "My IP address"
    And the board does not receive "term_run"
    When I tap the "#voiceHits .taskrow:first-child" control
    Then the sheet says "Runs on the"

  Scenario: D4d - Voice while something runs on the computer: says so, with the way to stop it
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running with Claude answering "{}"
    And something is running on the computer
    When I open the "Media" tab
    And I tap the top bar's mic
    And the voice page says "empty the trash"
    Then the sheet says "Something is running on the computer"
    And "#btnTaskBannerStop" is shown

  Scenario: S7 - Two quick taps on the mic: one voice tab, one ticket
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running with Claude answering "{}"
    When I open the "AI" tab
    And I tap the voice button twice quickly
    Then the board was asked for one voice ticket

  Scenario: B3b - The dashboard tab was gone: the voice page opens it with the words already in
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is opened at "#voice=what%20is%20my%20ip%20address"
    Then the "AI" tab is shown
    And "#taskAsk" holds "what is my ip address"
    And the board does not receive "term_run"

  Scenario: Words arriving while another card is open never replace it
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running with Claude answering "{}"
    When I open the "Media" tab
    And I tap the top bar's mic
    And I tap the "#btnQuickNew" control
    And the voice page says "show me my IP address"
    Then the sheet does not say "You said"
    And I see the message "Heard: show me my IP address"
    And "#taskAsk" holds "show me my IP address"

  Scenario: From the "You said" card: open it in the AI tab
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running with Claude answering "{}"
    When I open the "Media" tab
    And I tap the top bar's mic
    And the voice page says "show me my IP address"
    And I tap the "#voiceToAi" control
    Then the "AI" tab is shown
    And the sheet is closed
    And "#taskAsk" holds "show me my IP address"

  Scenario: From the "You said" card: ask the AI - only when tapped
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running with Claude answering "{}"
    When I open the "Media" tab
    And I tap the top bar's mic
    And the voice page says "rename my photos by date"
    Then the Companion on "Studio" was not asked anything
    When I tap the "#voiceAsk" control
    Then the "AI" tab is shown
    And the Companion on "Studio" was asked "rename my photos by date"

  Scenario: The "update the Companion" card closes with OK
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running a Companion from before voice
    When I open the "AI" tab
    And I tap the voice button expecting no voice tab
    And I tap the "#voiceOk" control
    Then the sheet is closed

  Scenario: Claude asks something back: the person answers right there and the conversation goes on
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running with Claude answering "{\"question\":\"Which folder should I clean?\"}"
    When I open the "AI" tab
    And I type "clean up my old files" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    Then "#askWhy" contains "asks: Which folder should I clean?"
    And "#askReplyRow" is shown
    When I type "Downloads" into "#askReply"
    And I tap the "#btnAskReply" control
    Then the Companion on "Studio" was asked "the person answered: Downloads"
    And the Companion on "Studio" was asked "Which folder should I clean?"

  Scenario: The voice page's Dashboard button: the dashboard closes the voice tab it opened
    # Safari will not let a tab close itself, nor switch tabs by name (owner's iPhone 18.7)
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running with Claude answering "{}"
    When I open the "AI" tab
    And I tap the voice button
    And the voice page asks to go back to the dashboard
    Then the voice tab is closed

  Scenario: The board does not start a task - what it said is shown
    Given the board is plugged into a Mac computer
    And the dashboard is open
    And the board will refuse the next "term_run" with "The keyboard is not ready"
    When I open the "AI" tab
    And I tap the task "Empty the trash"
    And I tap the "#btnTaskGo" control
    And I tap the "#btnTaskGo" control
    Then I see the message "The keyboard is not ready"

  Scenario: The second tap for a dangerous task comes too late - it has to be asked for again
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I tap the task "Empty the trash"
    And I tap the "#btnTaskGo" control
    Then "#btnTaskGo" reads "Tap again to run it"
    When I leave it for longer than it stays ready
    Then "#btnTaskGo" reads "Run on the Mac"
    When I tap the "#btnTaskGo" control
    Then "#btnTaskGo" reads "Tap again to run it"
    And the board does not receive "term_run"
