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

  Scenario: The computer itself asks something on its screen, and the phone says where to look
    When I ask the computer "how many documents do I have"
    And a question comes up on the computer's own screen
    Then the conversation reads "A question is on the computer's screen"
    And "#talkState" reads "Needs you"
    When the question on the computer's own screen is answered
    Then the conversation does not read "A question is on the computer's screen"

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

  # ---- remembered tasks (AUPT): written down once, run without any AI ------------------------------------------------

  Scenario: A task that worked is remembered, with its name and blanks to change before it is kept
    When I ask the computer "open the newest stream of THE NBX"
    And Claude runs "Find the channel" and it works
    And Claude says "It is open."
    And I tap the "#btnTalkKeep" control
    Then the computer is told {"t": "remember"}
    And the conversation reads "Writing it down"
    When Claude writes it down as "Latest stream" with the blank "Which channel?" set to "THE NBX"
    Then the conversation reads "Keep this task?"
    When I name it "My evening stream"
    And I tap the "#btnKeep" control
    Then the computer remembers "My evening stream"
    And "#mineList" shows "My evening stream"
    And "#mineList" shows "THE NBX"

  Scenario: The usual value of a blank can be changed before the task is kept
    When I ask the computer "open the newest stream of THE NBX"
    And Claude runs "Find the channel" and it works
    And Claude says "It is open."
    And I tap the "#btnTalkKeep" control
    And Claude writes it down as "Latest stream" with the blank "Which channel?" set to "THE NBX"
    And I type "NASA" into "#kv0"
    And I tap the "#btnKeep" control
    Then the computer remembers "Latest stream"
    And its blank is kept as "NASA"
    And "#mineList" shows "NASA"

  Scenario: A blank that is emptied keeps the value that worked
    When I ask the computer "open the newest stream of THE NBX"
    And Claude runs "Find the channel" and it works
    And Claude says "It is open."
    And I tap the "#btnTalkKeep" control
    And Claude writes it down as "Latest stream" with the blank "Which channel?" set to "THE NBX"
    And I empty the field "#kv0"
    And I tap the "#btnKeep" control
    Then the computer remembers "Latest stream"
    And its blank is kept as "THE NBX"
    And "#mineList" shows "THE NBX"

  Scenario: A remembered task runs with another value, and no AI is asked
    Given the computer remembers "Latest stream" with the blank "Which channel?" set to "THE NBX"
    When I open the "AI" tab
    And I tap "Latest stream" among the remembered tasks
    And I type "NASA" into "#mv0"
    And I tap the "#btnMineRun" control
    Then the computer is told {"t": "recipe_run", "values": {"CHANNEL": "NASA"}}
    And the conversation reads "Latest stream: NASA"
    And "#talkWho" shows "Remembered task"
    When the remembered task says "Done."
    Then "#btnTalkKeep" is not on the screen

  Scenario: A remembered task is found by what it is called for, renamed and forgotten
    Given the computer remembers "Latest stream" with the blank "Which channel?" set to "THE NBX"
    When I open the "AI" tab
    And I type "play my nbx" into "#taskAsk"
    Then "#mineList" shows "Latest stream"
    When I type "printer" into "#taskAsk"
    Then "#mineBox" is not on the screen
    When I empty the search
    And I tap "Latest stream" among the remembered tasks
    And I open what it does
    And I type "Evening" into "#mineName"
    And I tap the "#btnMineSave" control
    Then "#mineList" shows "Evening"
    When I tap "Evening" among the remembered tasks
    And I open what it does
    And I tap the "#btnMineForget" control
    Then the computer remembers "Evening"
    When I tap the "#btnMineForget" control
    Then the computer remembers nothing

  Scenario: One that cannot be repeated says why
    When I ask the computer "choose the nicest photo"
    And Claude runs "Look at the photos" and it works
    And Claude says "This one."
    And I tap the "#btnTalkKeep" control
    And Claude cannot write it down because "it needs a person's taste"
    Then the conversation reads "cannot be remembered: it needs a person's taste"

  Scenario: "Play NBX" said out loud runs the remembered task at once, with the channel it heard
    Given the computer remembers "Latest stream" with the blank "Which channel?" set to "THE NBX"
    And "play the newest stream of NASA" can only mean it, with "NASA"
    When I open the "AI" tab
    And I open the "Media" tab
    And "play the newest stream of NASA" is heard
    Then the computer is told {"t": "recipe_run", "values": {"CHANNEL": "NASA"}}
    And I see the message "Running "Latest stream""

  Scenario: Typed, it runs too - and says which task it took, with a way to say no
    Given the computer remembers "Latest stream" with the blank "Which channel?" set to "THE NBX"
    And "play nbx" can only mean it, with "THE NBX"
    When I ask the computer "play nbx"
    Then the conversation reads "You taught it this"
    When the remembered task says "Done."
    And I tap the "#btnTalkFresh" control
    Then the computer is told {"t": "task", "request": "play nbx", "fresh": true}

  Scenario: Words that do not surely mean a remembered task run nothing
    Given the computer remembers "Latest stream" with the blank "Which channel?" set to "THE NBX"
    When I open the "AI" tab
    And I open the "Media" tab
    And "do not play nbx" is heard
    Then I see "You said"
    And the computer was not told "recipe_run"

  Scenario: Words that come with a link are shown ready to run, never run by themselves
    Given the computer remembers "Latest stream" with the blank "Which channel?" set to "THE NBX"
    And "play the newest stream of NASA" can only mean it, with "NASA"
    When the dashboard is opened by a link that says "play the newest stream of NASA"
    Then "#mv0" holds "NASA"
    And the computer was not told "recipe_run"
    When I tap the "#btnMineRun" control
    Then the computer is told {"t": "recipe_run", "values": {"CHANNEL": "NASA"}}

  Scenario: A computer that does not say which task was meant loses no words
    Given the computer remembers "Latest stream" with the blank "Which channel?" set to "THE NBX"
    And the computer never says which task is meant
    When I open the "AI" tab
    And I open the "Media" tab
    And "play nbx" is heard
    Then I see "You said"
    And the computer was not told "recipe_run"

  Scenario: Something open on the screen is not run over by a spoken task
    Given the computer remembers "Latest stream" with the blank "Which channel?" set to "THE NBX"
    And "play nbx" can only mean it, with "THE NBX"
    When I open the "AI" tab
    And I open the "Media" tab
    And a sheet is open
    And "play nbx" is heard
    Then I see the message "it is in the AI tab"
    And the computer was not told "recipe_run"

  # ---- waking the computer first (D-43) ------------------------------------------------------------------------------

  Scenario: Asked while the computer sleeps - it is woken over the cable, and then does it
    Given the computer is asleep and lets the board wake it
    When I ask the sleeping computer "play nbx"
    Then the conversation reads "Waking Studio"
    And the computer is woken over the cable
    When the computer's app answers again
    Then the computer was asked "play nbx"
    And the conversation no longer reads "Waking"

  Scenario: "Turn on my PC and ..." - the board does the first half, the computer gets the second
    Given the computer is asleep and lets the board wake it
    When I ask the sleeping computer "Turn on my PC, and then play the latest stream of NASA"
    Then the computer is woken over the cable
    When the computer's app answers again
    Then the computer was asked "play the latest stream of NASA"

  Scenario: "Turn on my PC and ..." when it is on already: straight to the second half
    When I ask the sleeping computer "wake up my computer and show my disk space"
    Then the computer was asked "show my disk space"
    And no wake was sent

  Scenario: Only "turn on my PC"
    Given the computer is asleep and lets the board wake it
    When I ask the sleeping computer "turn my pc on"
    Then the computer is woken over the cable
    When the computer's app answers again
    Then I see the message "Studio Mac is awake"
    And "#talkCard" is not on the screen

  Scenario: A computer that does not let the board wake it - what to do is said, and nothing is claimed
    Given the computer is asleep and refuses to be woken
    When I ask the sleeping computer "play nbx"
    Then the conversation comes to read "does not let this board wake it"
    And "Try again" is offered in the conversation

  Scenario: Off the cable, a computer the board has learned is called over the network
    Given the computer is off the cable but known on the network
    When I ask the sleeping computer "play nbx"
    Then the conversation reads "Waking Studio"
    And a wake packet went to it
    When the computer's app answers again
    Then the computer was asked "play nbx"

  Scenario: Stopped while it wakes - what was asked never runs
    Given the computer is asleep and lets the board wake it
    When I ask the sleeping computer "play nbx"
    And I tap the "#btnTalkStop" control
    Then the conversation reads "Stopped"
    When the computer's app answers again
    Then the computer was asked nothing

  Scenario: Awake, but its app is not running - nothing is woken
    Given the computer is awake and its app is closed
    When I ask the sleeping computer "play nbx"
    Then no wake was sent
    And "#talkCard" is not on the screen

  Scenario: The remembered tasks of a sleeping computer are not just missing
    Given the computer remembers "Latest stream" with the blank "Which channel?" set to "THE NBX"
    When I open the "AI" tab
    Then "#mineList" shows "Latest stream"
    Given the computer is asleep and lets the board wake it
    When I open the "Media" tab
    And I open the "AI" tab
    Then "#mineBox" shows "Studio Mac is asleep. Your remembered tasks are kept there."
    When I tap the "#btnMineWake" control
    And the computer's app answers again
    Then "#mineList" shows "Latest stream"

  # ---- real keys and a look at the screen (D-44) ---------------------------------------------------------------------

  Scenario: The AI has the board press keys, and hears that they were pressed
    When I ask the computer "make the video full screen"
    And the AI has the board press {"keys": "F"} and {"media": "volume_up"}
    Then the board was sent {"cmd": "press", "keys": "F"}
    And the board was sent {"cmd": "media", "key": "volume_up"}
    And the computer is told {"t": "pressed", "ok": true}

  Scenario: Keys pressed once stay pressed once when the phone comes back
    When I ask the computer "make the video full screen"
    And the AI has the board press {"keys": "F"} and {"keys": "ESC"}
    Then the computer is told {"t": "pressed", "ok": true}
    When the phone's line drops and comes back
    Then the board was sent {"cmd": "press", "keys": "F"} only once

  Scenario: A key the board does not know is told, and nothing after it is pressed
    When I ask the computer "x"
    And the AI has the board press {"keys": "CTRL+FOO"} and {"keys": "ESC"}
    Then the computer is told {"t": "pressed", "ok": false}
    And the board was not sent {"cmd": "press", "keys": "ESC"}

  Scenario: Paused on the board, the AI presses nothing
    When I ask the computer "x"
    And the AI is paused on the board
    And the AI has the board press {"keys": "F"} and {"keys": "ESC"}
    Then the computer is told {"t": "pressed", "ok": false}
    And the board was not sent {"cmd": "press", "keys": "F"}

  Scenario: The AI types a language no key makes - in its turn, between the keys
    Given the computer types what no key makes
    When I ask the computer "x"
    And the AI has the board do [{"keys": "CTRL+L"}, {"text": "வணக்கம் 🙂"}, {"keys": "ENTER"}]
    Then in this order: the board got {"cmd": "press", "keys": "CTRL+L"}, the computer typed text 1, the board got {"cmd": "press", "keys": "ENTER"}
    And the computer is told {"t": "pressed", "ok": true}

  Scenario: What the computer could not type is the end of it - no Enter after half a text
    Given the computer types what no key makes, but says "3 of 9 letters typed: another window came to the front"
    When I ask the computer "x"
    And the AI has the board do [{"text": "你好世界"}, {"keys": "ENTER"}]
    Then the computer is told {"t": "pressed", "ok": false, "text": "3 of 9 letters typed: another window came to the front"}
    And the board was not sent {"cmd": "press", "keys": "ENTER"}

  Scenario: The AI and a Companion from before this - nothing is half typed
    When I ask the computer "x"
    And the AI has the board do [{"text": "Hi 🙂"}, {"keys": "ENTER"}]
    Then the computer is told {"t": "pressed", "ok": false}
    And the computer was not told "press_insert"
    And the board was not sent {"cmd": "press", "keys": "ENTER"}

  Scenario: Pausing the AI reaches a text that is going in
    Given the computer types what no key makes, but says "held"
    When I ask the computer "x"
    And the AI has the board do [{"text": "мир"}]
    And the person pauses the AI on the board
    Then the computer is told {"t": "press_hold"}

  Scenario: Typing is shown as it will be typed, and asked about
    When I ask the computer "search for lofi"
    And the AI asks to press "type \"lofi beats\"" every time
    Then the conversation reads "Press these keys?"
    And the conversation reads "lofi beats"
    When I tap "Allow this once" in the conversation
    Then the computer is told {"t": "allow", "yes": true}

  Scenario: The screen is only seen after a yes that says what goes where
    When I ask the computer "is it playing?"
    And the AI asks to see the screen
    Then the conversation reads "see your screen?"
    And the conversation reads "A picture of the whole screen goes to Claude"
    When I tap "No" in the conversation
    Then the computer is told {"t": "allow", "yes": false}

  Scenario: A remembered task shows the keys it presses, and in which app
    Given the computer remembers a task that types and presses keys in "Spotify"
    When I open the "AI" tab
    And I tap "Play it" among the remembered tasks
    And I open what it does
    Then "#sheet" shows "press CTRL+L"
    And "#sheet" shows "type "$SONG""
    And "#sheet" shows "in Spotify"
    When I type "Evening" into "#mineName"
    And I tap the "#btnMineSave" control
    Then the keys are still in what the computer remembers

  Scenario: The card says which app the keys are for
    When I ask the computer "search for lofi"
    And the AI asks to press keys in "Spotify"
    Then the conversation reads "only while Spotify is in front"

  # ---- a remembered task grows (D-46) --------------------------------------------------------------------------------

  Scenario: Something is added to a remembered task from its page, and the same task is updated
    Given the computer remembers "Latest stream" with the blank "Which channel?" set to "THE NBX"
    When I open the "AI" tab
    And I tap "Latest stream" among the remembered tasks
    And I open what it does
    And I type "and also set the volume to 30" into "#mineChange"
    And I tap the "#btnMineChange" control
    Then the computer is told {"t": "recipe_change", "id": "r1", "text": "and also set the volume to 30"}
    And the conversation reads "A change to "Latest stream""
    When Claude runs "Do it with the volume" and it works
    And Claude says "Playing, at volume 30."
    And I tap the "#btnTalkKeep" control
    And Claude writes it down as "Stream at 30" with the blank "Which channel?" set to "THE NBX"
    Then the conversation reads "Update "Latest stream"?"
    When I tap the "#btnKeep" control
    Then the computer remembers "Latest stream"
    And the conversation reads "Updated "Latest stream""

  Scenario: Added right after a run - and kept beside the old one
    Given the computer remembers "Latest stream" with the blank "Which channel?" set to "THE NBX"
    When I open the "AI" tab
    And I tap "Latest stream" among the remembered tasks
    And I tap the "#btnMineRun" control
    And the remembered task says "Playing."
    And I type "make it full screen too" into "#talkMore"
    And I tap the "#btnTalkSend" control
    Then the computer is told {"t": "more", "text": "make it full screen too"}
    When Claude runs "Full screen" and it works
    And Claude says "Done, full screen."
    And I tap the "#btnTalkKeep" control
    And Claude writes it down as "Stream, full screen" with the blank "Which channel?" set to "THE NBX"
    And I tap the "#btnKeepNew" control
    Then the computer remembers both "Latest stream" and "Stream, full screen"

  Scenario: Nothing typed - nothing is asked
    Given the computer remembers "Latest stream" with the blank "Which channel?" set to "THE NBX"
    When I open the "AI" tab
    And I tap "Latest stream" among the remembered tasks
    And I open what it does
    And I tap the "#btnMineChange" control
    Then the computer was not told "recipe_change"

  Scenario: Something still arrives for a conversation that was just closed - nothing breaks, nothing comes back
    When I ask the computer "open the calendar"
    And Claude says "It is open."
    And I tap the "#btnTalkClose" control and more arrives for it at that moment
    Then "#talkCard" is not on the screen
    And the page had no error

  # ---- another AI app through the same hands (D-48) ------------------------------------------------------------------

  Scenario: Another AI app is shown by its own name, asked about like Claude, and its end is said
    Given another AI app "Cursor" is using the computer
    When I open the "AI" tab
    Then "#talkWho" shows "Cursor"
    And the conversation reads "Cursor is using this computer"
    When the AI asks to see the screen
    Then the conversation reads "May Cursor see your screen?"
    And the conversation reads "goes to Cursor"
    When I tap "No" in the conversation
    Then the computer is told {"t": "allow", "yes": false}
    When Claude runs "Look around" and it works
    Then "#btnTalkKeep" is not on the screen
    When the other AI app is done
    Then the conversation reads "It is done here"

  Scenario: A question settled in the AI app itself is not left standing on the phone
    Given another AI app "Cursor" is using the computer
    When I open the "AI" tab
    And the AI asks to see the screen
    And the question is settled somewhere else
    Then the conversation no longer reads "May Cursor see your screen?"

  # ---- seen on the owner's iPhone, 2026-12-23 ------------------------------------------------------------------------

  Scenario: The mark of a finished step is a new one, not the turning one in another dress
    When I ask the computer "open the calendar"
    And a step is running
    And its mark is remembered
    And the step works
    Then its mark is another element that does not turn

  Scenario: The old choice about read-only steps is gone when the computer judges each command itself
    When I open the "AI" tab
    And I type "tell me a joke" into "#taskAsk"
    Then "#btnTaskAsk" is on the screen
    And "#tAskAuto" is not on the screen

  Scenario: The page begins on the AI tab - the remembered tasks and the running conversation are there without a tap
    Given the computer remembers "Latest stream" with the blank "Which channel?" set to "THE NBX"
    And another AI app "Cursor" is using the computer
    When the dashboard is opened anew on its AI tab
    Then "#mineList" shows "Latest stream"
    And the conversation reads "Cursor is using this computer"

  Scenario: "Play nbx" and Enter plays
    Given the computer remembers "Latest stream" with the blank "Which channel?" set to "THE NBX"
    And "play nbx" can only mean it, with "THE NBX"
    When I open the "AI" tab
    Then "#mineList" shows "Latest stream"
    When I type "play nbx" into "#taskAsk"
    And I press Enter in "#taskAsk"
    Then the computer is told {"t": "recipe_run", "values": {"CHANNEL": "THE NBX"}}

  Scenario: Enter on words that match but do not surely mean a task runs nothing
    Given the computer remembers "Latest stream" with the blank "Which channel?" set to "THE NBX"
    When I open the "AI" tab
    Then "#mineList" shows "Latest stream"
    When I type "ip address" into "#taskAsk"
    And I press Enter in "#taskAsk"
    Then the computer was not told "recipe_run"

  Scenario Outline: The AI tab asks the computer for its remembered tasks once, however it was reached
    Given the computer remembers "Latest stream" with the blank "Which channel?" set to "THE NBX"
    When <the tab is reached>
    Then "#mineList" shows "Latest stream"
    And the computer was told "recipes" exactly once

    Examples:
      | the tab is reached                               |
      | the dashboard is opened anew on its AI tab       |
      | I open the "AI" tab as soon as the page is there |

  Scenario: Without a PIN the board opens no way to the computer, and the AI tab does not keep trying
    Given the computer remembers "Latest stream" with the blank "Which channel?" set to "THE NBX"
    And the board has no access PIN
    When the dashboard is opened anew on its AI tab, never signed in
    Then the computer was not told "recipes"

  Scenario: The computer closed the conversation while the phone slept - said as it is, not as a computer out of reach
    When I ask the computer "what time is it"
    And Claude says "It is late."
    And the computer forgets the conversation and the phone's line drops
    Then the conversation reads "This conversation is closed on the computer"
    And the conversation reads "It is late."
    And the conversation no longer reads "does not answer"

  Scenario: The computer was out of reach for long - when it is back, so is the conversation
    When I ask the computer "what time is it"
    And the computer stays out of reach until the phone gives up
    Then the conversation reads "The computer does not answer just now"
    When the computer can be reached again, having said "It is late."
    And I open the "Media" tab
    And I open the "AI" tab
    Then the conversation reads "It is late."
    And the conversation no longer reads "does not answer"
    And the conversation has the request "what time is it" once

  Scenario: Stop stays in reach while a long conversation works
    When I ask the computer "tidy up"
    And the conversation grows far longer than the screen and goes on working
    Then Stop can be tapped without scrolling
    When I tap "Stop"
    Then the computer is told {"t": "stop"}

  Scenario: The page follows the conversation for somebody at its end
    When I ask the computer "tidy up"
    And 25 steps come one after the other
    Then the newest step is in view

  Scenario: Somebody who scrolled up to read is left there
    When I ask the computer "tidy up"
    And 25 steps come one after the other
    And I scroll up to the first step
    And 3 steps come one after the other
    Then the first step is still in view

  Scenario: Asked before the page knows the conversation before - its answer is never taken for the new one
    # On the real board, 2026-12-24: "how many cores?" - "it is there", the answer to the request before.
    When I ask the computer "what time is it"
    And Claude says "It is late."
    And the computer is slow to say what the conversation before was
    And I ask the computer "how many cores"
    And Claude says "It has 11."
    Then the conversation reads "It has 11."
    And "It is late." was never shown, not even for a moment
    And the conversation has the request "how many cores" once

  Scenario: The same with a remembered task
    Given the computer remembers "Latest stream" with the blank "Which channel?" set to "THE NBX"
    When I ask the computer "what time is it"
    And Claude says "It is late."
    And the computer is slow to say what the conversation before was
    And I tap "Latest stream" among the remembered tasks
    And I tap "Run it" on its sheet
    Then the conversation reads "Latest stream"
    And "It is late." was never shown, not even for a moment

  Scenario: The late answer is about the conversation that is open already - nothing appears twice
    When I ask the computer "what time is it"
    And the computer is slow to say what the conversation before was
    And it says so only after the next request has begun
    And I ask the computer "how many cores"
    And Claude runs "Count them" and it works
    And the late answer arrives now
    Then "Count them" is in the conversation once
    And the conversation has the request "how many cores" once

  Scenario: Two looks at once show the conversation once
    When I ask the computer "what time is it"
    And Claude says "It is late."
    And the computer is slow to say what the conversation before was
    And the page looks for the conversation a second time
    And the late answer arrives now
    Then the conversation has the request "what time is it" once
    And "It is late." is in the conversation once
    When Claude says "Later still."
    Then "Later still." is in the conversation once

  Scenario: The app was started again and counts its conversations from one - a new request begins an empty page
    When I ask the computer "what time is it"
    And Claude says "It is late."
    And the app is started again, with nothing kept
    Then the conversation reads "This conversation is closed on the computer"
    When I ask the computer "how many cores"
    And Claude says "It has 11."
    Then the conversation reads "It has 11."
    And the conversation no longer reads "It is late."
    And the conversation has the request "how many cores" once

  Scenario: From another tab, Show goes back to the conversation
    When I ask the computer "look at everything"
    And I open the "Media" tab
    And I tap the "#btnTalkGo" control
    Then "#talkCard" is on the screen
    And "#talkBar" is not on the screen

  Scenario: A question is answered with Enter
    When I ask the computer "rename it"
    And Claude asks "Its new name?" with "A" or "B"
    And I answer "Holiday plans" with Enter
    Then the computer is told {"t": "answer", "text": "Holiday plans"}

  Scenario: Enter without an answer sends nothing
    When I ask the computer "rename it"
    And Claude asks "Its new name?" with "A" or "B"
    And I answer "" with Enter
    Then I see the message "Type your answer"
    And the computer was not told "answer"

  Scenario: More can be said with the voice, from the conversation itself
    Given the computer can turn voice into text
    When I ask the computer "look at everything"
    And Claude says "All of it is fine."
    And I tap the microphone in the conversation
    Then the voice page of the computer opens

  Scenario: Out of reach for some seconds - it is tried again, and the conversation is back without a tap
    When I ask the computer "what time is it"
    And the computer cannot be reached
    And the phone has tried once in vain
    And the computer can be reached again, having said "It is late."
    Then the conversation comes to read "It is late."
    And the conversation has the request "what time is it" once

  Scenario: Out of reach every time - it is said, and the request stays readable
    When I ask the computer "what time is it"
    And the computer cannot be reached
    Then the conversation comes to read "The computer does not answer just now"
    And the conversation has the request "what time is it" once

  Scenario: Two computers sleep off the cable - the person says which one, and only that one is called
    Given the computer is off the cable but known on the network
    And a second computer "Kitchen PC" is known on the network too
    When I ask the sleeping computer "play nbx"
    Then I see "Which computer?"
    And no wake was sent
    When I choose the computer "Kitchen PC"
    Then the conversation reads "Waking Kitchen PC"
    And a wake packet went only to "Kitchen PC"

  Scenario: Off the cable and never seen on the network - it is said that the board cannot reach it
    Given the computer is off the cable and the board never learned it
    When I ask the sleeping computer "play nbx"
    Then the conversation comes to read "The board cannot reach Studio Mac"
    And "Try again" is offered in the conversation
    And no wake was sent

  Scenario: "Turn on my PC" when nothing sleeps that could be woken
    Given the computer is awake and its app is closed
    When I ask the sleeping computer "turn on my pc"
    Then I see "The board sees no computer asleep that it could wake."
    And no wake was sent

  Scenario: The board does not know which computer it is on - nothing is asked anywhere
    Given the board does not know its computer yet
    When I ask the sleeping computer "play nbx"
    Then I see "The board does not know which computer this is yet"
    And the computer was asked nothing

  Scenario: A changed task without a name is not kept, and the reason is said
    Given the computer remembers "Latest stream" with the blank "Which channel?" set to "THE NBX"
    When I open the "AI" tab
    And I tap "Latest stream" among the remembered tasks
    And I open what it does
    And I empty its name
    And I tap the "#btnMineSave" control
    Then I see the message "Not saved"
    And the computer remembers "Latest stream"

  Scenario: A remembered task is tapped, but the computer's app is not running
    Given the computer remembers "Latest stream" with the blank "Which channel?" set to "THE NBX"
    When I open the "AI" tab
    And I tap "Latest stream" among the remembered tasks
    And the computer's app is closed now
    And I tap the "#btnMineRun" control
    Then I see the message "HID-Fi Companion is not running on the computer"

  Scenario: What was made cannot be kept without a name - the reason is said
    When I ask the computer "play the newest stream"
    And Claude runs "Find it" and it works
    And Claude says "It plays."
    And I tap the "#btnTalkKeep" control
    And Claude writes it down as "Latest stream" with the blank "Which channel?" set to "THE NBX"
    And I leave its name empty
    And I tap the "#btnKeep" control
    Then I see the message "Not kept"
    And the computer remembers nothing
    When I tap the "#btnKeepNot" control
    Then the conversation no longer reads "Keep this task?"

  Scenario: A Windows computer that refuses to be woken - where to allow it is said
    Given the board is plugged into a Windows computer now
    And the computer is asleep and refuses to be woken
    When I ask the sleeping computer "play nbx"
    Then the conversation comes to read "Power Management"

  Scenario: A remembered task the computer does not take - said, never silent
    Given the computer remembers "Latest stream" with the blank "Which channel?" set to "THE NBX"
    When I open the "AI" tab
    And I tap "Latest stream" among the remembered tasks
    And the computer turns everybody away
    And I tap the "#btnMineRun" control
    Then I see the message "The computer did not start it - try again"

  # On the owner's iPhone, 2026-12-24: the list is under the conversation, and the answer came where nobody looked.
  Scenario Outline: What a remembered task answers is where the person looks, also when they were far down the list
    Given the computer remembers "Latest stream" with the blank "Which channel?" set to "THE NBX"
    When I ask the computer "look at everything"
    And Claude says "All of it is fine."
    And I open "Latest stream" with the conversation scrolled out of sight
    And I <do> it
    Then the request of the conversation is in sight

    Examples:
      | do     |
      | run    |
      | change |

  Scenario: The button under a field does not touch it
    Given the computer remembers "Latest stream" with the blank "Which channel?" set to "THE NBX"
    When I open the "AI" tab
    And I tap "Latest stream" among the remembered tasks
    And I open what it does
    Then there is room between "#mineChange" and "#btnMineChange"

  # Also from the iPhone: after a reload the card stood there again, and a tap would have made a second one.
  Scenario: A task that was kept is not offered again when the page is opened anew
    When I ask the computer "play the newest stream"
    And Claude runs "Find it" and it works
    And Claude says "It plays."
    And I tap the "#btnTalkKeep" control
    And Claude writes it down as "Latest stream" with the blank "Which channel?" set to "THE NBX"
    And I tap the "#btnKeep" control
    Then the conversation reads "Kept as "Latest stream""
    When I reload the dashboard
    And I open the "AI" tab
    Then the conversation reads "Kept as "Latest stream""
    And the conversation no longer reads "Keep this task?"
    And "#btnTalkKeep" is not on the screen

  Scenario: An addition that waits for a yes still updates the same task when the page is opened anew
    Given the computer remembers "Latest stream" with the blank "Which channel?" set to "THE NBX"
    When I open the "AI" tab
    And I tap "Latest stream" among the remembered tasks
    And I open what it does
    And I type "and also set the volume to 30" into "#mineChange"
    And I tap the "#btnMineChange" control
    And Claude says "Playing, at volume 30."
    And Claude writes it down as "Stream at 30" with the blank "Which channel?" set to "THE NBX"
    And I reload the dashboard
    And I open the "AI" tab
    Then the conversation reads "Update "Latest stream"?"

  Scenario: A Mini was asked for something on the computer: the page that is open anywhere shows the question
    When I open the "Media" tab
    And somebody asks at a Mini "clean my desktop"
    Then "#talkBar" is on the screen
    When the AI of that task asks "Which folder?" with "The old one" or "Both"
    Then the bar says "needs an answer from you"
    And all of it can be read on a small phone, with room to what is below it
    When I open the "AI" tab
    And I tap "Both" in the conversation
    Then the computer is told {"t": "answer", "text": "Both"}

  Scenario: A task from a Mini takes the place of a conversation that is over
    When I ask the computer "show my disk space"
    And Claude says "Plenty."
    And the conversation ends and its line is closed
    And somebody asks at a Mini "clean my desktop"
    Then the conversation reads "clean my desktop"
    And the conversation does not read "show my disk space"

  Scenario: A Mini's task on a conversation that is over and still the newest: nothing is shown twice, nothing is lost
    When I ask the computer "show my disk space"
    And Claude says "Plenty."
    And the conversation ends and its line is closed
    And the board says that a Mini was asked for something
    Then the conversation reads "show my disk space" once
    And the conversation reads "Plenty."
