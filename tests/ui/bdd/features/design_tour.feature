Feature: Design tour - every tab and sheet, full of real-looking content, top to bottom
  Owner 2026-12-18: "Check all our screens and tabs not just view scroll and see ... add values and see how it's
  presenting." Not a fit check: it renders what a person sees, at the owner's iPhone SE and on a desktop, into
  tests/.reports/tour/ for review against the dashboard's own design (and, once approved, as reference looks).

  Scenario: The dashboard with a board in daily use
    Given the board's access PIN is "4321"
    And the vault holds a password "Work laptop"
    And the dashboard is open and signed in with "4321"
    And a computer "SANTHOSH's MacBook Pro" is paired and running with Claude answering "Your IP address is 192.168.0.100"
    When the board is filled with a week of use
    Then I take the design tour on an "iPhone SE" and a "desktop"

  Scenario: Every popup a person opens, with real content
    Given the board's access PIN is "4321"
    And the vault holds a password "Work laptop"
    And the dashboard is open and signed in with "4321"
    And a computer "SANTHOSH's MacBook Pro" is paired and running with Claude answering "Your IP address is 192.168.0.100"
    When the board is filled with a week of use
    Then I take the popup tour on an "iPhone SE"
