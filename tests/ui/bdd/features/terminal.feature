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
