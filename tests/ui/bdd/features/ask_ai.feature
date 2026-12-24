Feature: Ask in your own words - Claude on the person's own computer, with their own subscription (D-27)
  The board types `claude -p` (Claude Code) into a terminal task with the request; Claude answers with ONE
  command, which comes back down the USB cable. It is shown with a reason and runs only when the person says
  so; Continue gives Claude the result. No API key, no AI on the board, no internet needed on the phone.

  Background:
    Given the board's agent link is on

  Scenario: A request becomes a command, shown first, and runs when asked
    Given the board is plugged into a Mac computer
    And the dashboard is open
    And I will answer "yes" to the next question
    When I open the "AI" tab
    And I type "what is eating my downloads folder" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    Then the board receives a term_run titled "Asking Claude" whose line contains "| claude -p --model sonnet --tools="
    And the board receives a term_run titled "Asking Claude" whose line contains "Request: what is eating my downloads folder"
    When the computer prints "{\"command\":\"du -sh ~/Downloads/* | sort -rh | head -5\",\"explain\":\"Lists the five biggest things in Downloads.\",\"danger\":false}"
    And the computer finishes with code 0
    Then "#askCmd" reads "du -sh ~/Downloads/* | sort -rh | head -5"
    And "#askWhy" contains "five biggest things"
    When I tap the "#btnAskRun" control
    Then the board receives {"cmd": "term_run", "line": "du -sh ~/Downloads/* | sort -rh | head -5"}

  Scenario: Claude reads each result and takes the next step by itself, until the job is done
    Given the board is plugged into a Mac computer
    And the dashboard is open
    And I will answer "yes" to the next question
    When I open the "AI" tab
    And I type "how much space is left" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    And the computer prints "{\"command\":\"df -h /\",\"explain\":\"Shows free space.\",\"danger\":false}"
    And the computer finishes with code 0
    And I tap the "#btnAskRun" control
    And the computer prints "/dev/disk3s1s1  460Gi  210Gi  250Gi  46%  /"
    And the computer finishes with code 0
    Then the board receives a term_run titled "Asking Claude" whose line contains "Step 1: df -h / -> exit 0: /dev/disk3s1s1 460Gi"
    When the computer prints "{\"done\":true,\"summary\":\"About 250 GB is free.\"}"
    And the computer finishes with code 0
    Then "#askWhy" contains "Finished. About 250 GB is free."

  Scenario: Claude turns the volume up with the board's own keys
    Given the board is plugged into a Mac computer
    And the dashboard is open
    And I will answer "yes" to the next question
    When I open the "AI" tab
    And I type "make it louder" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    And the computer prints "{\"action\":\"media\",\"key\":\"volume_up\",\"times\":2,\"explain\":\"Two steps louder.\"}"
    And the computer finishes with code 0
    And I tap the "#btnAskRun" control
    Then the board receives {"cmd": "media", "key": "volume_up"} 2 times
    And the board receives a term_run titled "Asking Claude" whose line contains "Step 1: media volume_up x2 -> exit 0"

  Scenario: With read-only steps allowed, Claude goes ahead without asking - but a change still asks
    Given the board is plugged into a Mac computer
    And this phone lets Claude run read-only steps
    And the dashboard is open
    When I open the "AI" tab
    And I type "how much space is left" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    And the computer prints "{\"command\":\"df -h /\",\"explain\":\"Shows free space.\",\"danger\":false}"
    And the computer finishes with code 0
    Then the board receives {"cmd": "term_run", "line": "df -h /"}
    When the computer prints "ok"
    And the computer finishes with code 0
    And the computer prints "{\"command\":\"rm -rf ~/Downloads/old\",\"explain\":\"Removes it.\",\"danger\":true}"
    And the computer finishes with code 0
    Then "#askWhy" contains "changes or deletes things"
    And "#btnAskRun" is shown

  Scenario: Stop ends it - nothing more runs
    Given the board is plugged into a Mac computer
    And this phone lets Claude run read-only steps
    And the dashboard is open
    When I open the "AI" tab
    And I type "check everything" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    And I tap the "#btnAskStop" control
    And the computer prints "{\"command\":\"df -h /\",\"explain\":\"Shows free space.\",\"danger\":false}"
    And the computer finishes with code 0
    Then "#askWhy" contains "Stopped"
    And the board receives no term_run but the asking one

  Scenario: A command that deletes asks twice even when Claude did not say so
    Given the board is plugged into a Mac computer
    And the dashboard is open
    And I will answer "yes" to the next question
    And I will answer "no" to the next question
    When I open the "AI" tab
    And I type "clear out downloads old" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    And the computer prints "{\"command\":\"rm -rf ~/Downloads/old\",\"explain\":\"Removes the old folder.\",\"danger\":false}"
    And the computer finishes with code 0
    Then "#askWhy" contains "changes or deletes things"
    When I tap the "#btnAskRun" control
    Then the board receives no term_run but the asking one

  Scenario: The request is quoted for PowerShell on Windows
    Given the board is plugged into a Windows computer
    And the dashboard is open
    When I open the "AI" tab
    And I type "what's using my memory" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    Then the board receives a term_run titled "Asking Claude" whose line contains "Request: what''s using my memory' | claude -p --model sonnet --tools="
    And the board receives a term_run titled "Asking Claude" whose line contains "PowerShell 5.1"

  Scenario: The request is quoted for zsh on a Mac
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I type "what's using my memory" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    Then the board receives a term_run titled "Asking Claude" whose line contains "what'\''s using my memory"

  # ---- every way it can go wrong ----------------------------------------------------------------

  Scenario: Claude Code is not installed on the computer
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I type "free up space" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    And the computer prints "zsh: command not found: claude"
    And the computer finishes with code 127
    Then "#askWhy" contains "No AI on this computer yet"

  Scenario: Claude Code is not signed in
    Given the board is plugged into a Linux computer
    And the dashboard is open
    When I open the "AI" tab
    And I type "free up space" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    And the computer prints "Invalid API key · Please run /login"
    And the computer finishes with code 1
    Then "#askWhy" contains "not signed in"

  Scenario: The Claude plan's limit is reached
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I type "free up space" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    And the computer prints "Claude usage limit reached|1796926800"
    And the computer finishes with code 1
    Then "#askWhy" contains "limit is reached"

  Scenario: An answer that is not a command
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I type "free up space" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    And the computer prints "Sure! I'd be happy to help with that."
    And the computer finishes with code 0
    Then "#askWhy" contains "was not a command"
    And "#btnAskRun" is hidden

  Scenario: Claude asks a question back
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I type "tidy up that folder" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    And the computer prints "{\"question\":\"Which folder do you mean?\"}"
    And the computer finishes with code 0
    Then "#askWhy" contains "Claude asks: Which folder do you mean?"

  Scenario: Claude does not answer in time
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I type "free up space" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    And nothing comes back from the computer
    Then "#askWhy" contains "did not answer in time"

  Scenario: With the agent link off, asking says how to switch it on
    Given the board's agent link is off
    And the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I type "free up space" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    Then "#askWhy" contains "AI agent link"

  Scenario: Empty request: Enter in an empty box says what to do, and the Ask button waits for words
    Given the dashboard is open
    When I open the "AI" tab
    And I press Enter in "#taskAsk"
    Then I see the message "Type what you want done"
    And "#taskAskRow" is hidden

  # ---- through the HID-Fi Companion: no terminal window, no typing (option B). The Companion needs an access
  # PIN (screen tickets do); without one the request is typed, as above. ----------------------------------

  Scenario: A paired Companion asks Claude itself - nothing is typed
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running with Claude answering "{\"command\":\"df -h /\",\"explain\":\"Shows free space.\",\"danger\":false}"
    When I open the "AI" tab
    And I type "how much space is left" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    Then "#askCmd" reads "df -h /"
    And the Companion on "Studio" was asked "Request: how much space is left"
    And the board receives no term_run but the asking one
    And the board received no "Asking Claude" task

  Scenario: The Companion's computer has no Claude Code
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running with Claude missing
    When I open the "AI" tab
    And I type "free up space" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    Then "#askWhy" contains "No AI on this computer yet"

  Scenario: A Companion on another computer is passed over, and the request is typed instead
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Laptop" is paired and running but the board is not plugged into it
    When I open the "AI" tab
    And I type "free up space" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    Then the board receives a term_run titled "Asking Claude" whose line contains "Request: free up space"

  Scenario: A step Claude proposes runs hidden through the Companion - nothing typed, no window
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running with Claude answering "{\"command\":\"df -h /\",\"explain\":\"Shows free space.\",\"danger\":false}"
    And the Companion on "Studio" runs commands, printing "/dev/disk3s1s1 460Gi 250Gi"
    And I will answer "yes" to the next question
    When I open the "AI" tab
    And I type "how much space is left" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    And I tap the "#btnAskRun" control
    Then the Companion on "Studio" ran "df -h /"
    And the board receives no term_run but the asking one
    And the board received no "Asking Claude" task

  Scenario: When the Companion cannot run the step, the board types it instead
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running with Claude answering "{\"command\":\"df -h /\",\"explain\":\"Shows free space.\",\"danger\":false}"
    And the Companion on "Studio" refuses to run commands
    And I will answer "yes" to the next question
    When I open the "AI" tab
    And I type "how much space is left" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    And I tap the "#btnAskRun" control
    Then the board receives {"cmd": "term_run", "line": "df -h /"}

  Scenario: Letting Claude run read-only steps is a choice the phone remembers, and can take back
    Given the dashboard is open
    When I open the "AI" tab
    And I type "check the disk" into "#taskAsk"
    And I tap the "#tAskAuto" control
    Then I see the message "Claude runs read-only steps without asking"
    And this phone lets Claude run read-only steps from now on
    When I tap the "#tAskAuto" control
    Then I see the message "Claude asks before every step"

  Scenario: After eight steps it stops and asks - Continue goes on
    Given the board is plugged into a Mac computer
    And this phone lets Claude run read-only steps
    And the dashboard is open
    When I open the "AI" tab
    And I type "check everything" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    And Claude proposes read-only steps until the limit
    Then "#askWhy" contains "Stopped after 8 steps"
    When I tap the "#btnAskNext" control
    Then the board receives a 10th term_run

  Scenario: Claude asking for a key the board does not have is refused
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I type "make it rain" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    And the computer prints "{\"action\":\"media\",\"key\":\"self_destruct\"}"
    And the computer finishes with code 0
    Then "#askWhy" contains "a key the board does not have"
    And "#btnAskRun" is hidden

  Scenario: Claude asking for a shortcut the board cannot press is refused
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I type "do the thing" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    And the computer prints "{\"action\":\"press\",\"keys\":\"GUI+; rm -rf ~\"}"
    And the computer finishes with code 0
    Then "#askWhy" contains "a shortcut the board cannot press"

  Scenario Outline: The Companion's Claude could not take the request - why is said, and nothing is typed instead
    Given the board is plugged into a Mac computer
    And the board's access PIN is "4321"
    And the dashboard is open and signed in with "4321"
    And a computer "Studio" is paired and running where Claude says "<error>"
    When I open the "AI" tab
    And I type "free up space" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    Then "#askWhy" contains "<said>"
    And the board received no "Asking Claude" task

    Examples:
      | error    | said                                          |
      | busy     | still answering another question              |
      | too_long | too long - start a new one                    |
