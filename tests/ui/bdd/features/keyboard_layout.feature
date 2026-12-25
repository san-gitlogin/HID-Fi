Feature: The computer's keyboard layout (D-56)
  A keyboard sends places and the computer makes the letters. HID-Fi has to know the computer's layout, say which one it
  uses and who said so, and never claim something was pressed, locked or typed when it was not.

  Scenario: Nobody said anything - US, and how to change that
    Given the dashboard is open
    When I open the "Settings" tab
    Then "#kbName" reads "US"
    And "#kbHint" contains "Pick it here"

  Scenario: The Companion finds the layout by itself
    Given the computer's keyboard is "fr", read by the Companion
    And the dashboard is open
    When I open the "Settings" tab
    Then "#kbName" reads "French (AZERTY)"
    And "#kbSub" contains "HID-Fi Companion"
    And "#kbHint" contains "once you have tested it"

  Scenario: The person changes the computer's keyboard while the page is open
    Given the dashboard is open
    When I open the "Settings" tab
    And the computer's keyboard becomes "de"
    Then "#kbName" reads "German (QWERTZ)"
    When the board's cable leaves the computer
    Then "#kbName" reads "US"

  Scenario: Picking it by hand, with a search
    Given the board is plugged into a Windows computer
    And the dashboard is open
    When I open the "Settings" tab
    And I tap the "#btnKbPick" control
    Then the dialog "The computer's keyboard" is open
    When I search the keyboards for "ger"
    Then the keyboards offered are "German (QWERTZ), Swiss German"
    When I pick the keyboard "German (QWERTZ)"
    Then the board receives {"cmd": "kb_layout", "use": "de"}
    And "#kbName" reads "German (QWERTZ)"
    And "#kbSub" reads "Picked by hand"

  Scenario: A keyboard that is not in the list
    Given the dashboard is open
    When I open the "Settings" tab
    And I tap the "#btnKbPick" control
    And I search the keyboards for "klingon"
    Then I see "HID-Fi Companion on the computer reads any layout"

  Scenario: Back to as before with one choice
    Given the computer's keyboard is "fr", read by the Companion
    And the dashboard is open
    When I open the "Settings" tab
    And I tap the "#btnKbPick" control
    And I pick the keyboard "US, as before"
    Then the board receives {"cmd": "kb_layout", "use": "us"}
    And "#kbName" reads "US"
    And I see the message "Typing as on a US keyboard"

  Scenario: Testing it: the person compares, then passwords may use it
    Given the computer's keyboard is "fr", read by the Companion
    And the dashboard is open
    When I open the "Settings" tab
    And I tap the "#btnKbTest" control
    Then I see "Not a password box"
    And the board does not receive "kb_test"
    When I tap the "#kb_go" control
    Then the dialog "Is it the same?" is open
    And "#kb_line" contains "QRSTUVWXYZ"
    When I tap the "#kb_yes" control
    Then I see the message "Passwords use this keyboard too now"
    And "#kbHint" contains "passwords all use it"

  Scenario: It is not the same: nothing is confirmed, and the list opens
    Given the computer's keyboard is "fr", read by the Companion
    And the dashboard is open
    When I open the "Settings" tab
    And I tap the "#btnKbTest" control
    And I tap the "#kb_go" control
    And I tap the "#kb_no" control
    Then the dialog "The computer's keyboard" is open
    And "#kbHint" contains "once you have tested it"

  Scenario: The computer's keyboard changes between the test and the answer
    Given the computer's keyboard is "fr", read by the Companion
    And the dashboard is open
    When I open the "Settings" tab
    And I tap the "#btnKbTest" control
    And I tap the "#kb_go" control
    And the computer's keyboard becomes "de"
    And I tap the "#kb_yes" control
    Then I see the message "changed meanwhile"
    And "#kbHint" contains "once you have tested it"

  Scenario: On-screen keys by place, for games
    Given the dashboard is open
    When I open the "Settings" tab
    And I tap the "#tKbPlaces" control
    Then the board receives {"cmd": "kb_layout", "places": true}
    And "On-screen keys by place, for games" is switched on
    When I reload the dashboard
    And I open the "Settings" tab
    Then "On-screen keys by place, for games" is switched on

  Scenario: Lock has no key on this keyboard: it never says Locked
    Given the computer's keyboard has no key for "l"
    And the dashboard is open
    When I open the "Session" tab
    And I tap the "#btnLock" control
    Then I see the message "Nothing was pressed"
    And I never see the message "Locked"

  Scenario: Lock then unlock stops when the lock did not happen
    Given the computer's keyboard has no key for "l"
    And the dashboard is open
    When I open the "Session" tab
    And I type "pw" into "#unlockPw"
    And I tap the "#btnLockUnlock" control
    And I wait 4 seconds
    Then the board does not receive "unlock"

  Scenario: A password this keyboard cannot type is not half typed
    Given the board is plugged into a Windows computer
    And the computer's keyboard is "it", read by the Companion
    And that keyboard is tested
    And the dashboard is open
    When I open the "Session" tab
    And I type "a`b" into "#unlockPw"
    And I tap the "#btnUnlock" control
    Then I see the message "nothing was typed"
    And I never see the message "Unlock sent"

  Scenario: Saving a computer offers its keyboard once that is tested
    Given the computer's keyboard is "fr", read by the Companion
    And the dashboard is open and signed in with "4826"
    When I open the "Session" tab
    And I open the editor for a new saved PC
    Then I see "Test that first"
    When I close the dialog
    And that keyboard is tested
    And I open the editor for a new saved PC
    And I type "Work" into "#pc_n"
    And I type "secret" into "#pc_p"
    And I tap the "#pc_ok" control
    Then the board receives {"cmd": "pc_save", "name": "Work", "keys": "here"}
    And the saved PC "Work" shows "French"

  Scenario: A saved computer keeps its own keyboard, and can go back to US
    Given the computer's keyboard is "fr", read by the Companion
    And that keyboard is tested
    And the dashboard is open and signed in with "4826"
    When I open the "Session" tab
    And I open the editor for a new saved PC
    And I type "Work" into "#pc_n"
    And I type "secret" into "#pc_p"
    And I choose "US, as before" as its sign-in keyboard
    And I tap the "#pc_ok" control
    Then the board receives {"cmd": "pc_save", "name": "Work", "keys": "us"}

  Scenario: Text stops when the computer's keyboard changes under it
    Given the dashboard is open
    When the board says a text stopped after 12 characters with 30 left, because the keyboard changed
    Then I see the message "12 typed, 30 left out"

  Scenario: A key of the on-screen keyboard that this computer cannot make is said once
    Given the board is plugged into a Windows computer
    And the computer's keyboard is "it", read by the Companion
    And the dashboard is open
    When the board says the on-screen key "`" has no key
    And the board says the on-screen key "`" has no key
    Then the message "Nothing was pressed" was shown once
