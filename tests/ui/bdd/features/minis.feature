Feature: The Minis of this home
  Small battery boards that speak to this one by radio (hid_fi/mini.h). Settings shows
  them on the board that is their Core: what each is called, where it is, whether it is in
  reach, and which shortcut its button presses. A board without a home shows nothing of it.

  Scenario: A board without Minis does not speak of them
    Given the dashboard is open
    When I open the "Settings" tab
    Then the Minis card is hidden
    And the board does not receive "mini_list"

  Scenario: Every Mini with its room, whether it is in reach, and what its button does
    Given this board is the Core of a home with four Minis
    And the dashboard is open
    When I open the "Settings" tab
    Then "#miniList" contains "Hall Mini"
    And there is no warning about the board's radio
    And "#miniList" contains "Hall · In reach"
    And the list says nothing of "Microphone"
    And "#miniList" contains "Button presses F18"
    And "#miniList" contains "Lamp at 60 %"
    And "#miniList" contains "Kitchen · Silent for 41 s"
    And "#miniList" contains "Button presses CTRL+M on another computer"
    And "#miniList" contains "Out of reach for 2 h"
    And "#miniList" contains "Temperature 21.3"
    And "#miniList" contains "Not heard yet"
    And "#miniList" contains "Button presses nothing yet"

  Scenario: More Minis than one answer holds
    Given this board is the Core of a home with 15 Minis
    And the dashboard is open
    When I open the "Settings" tab
    Then "#miniList" contains "Mini number 15"
    And the list shows 15 Minis

  Scenario: The board was just talking to a Mini: the page asks again by itself
    Given this board is the Core of a home with four Minis
    And the board is busy with a Mini for 3 questions
    And the dashboard is open
    When I open the "Settings" tab
    Then "#miniList" contains "Hall Mini"

  Scenario: The home has no Mini yet
    Given this board is the Core of a home with 0 Minis
    And the dashboard is open
    When I open the "Settings" tab
    Then "#miniList" contains "No Mini belongs to this home yet"

  Scenario: Giving a button a shortcut
    Given this board is the Core of a home with four Minis
    And the dashboard is open
    When I open the "Settings" tab
    And I open the Mini "Motor"
    And I type "CTRL+SHIFT+M" into "#mi_k2"
    And I tap "Save"
    Then the board receives {"cmd": "mini_key", "node": 7, "button": 2, "keys": "CTRL+SHIFT+M"}
    And the board does not receive "mini_name"
    And no dialog is open
    And "#miniList" contains "Button presses CTRL+SHIFT+M"
    And "#miniUnsaved" contains "leave it plugged in"

  Scenario: A new name and room, and the button does nothing any more
    Given this board is the Core of a home with four Minis
    And the dashboard is open
    When I open the "Settings" tab
    And I open the Mini "Hall Mini"
    And I type "Door Mini" into "#mi_n"
    And I type "Entrance" into "#mi_r"
    And I empty "#mi_k2"
    And I tap "Save"
    Then the board receives {"cmd": "mini_name", "node": 1, "name": "Door Mini", "room": "Entrance"}
    And the board receives {"cmd": "mini_key", "node": 1, "button": 2, "keys": ""}
    And "#miniList" contains "Entrance · In reach"
    And "#miniList" contains "Button presses nothing yet"

  Scenario: A key that does not exist: told, and what was typed stays
    Given this board is the Core of a home with four Minis
    And the dashboard is open
    When I open the "Settings" tab
    And I open the Mini "Motor"
    And I type "CTRL+BANANA" into "#mi_k2"
    And I tap "Save"
    Then I see the message "does not know one of these keys"
    And the dialog "Edit Mini" is open
    And the Mini's shortcut still reads "CTRL+BANANA"

  Scenario: A shortcut that belongs to another computer says so
    Given this board is the Core of a home with four Minis
    And the dashboard is open
    When I open the "Settings" tab
    And I open the Mini "Kitchen Mini"
    Then I see "It presses this on another computer now"

  Scenario: Removing a Mini asks first
    Given this board is the Core of a home with four Minis
    And the dashboard is open
    When I open the "Settings" tab
    And I open the Mini "Motor"
    And I will answer "no" to the next question
    And I tap "Remove"
    Then the board does not receive "mini_remove"
    When I will answer "yes" to the next question
    And I tap "Remove"
    Then the board receives {"cmd": "mini_remove", "node": 7}
    And I see the message "Removed Motor"
    And the list shows 3 Minis

  Scenario: Removed on the computer meanwhile
    Given this board is the Core of a home with four Minis
    And the dashboard is open
    When I open the "Settings" tab
    And I open the Mini "Motor"
    And somebody removes "Motor" at the computer
    And I will answer "yes" to the next question
    And I tap "Remove"
    Then I see the message "not in the home any more"

  Scenario: All silent at once is the board's own trouble
    Given this board is the Core of a home with four Minis
    And the board hears none of its Minis
    And the dashboard is open
    When I open the "Settings" tab
    Then I see "This board hears none of them"

  Scenario: A home that begins while the page is open
    Given the dashboard is open
    When I open the "Settings" tab
    Then the Minis card is hidden
    When this board becomes the Core of a home
    Then "#miniList" contains "Hall Mini"
