Feature: Computer tasks - the computer's terminal from the phone (D-24, docs/TERMINAL_TASKS.md)
  The board opens a terminal on the computer, types one command and brings back what it printed.
  Everyday tasks are exact commands per OS; nothing needs an AI. Every way it can go wrong says what to do.

  Background:
    Given the board's agent link is on

  # ---- the everyday path --------------------------------------------------------------------------

  Scenario: Disk space on a Mac: the command is shown first, the output and the result come back
    Given the board is plugged into a Mac computer
    And the dashboard is open
    And I will answer "yes" to the next question
    When I open the "Keys" tab
    And I tap the task "Disk space"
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
    And I will answer "yes" to the next question
    When I open the "Keys" tab
    And I tap the task "<task>"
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
    And I will answer "yes" to the next question
    When I open the "Keys" tab
    And I tap the task "Find a file"
    And I type "tax return 2025" into "#taskArg"
    And I tap the "#btnTaskArg" control
    Then the board receives {"cmd": "term_run", "line": "mdfind -name 'tax return 2025' 2>/dev/null | head -20 | grep . || echo 'No file named like tax return 2025'", "title": "Find a file: tax return 2025"}

  Scenario: Your own command, typed
    Given the board is plugged into a Linux computer
    And the dashboard is open
    And I will answer "yes" to the next question
    When I open the "Keys" tab
    And I type "uname -a" into "#taskLine"
    And I tap the "#btnTaskLine" control
    Then the board receives {"cmd": "term_run", "line": "uname -a", "os": "linux"}

  # ---- what is refused before anything is typed -----------------------------------------------------

  Scenario: Answering no to the command sends nothing
    Given the board is plugged into a Mac computer
    And the dashboard is open
    And I will answer "no" to the next question
    When I open the "Keys" tab
    And I tap the task "Disk space"
    Then the board does not receive "term_run"

  Scenario: A name that could become a second command is refused on the phone
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "Keys" tab
    And I tap the task "Quit an app"
    And I type "Safari'; rm -rf ~" into "#taskArg"
    And I tap the "#btnTaskArg" control
    Then I see the message "Letters, numbers, spaces, dots, dashes and underscores only"
    And the board does not receive "term_run"

  Scenario: Emptying the trash asks twice, and a no the second time sends nothing
    Given the board is plugged into a Mac computer
    And the dashboard is open
    And I will answer "yes" to the next question
    And I will answer "no" to the next question
    When I open the "Keys" tab
    And I tap the task "Empty the trash"
    Then the board does not receive "term_run"

  Scenario: Empty command
    Given the dashboard is open
    When I open the "Keys" tab
    And I tap the "#btnTaskLine" control
    Then I see the message "Type a command"
    And the board does not receive "term_run"

  # ---- what the board refuses, said so the person knows what to do ------------------------------------

  Scenario: With the agent link off, it says to switch it on
    Given the board's agent link is off
    And the board is plugged into a Mac computer
    And the dashboard is open
    And I will answer "yes" to the next question
    When I open the "Keys" tab
    And I tap the task "Disk space"
    Then "#taskWhy" contains "Switch on Settings > AI agent link"
    And the task banner is hidden

  Scenario: When the board does not know the computer, it says where to choose it
    Given the board cannot tell which computer it is plugged into
    And the dashboard is open
    And I will answer "yes" to the next question
    When I open the "Keys" tab
    And I tap the task "Disk space"
    Then "#taskWhy" contains "Choose it in Settings > Computer"

  Scenario: One task at a time
    Given the board is plugged into a Mac computer
    And another phone is running the task "Backup check"
    And the dashboard is open
    And I will answer "yes" to the next question
    When I open the "Keys" tab
    Then the task banner reads "Backup check"
    When I tap the task "Disk space"
    Then "#taskWhy" contains "Another task is still running"

  # ---- what comes back when it goes wrong -----------------------------------------------------------

  Scenario: A failing command shows its code and the last thing the computer said
    Given the board is plugged into a Mac computer
    And the dashboard is open
    And I will answer "yes" to the next question
    When I open the "Keys" tab
    And I tap the task "Quit an app"
    And I type "Photoshop" into "#taskArg"
    And I tap the "#btnTaskArg" control
    And the computer prints "29:41: execution error: Can't get application \"Photoshop\". (-1728)"
    And the computer finishes with code 1
    Then "#taskState" reads "Failed (code 1)"
    And "#taskWhy" contains "Can't get application"

  Scenario: Nothing comes back at all
    Given the board is plugged into a Windows computer
    And the dashboard is open
    And I will answer "yes" to the next question
    When I open the "Keys" tab
    And I tap the task "Disk space"
    And nothing comes back from the computer
    Then "#taskState" reads "No result"
    And "#taskWhy" contains "locked or asleep"
    And the task banner is hidden

  Scenario: It starts but never ends - waiting for a password, say
    Given the board is plugged into a Linux computer
    And the dashboard is open
    And I will answer "yes" to the next question
    When I open the "Keys" tab
    And I type "sudo apt update" into "#taskLine"
    And I tap the "#btnTaskLine" control
    And the computer prints "[sudo] password for sam:"
    And nothing more comes back from the computer
    Then "#taskState" reads "Still running"
    And "#taskWhy" contains "password"

  Scenario: Stop types Ctrl+C and says so
    Given the board is plugged into a Mac computer
    And the dashboard is open
    And I will answer "yes" to the next question
    When I open the "Keys" tab
    And I tap the task "Disk space"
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
    And I will answer "yes" to the next question
    When I open the "Keys" tab
    And I tap the task "Lock the computer"
    And the computer finishes with code 0
    Then "#taskState" reads "Done"
    And "#taskWhy" contains "printed nothing"

  Scenario: Any letters can be in a command - the board types it safely encoded
    Given the board is plugged into a Mac computer
    And the dashboard is open
    And I will answer "yes" to the next question
    When I open the "Keys" tab
    And I type "echo café" into "#taskLine"
    And I tap the "#btnTaskLine" control
    Then the board receives {"cmd": "term_run", "line": "echo café"}

  Scenario: Typing that arrived changed never runs - the board retypes it slowly
    Given the board is plugged into a Windows computer
    And the dashboard is open
    And I will answer "yes" to the next question
    When I open the "Keys" tab
    And I tap the task "Disk space"
    And the computer says the typing arrived changed
    Then "#taskState" reads "Typing it again, more slowly..."
    And "#taskWhy" contains "nothing ran"
    And the task banner reads "Disk space"

  Scenario: Changed twice: it is not run, and says why
    Given the board is plugged into a Windows computer
    And the dashboard is open
    And I will answer "yes" to the next question
    When I open the "Keys" tab
    And I tap the task "Disk space"
    And the computer says the typing arrived changed
    And the computer says the typing arrived changed again
    Then "#taskState" reads "Not run"
    And "#taskWhy" contains "arrived changed twice"
    And the task banner is hidden

  Scenario: A board key is pressed at once - no terminal, nothing to confirm
    Given the dashboard is open
    When I open the "Keys" tab
    And I tap the task "Volume up"
    Then the board receives {"cmd": "media", "key": "volume_up"}
    And I see the message "Volume up"
    And the board does not receive "term_run"

  Scenario: A board key the board refuses says so
    Given the dashboard is open
    And the board will refuse the next "media" with "No sound control here"
    When I open the "Keys" tab
    And I tap the task "Mute"
    Then I see the message "No sound control here"
