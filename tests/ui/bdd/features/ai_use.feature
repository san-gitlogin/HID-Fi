Feature: An AI using the board is never hidden (D-25)
  When an AI on the paired computer drives the board through the agent link, every phone says so by the
  computer's name, and any phone can pause it at once - its keys released, its commands refused until resumed.

  Scenario: An AI at work shows on the phone, by the computer's name
    Given the dashboard is open
    When the AI on "Santhosh's MacBook" uses the board
    Then the AI banner reads "An AI on Santhosh's MacBook is using the board right now."

  Scenario: Pausing the AI from the phone, and letting it continue
    Given the dashboard is open
    When the AI on "Studio PC" uses the board
    And I tap the "#btnAiHold" control
    Then the board receives {"cmd": "agent_hold", "on": true}
    And the AI banner reads "The AI on Studio PC is paused: it cannot type or move the pointer."
    And I see the message "The AI is paused"
    When I tap the "#btnAiHold" control
    Then the board receives {"cmd": "agent_hold", "on": false}
    And I see the message "The AI can continue"

  Scenario: A phone that opens while the AI is paused shows it paused
    Given the AI on "Studio PC" was paused from another phone
    And the dashboard is open
    Then the AI banner reads "The AI on Studio PC is paused: it cannot type or move the pointer."

  Scenario: No AI, no banner
    Given the dashboard is open
    Then the AI banner is hidden

  Scenario: The board refusing the pause says so
    Given the dashboard is open
    When the AI on "Studio PC" uses the board
    And the board will refuse the next "agent_hold" with "Not now"
    And I tap the "#btnAiHold" control
    Then I see the message "Not now"
