Feature: The Minis of this home
  Small battery boards that speak to this one by radio (hid_fi/mini.h). An icon in the top bar shows
  how many are in reach and opens their page: room by room, what each microphone is doing, lamps and
  switches to use, and what a button presses. A board without a home shows nothing of it.

  Scenario: A board without Minis does not speak of them
    Given the dashboard is open
    Then the Minis icon is hidden
    And the board does not receive "mini_list"

  Scenario: The icon says how many are in reach, and opens the page and closes it again
    Given this board is the Core of a home with four Minis
    And the dashboard is open
    When I open the "Media" tab
    Then the Minis icon shows 1
    When I tap the "#btnMinis" control
    Then "#vtitle" reads "Minis"
    And "#miniSum" contains "1 in reach"
    And "#miniSum" contains "3 not in reach"
    When I tap the "#btnMinis" control
    Then the "Media" tab is shown

  Scenario: The Minis are no tab: the bar stays as it is, and swiping does not lead there
    Given this board is the Core of a home with four Minis
    And the dashboard is open
    Then the tab bar has no "Minis"

  Scenario: Room by room, with what every microphone is doing
    Given this board is the Core of a home with four Minis
    And I am on the Minis page
    Then "#miniRooms" contains "HALL"
    And there is no warning about the board's radio
    And the Mini "Hall Mini" says "In reach"
    And the Mini "Hall Mini" says "Waits for "Hi ESP""
    And the Mini "Hall Mini" says "Button presses F18"
    And the Mini "Kitchen Mini" says "Silent for 41 s"
    And the Mini "Kitchen Mini" says "Muted: it hears nobody"
    And the Mini "Kitchen Mini" says "Button presses CTRL+M on another computer"
    And the Mini "Motor" says "Out of reach for 2 h"
    And the Mini "Motor" says "Nothing is known about its microphone"
    And the Mini "Motor" says "Temperature 21.3"
    And the Mini "New one" says "Not heard yet"

  Scenario: Somebody speaks to a Mini, and then it is worked on
    Given this board is the Core of a home with four Minis
    And I am on the Minis page
    When somebody speaks to "Hall Mini"
    Then the Mini "Hall Mini" says "Somebody is speaking to it"
    When what was said to "Hall Mini" is being worked on
    Then the Mini "Hall Mini" says "Working on what was said"

  Scenario Outline: Who can understand speech right now
    Given this board is the Core of a home with four Minis
    And <computers> computers listen and the board knows <phrases> sentences
    And I am on the Minis page
    Then "#miniSum" contains "<text>"
    Examples:
      | computers | phrases | text                                         |
      | 1         | 24      | Your computer understands what you say       |
      | 2         | 24      | 2 computers understand                       |
      | 0         | 24      | this board understands 24 sentences by itself |
      | 0         | 0       | Nobody can understand speech right now       |

  Scenario: Turning a lamp off: it is off when the lamp has said so
    Given this board is the Core of a home with four Minis
    And the things answer 3 questions later
    And I am on the Minis page
    When I tap "Lamp"
    Then the board receives {"cmd": "mini_set", "node": 1, "thing": 1, "value": 0}
    And "Lamp" is still on and waits
    And after a moment "Lamp" is off

  Scenario: The brightness
    Given this board is the Core of a home with four Minis
    And I am on the Minis page
    When I move "Lamp, brightness" to 25
    Then the board receives {"cmd": "mini_set", "node": 1, "thing": 1, "value": 25}
    And after a moment the Mini "Hall Mini" says "25 %"

  Scenario Outline: The lamp did not do it, and it says why
    Given this board is the Core of a home with four Minis
    And the things refuse with <why>
    And I am on the Minis page
    When I tap "Lamp"
    Then I see the message "<text>"
    And "Lamp" is still on
    Examples:
      | why | text                          |
      | 104 | not in reach                  |
      | 103 | Nobody knows whether          |
      | 4   | only works by hand            |

  Scenario: Something that is not harmless asks first
    Given this board is the Core of a home with a pump
    And I am on the Minis page
    And I will answer "no" to the next question
    When I tap "Water pump"
    Then the board does not receive "mini_set"
    When I will answer "yes" to the next question
    And I tap "Water pump"
    Then the board receives {"cmd": "mini_set", "node": 3, "thing": 5, "value": 1, "yes": true}

  Scenario: A Mini out of reach cannot be worked
    Given this board is the Core of a home with a pump
    And the pump is out of reach
    And I am on the Minis page
    Then "Water pump" cannot be tapped

  Scenario: The board never says what became of it
    Given this board is the Core of a home with four Minis
    And the things answer 999 questions later
    And I am on the Minis page
    When I tap "Lamp"
    Then in the end I see the message "has not said what became of it"

  Scenario: Another phone changes something: seen here too
    Given this board is the Core of a home with four Minis
    And I am on the Minis page
    When somebody else turns the lamp off
    Then after a moment "Lamp" is off

  Scenario: More Minis than one answer holds
    Given this board is the Core of a home with 47 Minis
    And I am on the Minis page
    Then the list shows 47 Minis

  Scenario: The board was just talking to a Mini: the page asks again by itself
    Given this board is the Core of a home with four Minis
    And the board is busy with a Mini for 3 questions
    And I am on the Minis page
    Then "#miniRooms" contains "Hall Mini"

  Scenario: The home has no Mini yet
    Given this board is the Core of a home with 0 Minis
    And I am on the Minis page
    Then "#miniRooms" contains "No Mini belongs to this home yet"

  Scenario: Giving a button a shortcut
    Given this board is the Core of a home with four Minis
    And I am on the Minis page
    When I open the Mini "Motor"
    And I type "CTRL+SHIFT+M" into "#mi_k2"
    And I tap "Save"
    Then the board receives {"cmd": "mini_key", "node": 7, "button": 2, "keys": "CTRL+SHIFT+M"}
    And the board does not receive "mini_name"
    And no dialog is open
    And after a moment the Mini "Motor" says "Button presses CTRL+SHIFT+M"
    And "#miniUnsaved" contains "leave it plugged in"

  Scenario: A new name and room, and the button does nothing any more
    Given this board is the Core of a home with four Minis
    And I am on the Minis page
    When I open the Mini "Hall Mini"
    And I type "Door Mini" into "#mi_n"
    And I type "Entrance" into "#mi_r"
    And I empty "#mi_k2"
    And I tap "Save"
    Then the board receives {"cmd": "mini_name", "node": 1, "name": "Door Mini", "room": "Entrance"}
    And the board receives {"cmd": "mini_key", "node": 1, "button": 2, "keys": ""}
    And after a moment the Mini "Door Mini" says "Button presses nothing yet"
    And "#miniRooms" contains "ENTRANCE"

  Scenario: A key that does not exist: told, and what was typed stays
    Given this board is the Core of a home with four Minis
    And I am on the Minis page
    When I open the Mini "Motor"
    And I type "CTRL+BANANA" into "#mi_k2"
    And I tap "Save"
    Then I see the message "does not know one of these keys"
    And the dialog "Edit Mini" is open
    And the Mini's shortcut still reads "CTRL+BANANA"

  Scenario: A shortcut that belongs to another computer says so
    Given this board is the Core of a home with four Minis
    And I am on the Minis page
    When I open the Mini "Kitchen Mini"
    Then I see "It presses this on another computer now"

  Scenario: Removing a Mini asks first
    Given this board is the Core of a home with four Minis
    And I am on the Minis page
    When I open the Mini "Motor"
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
    And I am on the Minis page
    When I open the Mini "Motor"
    And somebody removes "Motor" at the computer
    And I will answer "yes" to the next question
    And I tap "Remove"
    Then I see the message "not in the home any more"

  Scenario: All silent at once is the board's own trouble
    Given this board is the Core of a home with four Minis
    And the board hears none of its Minis
    And I am on the Minis page
    Then I see "This board hears none of them"

  Scenario: A home that begins and ends while the page is open
    Given the dashboard is open
    Then the Minis icon is hidden
    When this board becomes the Core of a home
    Then the Minis icon shows 1
    When I tap the "#btnMinis" control
    And this board leaves its home
    Then the Minis icon is hidden
    And the "Trackpad" tab is shown

  Scenario: Nobody looks at the page: the board is left alone
    Given this board is the Core of a home with four Minis
    And I am on the Minis page
    When I open the "Keys" tab
    Then the board is not asked for its Minis any more

  Scenario: What a Mini can do, explained
    Given this board is the Core of a home with four Minis
    And I am on the Minis page
    When I tap the "#btnInfo" control
    Then I see "Three slow blinks"
    And I see "not an alarm system"

  Scenario: A finger on a lamp's slider that goes on to scroll the page sets nothing, and the lamp is shown as it is again
    Given this board is the Core of a home with four Minis
    And I am on the Minis page
    When my finger pulls "Lamp, brightness" to 20 and then scrolls the page
    And somebody else turns the lamp off
    Then after a moment the slider "Lamp, brightness" stands at 0
    And no lamp was set from this page

  Scenario: Muting a microphone from here, and letting it listen again
    Given this board is the Core of a home with four Minis
    And I am on the Minis page
    When I mute the Mini "Hall Mini"
    Then after a moment the Mini "Hall Mini" says "Muted: it hears nobody"
    When I let the Mini "Hall Mini" listen again
    Then after a moment the Mini "Hall Mini" says "Waits for "Hi ESP""

  Scenario: A microphone out of reach, or one that cannot be switched, has no button
    Given this board is the Core of a home with four Minis
    And I am on the Minis page
    Then the Mini "Motor" has nothing to mute
    And the Mini "Kitchen Mini" has nothing to mute

  Scenario: A new program goes out to the Minis: how far it is, and who went back
    Given this board is the Core of a home with four Minis
    And the dashboard is open
    When I tap the "#btnMinis" control
    Then nothing is said about a new program
    When a new program 0.10.0 is coming from the computer
    Then "#miniProg" contains "is coming from your computer"
    When it goes out and 1 Mini has it
    Then "#miniProg" contains "version 0.10.0 over the air: 1 of 4 have it"
    When one tried it three times and went back
    Then "#miniProg" contains "did not work there: the old one is back"
    When it is over
    Then nothing is said about a new program
