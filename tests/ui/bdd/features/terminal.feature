Feature: The AI tab and its terminal (D-32)
  Everything AI lives on one tab: the computer tasks, Ask Claude and a terminal. The terminal keeps every
  command run on the computer - a task, Claude's step, or one typed at its prompt - with what it printed and
  how it ended. It says before anything runs whether the command goes hidden through the Companion or is
  typed by the board. One command at a time; it is not a live shell.

  Background:
    Given the board's agent link is on

  Scenario: A command typed at the prompt runs at once; its output and how it ended show in the terminal
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    Then "#termMode" eventually contains "Typed by the board"
    When I type "ls ~/Projects" into "#termLine"
    And I press Enter in "#termLine"
    Then the board receives a term_run whose line starts with "ls ~/Projects"
    When the computer prints "notes.md"
    And the computer finishes with code 0
    Then "#termLog" contains "ls ~/Projects"
    And "#termLog" contains "notes.md"
    And "#termLog" contains "Done"
    And the prompt is empty
    And "#btnTermStop" is hidden

  Scenario: A command that fails shows its code, and the next one can run
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I type "cat /nope" into "#termLine"
    And I tap the "#btnTermRun" control
    And the computer prints "cat: /nope: No such file or directory"
    And the computer finishes with code 1
    Then "#termLog" contains "Failed (code 1)"
    And "#termLog" contains "No such file or directory"

  Scenario: A command that can delete or shut down runs only on the second Run
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I type "rm -r ~/old" into "#termLine"
    And I tap the "#btnTermRun" control
    Then "#termHint" contains "Press Run again"
    And the board does not receive "term_run"
    When I tap the "#btnTermRun" control
    Then the board receives a term_run whose line starts with "rm -r ~/old"

  Scenario: An empty prompt says what to do and sends nothing
    Given the dashboard is open
    When I open the "AI" tab
    And I tap the "#btnTermRun" control
    Then "#termHint" contains "Type a command first"
    And the board does not receive "term_run"

  Scenario: A task run from the tasks card is kept in the terminal too
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I tap the task "Disk space"
    And I run it
    And the computer prints "/dev/disk3s1s1  460Gi  210Gi  250Gi  46%  /"
    And the computer finishes with code 0
    Then "#termLog" contains "df -h /"
    And "#termLog" contains "460Gi"

  Scenario: Colours a program prints are drawn, never shown as escape codes
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I type "ls --color" into "#termLine"
    And I press Enter in "#termLine"
    And the computer prints "HID-Fi" in blue
    And the computer finishes with code 0
    Then "#termLog" contains "HID-Fi"
    And "#termLog" does not contain "[34m"

  Scenario: The terminal's own controls: wrapping, copy, clear, full screen and back
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I type "echo hi" into "#termLine"
    And I press Enter in "#termLine"
    And the computer prints "hi"
    And the computer finishes with code 0
    And I tap the "#btnTermWrap" control
    Then "#btnTermWrap" has aria-pressed "false"
    When I tap the "#btnTermCopy" control
    Then I see the message "Copied"
    When I tap the "#btnTermFs" control
    Then "#btnTermFs" has aria-pressed "true"
    When I press the "Escape" key
    Then "#btnTermFs" has aria-pressed "false"
    When I tap the "#btnTermClear" control
    Then "#termLog" does not contain "echo hi"
    And "#termEmpty" is visible

  Scenario: On a wide screen the terminal's text can be made bigger and smaller
    Given the dashboard is open
    And the screen is 1280 by 800
    When I open the "AI" tab
    And I tap the "#btnTermBigger" control
    Then the terminal's text is 14 px
    When I tap the "#btnTermSmaller" control
    And I tap the "#btnTermSmaller" control
    Then the terminal's text is 12 px

  Scenario: Reading back while output arrives: it does not jump away, and Jump to latest comes back
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I type "find ~ -name x" into "#termLine"
    And I press Enter in "#termLine"
    And the computer prints 60 lines
    And I scroll the terminal to the top
    And the computer prints 5 lines
    Then "#btnTermJump" is visible
    When I tap the "#btnTermJump" control
    Then "#btnTermJump" is hidden
    And the terminal shows its last line

  Scenario: Stop while a typed command runs asks the board to stop it
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I type "ping -c 100 1.1.1.1" into "#termLine"
    And I press Enter in "#termLine"
    And the computer prints "64 bytes from 1.1.1.1"
    And I tap the "#btnTermStop" control
    Then the board receives "term_stop" once

  Scenario: The prompt remembers commands: up and down bring them back
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I type "echo one" into "#termLine"
    And I press Enter in "#termLine"
    And the computer finishes with code 0
    And I type "echo two" into "#termLine"
    And I press Enter in "#termLine"
    And the computer finishes with code 0
    And I press "ArrowUp" in "#termLine"
    Then the prompt holds "echo two"
    When I press "ArrowUp" in "#termLine"
    Then the prompt holds "echo one"
    When I press "ArrowDown" in "#termLine"
    Then the prompt holds "echo two"
    When I press "ArrowDown" in "#termLine"
    Then the prompt is empty

  Scenario: One command at a time: a second waits, and Ctrl+C on an empty prompt stops the first
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I type "sleep 30" into "#termLine"
    And I press Enter in "#termLine"
    And the computer prints "waiting"
    And I type "ls" into "#termLine"
    And I press Enter in "#termLine"
    Then "#termHint" contains "already running"
    When I empty the prompt
    And I press "Control+c" in "#termLine"
    Then the board receives "term_stop" once

  Scenario: Bold, bright and reset colours are drawn; a line-clearing code is dropped
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I type "brew outdated" into "#termLine"
    And I press Enter in "#termLine"
    And the computer prints mixed colour codes
    And the computer finishes with code 0
    Then "#termLog" contains "ok plain"
    And "#termLog" does not contain "[2K"

  Scenario: A command the board cannot start says why in the terminal, not only in the card
    Given the board's agent link is off
    And the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I type "uptime" into "#termLine"
    And I press Enter in "#termLine"
    Then "#termLog" eventually contains "Not started"
    And "#termLog" contains "AI agent link"

  Scenario: While another phone runs a task, a command here is not started, and the terminal says why
    Given the board is plugged into a Mac computer
    And the dashboard is open
    And another phone is running the task "Disk space"
    When I open the "AI" tab
    And I type "uptime" into "#termLine"
    And I press Enter in "#termLine"
    Then "#termLog" eventually contains "Not started"
    And "#termLog" contains "Another task is still running"
    And "#termLog" does not contain "Running ·"

  Scenario: The board finished while this page was away: the terminal says the result was lost, and the next command runs
    Given the board is plugged into a Mac computer
    And the dashboard is open
    When I open the "AI" tab
    And I type "sleep 5" into "#termLine"
    And I press Enter in "#termLine"
    And the board's task ends while this page hears nothing
    And the page asks the board how it is
    Then "#termLog" eventually contains "result was lost"
    When I type "uptime" into "#termLine"
    And I press Enter in "#termLine"
    Then the board receives a term_run whose line starts with "uptime"
