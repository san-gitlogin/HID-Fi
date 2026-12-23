Feature: A conversation with the computer's AI (docs/AI_NEXT.md)
  One request, one Claude for the whole task. It works through HID-Fi's hands on the computer; each step is one quiet line,
  what needs the person is a card with buttons, and Stop is always there. The computer keeps the conversation.
  Owner, 2026-12-23: "it asks me to click on allow, allow, allow"; "HID-Fi should have proper UI to ask user that claude
  needs something"; "user must be able to interrupt it with voice or any click from dashboard".

  Background:
    Given the dashboard is open and signed in with "4826"
    And the board is plugged into a Mac computer now
    And a computer "Studio Mac" that keeps conversations is paired and running

  Scenario: A request, its steps, the answer - and more in the same conversation, with nothing to allow
    When I ask the computer "show me the newest stream of THE NBX"
    Then the computer was asked "show me the newest stream of THE NBX"
    And the conversation says "Working"
    When Claude runs "Find the channel" and it works
    And Claude says "It is **open** on your screen."
    Then the conversation reads "Find the channel"
    And the conversation reads "It is open on your screen."
    And I was not asked to allow anything
    When I say more: "and make it full screen"
    Then the computer is told {"t": "more", "text": "and make it full screen"}
    And the board receives no typed command

  Scenario: One yes for the task's changes; what it covers is said
    When I ask the computer "write today's date in my notes"
    And Claude wants to run "date >> ~/notes.txt" which changes things
    Then the conversation says "Needs you"
    And the conversation reads "May it change things for this task?"
    And the conversation reads "date >> ~/notes.txt"
    When I tap "Allow for this task" in the conversation
    Then the computer is told {"t": "allow", "yes": true}
    And the conversation reads "You allowed changes for this task."

  Scenario: A dangerous command shows exactly what it is, and No means no
    When I ask the computer "clean my desktop"
    And Claude wants to run "rm ~/Desktop/old.txt" which is dangerous
    Then the conversation reads "Check this one first"
    And the conversation reads "rm ~/Desktop/old.txt"
    When I tap "No" in the conversation
    Then the computer is told {"t": "allow", "yes": false}

  Scenario: Claude asks, and a tap or a typed answer reaches it
    When I ask the computer "close the old window"
    And Claude asks "Which one?" with "The left one" or "Both"
    When I tap "Both" in the conversation
    Then the computer is told {"t": "answer", "text": "Both"}
    When Claude asks "Its new name?" with "A" or "B"
    And I answer "Holiday plans"
    Then the computer is told {"t": "answer", "text": "Holiday plans"}

  Scenario: Stop from any tab
    When I ask the computer "look at everything"
    And I open the "Media" tab
    Then "#talkBar" is on the screen
    When I tap the "#btnTalkBarStop" control
    Then the computer is told {"t": "stop"}
    When I open the "AI" tab
    Then the conversation reads "Stopped. Nothing more runs."

  Scenario: Voice stops it, answers it, but never allows something dangerous
    When I ask the computer "tidy up"
    And Claude asks "Which folder?" with "A" or "B"
    And "Downloads" is heard
    Then the computer is told {"t": "answer", "text": "Downloads"}
    When Claude wants to run "rm x" which is dangerous
    And "yes" is heard
    Then I see the message "needs a tap"
    And the computer was not told "allow"
    When "stop" is heard
    Then the computer is told {"t": "stop"}

  Scenario: The phone's line drops while it works - everything is there again, and nothing twice
    When I ask the computer "check my disk"
    And Claude runs "Look at the disk" and it works
    And the phone's line to the computer drops
    And Claude says "You have 54 GB free."
    Then the conversation reads "You have 54 GB free."
    And "Look at the disk" is in the conversation once

  Scenario: The page is opened again in the middle of it
    When I ask the computer "check my disk"
    And Claude runs "Look at the disk" and it works
    And I reload the dashboard
    And I open the "AI" tab
    Then the conversation reads "check my disk"
    And the conversation reads "Look at the disk"

  Scenario Outline: What can go wrong is said in words, with the way forward
    When I ask the computer "anything"
    And the conversation ends with "<reason>"
    Then the conversation reads "<words>"

    Examples:
      | reason        | words                                  |
      | no_ai         | No AI on this computer yet             |
      | not_signed_in | not signed in on this computer         |
      | limit         | limit is reached                       |
      | too_long      | too long for one request               |
      | failed        | It could not go on                     |

  Scenario: A finished conversation is closed, and the next request starts a new one
    When I ask the computer "one"
    And Claude says "Done."
    And I tap the "#btnTalkClose" control
    Then "#talkCard" is not on the screen
    When I ask the computer "two"
    Then the conversation reads "two"
    And "one" is in the conversation 0 times
