Feature: Ask in your own words - the person's own AI turns a request into one command (D-26)
  The phone talks to the person's AI with their key (kept on the phone, never sent to the board). The AI's
  command is shown with a reason and runs only when the person says so; Continue lets it read the result.

  Background:
    Given the board's agent link is on
    And the board is plugged into a Mac computer

  Scenario: A request becomes a command, shown first, and runs when asked
    Given this phone has the AI key "sk-ant-test-123"
    And the AI will answer {"command": "du -sh ~/Downloads/* | sort -rh | head -5", "explain": "Lists the five biggest things in Downloads.", "danger": false}
    And the dashboard is open
    And I will answer "yes" to the next question
    When I open the "Keys" tab
    And I type "what is eating my downloads folder" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    Then "#askCmd" reads "du -sh ~/Downloads/* | sort -rh | head -5"
    And "#askWhy" contains "five biggest things"
    And the AI was asked with the key "sk-ant-test-123" for "zsh on macOS"
    When I tap the "#btnAskRun" control
    Then the board receives {"cmd": "term_run", "line": "du -sh ~/Downloads/* | sort -rh | head -5"}
    And the board never received the AI key

  Scenario: Continue gives the AI the result, and it says the job is done
    Given this phone has the AI key "sk-ant-test-123"
    And the AI will answer {"command": "df -h /", "explain": "Shows free space.", "danger": false}
    And the dashboard is open
    And I will answer "yes" to the next question
    When I open the "Keys" tab
    And I type "how much space is left" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    And I tap the "#btnAskRun" control
    And the computer prints "/dev/disk3s1s1  460Gi  210Gi  250Gi  46%  /"
    And the computer finishes with code 0
    Then "#askWhy" contains "Step 1 ran"
    Given the AI will answer {"done": true, "summary": "About 250 GB is free."}
    When I tap the "#btnAskNext" control
    Then "#askWhy" contains "Finished. About 250 GB is free."
    And the AI was last asked with the output "250Gi"

  Scenario: A command that deletes asks twice even when the AI did not say so
    Given this phone has the AI key "sk-ant-test-123"
    And the AI will answer {"command": "rm -rf ~/Downloads/old", "explain": "Removes the old folder.", "danger": false}
    And the dashboard is open
    And I will answer "yes" to the next question
    And I will answer "no" to the next question
    When I open the "Keys" tab
    And I type "clear out downloads old" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    Then "#askWhy" contains "changes or deletes things"
    When I tap the "#btnAskRun" control
    Then the board does not receive "term_run"

  Scenario: No key: it says where to add one, and asks nothing
    Given the dashboard is open
    When I open the "Keys" tab
    And I type "free up space" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    Then "#askWhy" contains "Add your AI key in Settings"
    And the AI was never asked

  Scenario: No internet on this phone
    Given this phone has the AI key "sk-ant-test-123"
    And the AI cannot be reached
    And the dashboard is open
    When I open the "Keys" tab
    And I type "free up space" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    Then "#askWhy" contains "cannot reach the AI"

  Scenario: A refused key
    Given this phone has the AI key "sk-ant-wrong"
    And the AI will refuse the key
    And the dashboard is open
    When I open the "Keys" tab
    And I type "free up space" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    Then "#askWhy" contains "refused the key"

  Scenario: An answer that is not a command
    Given this phone has the AI key "sk-ant-test-123"
    And the AI will answer the text "Sure! I'd be happy to help with that."
    And the dashboard is open
    When I open the "Keys" tab
    And I type "free up space" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    Then "#askWhy" contains "was not a command"
    And "#btnAskRun" is hidden

  Scenario: The AI asks a question back
    Given this phone has the AI key "sk-ant-test-123"
    And the AI will answer {"question": "Which folder do you mean?"}
    And the dashboard is open
    When I open the "Keys" tab
    And I type "tidy up that folder" into "#taskAsk"
    And I tap the "#btnTaskAsk" control
    Then "#askWhy" contains "The AI asks: Which folder do you mean?"

  Scenario: Saving the key keeps it on this phone only
    Given the dashboard is open
    When I open the "Settings" tab
    And I type "sk-ant-mine" into "#aiKey"
    And I tap the "#btnAiKey" control
    Then I see the message "The AI key is saved on this phone"
    And this phone keeps the AI key "sk-ant-mine"
    And the board never received the AI key
