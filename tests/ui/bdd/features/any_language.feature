Feature: Typing in any language (D-57)
  The phone's own keyboard has every language. What a key on the computer can make goes by keys; the rest goes, whole, through
  HID-Fi Companion into the window in front - and the phone says what happened to it.

  Background:
    Given the dashboard is open and signed in with "4826"

  Scenario: A text in another language goes in through the Companion
    Given a computer "Work" that takes letters is paired and running
    When I open the "Keyboard" tab
    And I send the text "வணக்கம் உலகம்"
    Then the computer "Work" got the text "வணக்கம் உலகம்"
    And the board typed nothing by keys
    And the text box is empty

  Scenario: With Enter after it
    Given a computer "Work" that takes letters is paired and running
    When I open the "Keyboard" tab
    And I send the text "你好" with Enter
    Then the computer "Work" got the text "你好" and Enter

  Scenario: Plain text goes by keys, as always - the Companion never sees it
    Given a computer "Work" that takes letters is paired and running
    When I open the "Keyboard" tab
    And I send the text "Hello, it’s me"
    Then the board typed "Hello, it’s me" by keys
    And the computer "Work" got nothing

  Scenario: An apostrophe that is a letter arrives as that letter
    Given a computer "Work" that takes letters is paired and running
    When I open the "Keyboard" tab
    And I send the text "Qʼeqchiʼ"
    Then the computer "Work" got the text "Qʼeqchiʼ"
    And the board typed nothing by keys

  Scenario: Without a Companion, what a key makes is typed and the rest is said
    When I open the "Keyboard" tab
    And I send the text "Hi 🙂"
    Then the board typed "Hi 🙂" by keys
    And I see the message "1 character was skipped"
    And I see the message "HID-Fi Companion on the computer types any language"

  Scenario: A Companion from before this does the same
    Given a computer "Old" whose Companion takes no letters is paired and running
    When I open the "Keyboard" tab
    And I send the text "Hi 🙂"
    Then the board typed "Hi 🙂" by keys
    And I see the message "1 character was skipped"

  Scenario: The board is in the second of two computers
    Given a computer "Home" that says "closed" is paired and running
    And a computer "Work" that takes letters is paired and running
    When I open the "Keyboard" tab
    And I send the text "Привет"
    Then the computer "Work" got the text "Привет"
    And the board typed nothing by keys

  Scenario: The Mac has not allowed it yet: how to, and the words are kept
    Given a computer "Mac" that takes letters but says "permission" is paired and running
    When I open the "Keyboard" tab
    And I send the text "שלום"
    Then the dialog "Allow it on the computer" is open
    And I see "Accessibility"
    And the text box still has "שלום"
    And the board typed nothing by keys

  Scenario Outline: Why it did not go in, in words
    Given a computer "PC" that takes letters but says "<why>" is paired and running
    When I open the "Keyboard" tab
    And I send the text "สวัสดี"
    Then I see the message "<said>"
    And the board typed nothing by keys

    Examples:
      | why     | said                           |
      | admin   | runs as administrator          |
      | front   | 4 of 6 typed                   |
      | refused | Nothing was typed              |
      | busy    | Another text is still going in |

  Scenario: A long text says how far it is, and stops when asked
    Given a computer "PC" that takes letters slowly is paired and running
    When I open the "Keyboard" tab
    And I send the text "ひらがなカタカナ"
    Then "#insProgTx" contains "to go"
    When I tap the "#btnInsStop" control
    Then I see the message "3 of 9 typed"
    And the writing bar is gone

  Scenario: The line drops in the middle: it does not pretend to know
    Given a computer "PC" that takes letters slowly is paired and running
    When I open the "Keyboard" tab
    And I send the text "ひらがなカタカナ"
    And the computer's line drops
    Then I see the message "Look at the computer"
    And the writing bar is gone

  Scenario: A text too long for the board goes through the Companion whole
    Given a computer "Work" that takes letters is paired and running
    When I open the "Keyboard" tab
    And I send "ตัวอักษร" 300 times
    Then the computer "Work" got "ตัวอักษร" 300 times
    And the board typed nothing by keys

  Scenario: Too long and no Companion: said, and the words are kept
    When I open the "Keyboard" tab
    And I send "ตัวอักษร" 300 times
    Then I see the message "too large"
    And the text box still has "ตัวอักษร" 300 times

  Scenario: From the box under the trackpad, too
    Given a computer "Work" that takes letters is paired and running
    When I send the text "Γειά" from the trackpad's text box
    Then the computer "Work" got the text "Γειά"
