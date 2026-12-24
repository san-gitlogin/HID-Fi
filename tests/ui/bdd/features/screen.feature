Feature: Screen - seeing the computer's own picture
  The HID-Fi Companion app on the computer streams its screen straight to the
  dashboard; the board only pairs it and hands out a one-use ticket. These run
  against the board model and a stand-in computer (tests/support/fake_pc.py)
  that streams a real WebRTC picture.

  Scenario: Nothing to show until a computer is paired
    Given the dashboard is open and signed in with "4826"
    When I open the "Screen" tab
    Then the screen says "See a computer’s screen here"
    And "#scrList" contains "Install HID-Fi Companion"
    And "#scrList" contains "Tap Pair here"
    And the trackpad is in the Screen tab

  # Found by a person: the tab showed a link to GitHub and nothing else, so a
  # first-time user had no idea what to do - and a phone on the board's own
  # WiFi cannot open GitHub. The steps are on the board, for this computer's OS.
  Scenario: With no computer yet, the steps are here, for this computer's OS
    Given the board is plugged into a Mac computer
    And the board is on the home WiFi
    And the dashboard is open and signed in with "4826"
    When I open the "Screen" tab
    Then "#scrList" contains "Download for Mac"
    And "#scrList" does not contain "join the board to your home WiFi"
    When I choose "Windows" in the install steps
    Then "#scrList" contains "install-windows.ps1"
    When I tap the copy button in the install steps
    Then I see the message "Copied"
    When I choose "Linux" in the install steps
    Then "#scrList" contains "install-linux.sh"

  Scenario: A board not on the home WiFi says to join it first
    Given the dashboard is open and signed in with "4826"
    When I open the "Screen" tab
    Then "#scrList" contains "First, join the board to your home WiFi"
    When I tap the "#scrToNet" control
    Then the "Settings" tab is shown

  Scenario: Without an access PIN no screen is shared
    Given the board has no access PIN
    And the dashboard is open
    When I open the "Screen" tab
    Then the screen says "Set an access PIN to share screens"
    When I tap the "#scrToSetup" control
    Then the "Settings" tab is shown
    And the trackpad is back in the Trackpad tab

  Scenario: Pairing a computer with the code it shows
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is asking to pair
    When I open the "Screen" tab
    Then "#scrList" contains "wants to share its screen"
    When I tap "Pair" for "Studio PC"
    Then the board receives {"cmd": "companion_pair"}
    When "Studio PC" shows its pairing code
    And I type the code "Studio PC" shows
    And I confirm the code for "Studio PC"
    Then I see the message "Paired with Studio PC"
    And "#scrList" contains "Studio PC"

  Scenario: A wrong code says how many tries are left, Enter confirms
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is asking to pair
    When I open the "Screen" tab
    And I tap "Pair" for "Studio PC"
    And "Studio PC" shows its pairing code
    And I type a wrong code for "Studio PC" and press Enter
    Then "#scrList" contains "2 tries left"

  Scenario: A code that is too short is caught before it is sent
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is asking to pair
    When I open the "Screen" tab
    And I tap "Pair" for "Studio PC"
    And "Studio PC" shows its pairing code
    And I type "123" as the code for "Studio PC"
    And I confirm the code for "Studio PC"
    Then "#scrList" contains "The code has six digits"

  Scenario: Typing the code before the computer shows it
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is asking to pair
    When I open the "Screen" tab
    And I tap "Pair" for "Studio PC"
    And I type "123456" as the code for "Studio PC"
    And I confirm the code for "Studio PC"
    Then "#scrList" contains "has not shown its code yet"

  Scenario: Three wrong codes end the attempt
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is asking to pair
    When I open the "Screen" tab
    And I tap "Pair" for "Studio PC"
    And "Studio PC" shows its pairing code
    And I type a wrong code for "Studio PC" and press Enter
    And I type a wrong code for "Studio PC" and press Enter
    And I type a wrong code for "Studio PC" and press Enter
    Then I see the message "Wrong code three times"
    And "#scrList" contains "Three wrong codes"
    When I tap "Dismiss" for "Studio PC"
    Then the board receives {"cmd": "companion_unpair"}

  Scenario: Not now turns a request away
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is asking to pair
    When I open the "Screen" tab
    And I tap "Not now" for "Studio PC"
    Then the board receives {"cmd": "companion_unpair"}
    And "#scrList" does not contain "Studio PC"

  Scenario: A request is announced on whatever tab is open
    Given the dashboard is open and signed in with "4826"
    When a computer "Studio PC" asks to pair now
    Then I see the message "Studio PC wants to share its screen"

  Scenario: Watching a paired computer
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live
    And "#scrList" contains "on screen"
    And the trackpad is in the Screen tab

  Scenario: Zooming with the buttons, a pinch, a double tap and Ctrl+wheel
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live
    When I tap the "#scrIn" control
    Then the screen is zoomed to 150%
    When I drag the zoomed picture
    And I tap the "#scrOut" control
    Then the screen fits
    When I pinch outwards on the screen
    Then the screen is zoomed in
    When I tap the "#scrFit" control
    Then the screen fits
    When I double tap the screen
    Then the screen is zoomed to 250%
    When I double tap the screen
    Then the screen fits
    When I hold Ctrl and scroll up on the screen
    Then the screen is zoomed in

  # Seen live: zoomed into the picture, a sideways pan changed tab and took the
  # picture away. While a screen is watched - fitted, zoomed, docked, floating,
  # alone on a screen, on the wall - no gesture on it, on its frame or on the
  # trackpad and keyboard beside it changes tab.
  Scenario Outline: While a screen is shown, no gesture on it or beside it changes tab
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live
    When I <gesture> <direction> on "<surface>"
    Then the "Screen" tab is still shown
    And the screen shows "Studio PC" live

    Examples:
      | gesture               | direction | surface    |
      | flick                 | left      | #scrStage  |
      | flick                 | right     | #scrStage  |
      | pan two fingers       | left      | #scrStage  |
      | pan two fingers       | right     | #scrStage  |
      | swipe three fingers   | left      | #scrStage  |
      | pinch out             | left      | #scrStage  |
      | pinch in              | right     | #scrStage  |
      | double tap then flick | left      | #scrStage  |
      | double tap then flick | right     | #scrStage  |
      | hold then drag        | left      | #scrStage  |
      | hold then drag        | right     | #scrStage  |
      | drag slowly           | left      | #scrStage  |
      | flick                 | left      | #scrBadge  |
      | flick                 | right     | #scrBadge  |
      | flick                 | left      | #scrTools  |
      | flick                 | right     | #scrTools  |
      | flick                 | left      | #padarea       |
      | flick                 | right     | #padarea       |
      | pan two fingers       | left      | #padarea       |
      | swipe three fingers   | right     | #padarea       |
      | pinch out             | left      | #padarea       |
      | hold then drag        | left      | #padarea       |
      | double tap then flick | right     | #padarea       |

  Scenario Outline: Zoomed in, a sideways pan moves the picture, never the tab
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live
    When I tap the "#scrIn" control
    And I tap the "#scrIn" control
    And I note where the picture is
    And I <gesture> <direction> on "#scrStage"
    Then the "Screen" tab is still shown
    And the picture has moved
    And the screen shows "Studio PC" live

    Examples:
      | gesture         | direction |
      | flick           | left      |
      | flick           | right     |
      | drag slowly     | left      |
      | hold then drag  | right     |

  Scenario: While a screen is shown, a flick anywhere on its tab stays on it
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live
    When I flick left across empty space
    Then the "Screen" tab is still shown
    When I flick right across empty space
    Then the "Screen" tab is still shown
    And the screen shows "Studio PC" live

  Scenario: With nothing being watched, a flick on the Screen tab still changes tab
    Given the dashboard is open and signed in with "4826"
    When I open the "Screen" tab
    And I flick left across empty space
    Then the "Keyboard" tab is shown

  Scenario: The keyboard beside the picture keeps its gestures
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live
    When I tap the "#btnDeck" control
    And I flick left on "#kbd2"
    And I pan two fingers right on "#kbd2"
    And I hold then drag left on "#kbd2"
    Then the "Screen" tab is still shown
    And the screen shows "Studio PC" live

  Scenario Outline: Watching on a tablet or a phone on its side, nothing on the tab changes it
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    When the window is <width> by <height>
    And I open the "Screen" tab
    Then the screen shows "Studio PC" live
    When I try every tab-changing gesture on every surface that handles its own touches
    Then the "Screen" tab was never left
    And the screen shows "Studio PC" live

    Examples:
      | width | height |
      | 390   | 844    |
      | 844   | 390    |
      | 568   | 320    |
      | 820   | 1180   |
      | 1180  | 820    |

  Scenario: Floating over another tab, gestures on the picture stay with the picture
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live
    When I tap the "#scrPop" control
    And I open the "Session" tab
    And I flick left on "#scrStage"
    And I pan two fingers right on "#scrStage"
    And I pinch out left on "#scrStage"
    Then the "Session" tab is still shown
    And the floating window is shown, still live
    # Moving between tabs while it floats is what floating is for.
    When I flick left across empty space
    Then the "Settings" tab is shown
    And the floating window is shown, still live

  Scenario: Watching alone on a screen, gestures on the picture never leave it
    Given "Studio PC" is paired and running and this screen opens "#watch"
    Then the screen shows "Studio PC" live
    When I flick left on "#scrStage"
    And I flick right on "#scrStage"
    And I pan two fingers left on "#scrStage"
    And I pinch out right on "#scrStage"
    Then the watch view is still shown
    And the screen shows "Studio PC" live

  Scenario: On the wall, gestures on the monitors never leave it
    Given a computer "Studio PC" with 3 displays is paired and running, and this screen opens "#wall"
    Then the wall shows 3 monitors, all live
    When I flick left on "#wallGrid"
    And I flick right on "#wallGrid"
    And I pan two fingers left on "#wallGrid"
    Then the wall is still shown
    And the wall shows 3 monitors, all live

  # Seen live: a board moved from a Windows laptop to a Mac by its COM cable
  # only. Its dashboard listed the old laptop "not running" and never said
  # that its USB port - the one a computer is controlled and watched through -
  # was in no computer at all.
  Scenario: A board whose USB port is in no computer says which port to plug in
    Given the board's USB port is not plugged into any computer
    And the dashboard is open and signed in with "4826"
    And a computer "Old Laptop" is paired and running
    When I open the "Screen" tab
    Then I see "This board’s USB port is not in a computer"
    And I see "plug the port marked USB (not COM) into it"
    When the board's USB port is plugged into a computer
    Then the board does not say its USB port is out

  # Seen live: in the tab, the name and fps sat over the top left of the
  # picture and the buttons over the bottom right, hiding what was under them.
  # Like a window: a slim title bar above, a slim toolbar below, nothing over it.
  Scenario Outline: Nothing covers the picture, on any screen, either way up
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    When the window is <width> by <height>
    And I open the "Screen" tab
    Then the screen shows "Studio PC" live
    And the name and frame rate are in the title bar above the picture
    And nothing covers the picture

    Examples:
      | width | height |
      | 390   | 844    |
      | 844   | 390    |
      | 320   | 568    |
      | 568   | 320    |
      | 820   | 1180   |
      | 1180  | 820    |
      | 1400  | 900    |
      | 1920  | 1080   |
      | 700   | 1000   |

  Scenario: A portrait monitor gets a tall picture, not a strip in a wide box
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running, its screen 360 by 640
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live
    And the picture is far taller than a 16:10 box would let it be
    And nothing covers the picture

  Scenario: Floating the picture over other tabs
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live
    When I tap the "#scrPop" control
    And I open the "Media" tab
    Then the floating window is shown, still live
    And the floating window is inside the screen
    And the frame rate is in the floating window's title bar, not over the picture
    And the trackpad is back in the Trackpad tab
    When I drag the floating window by its title
    Then the floating window is inside the screen
    When I resize the floating window
    Then the floating window is inside the screen
    When I tap the "#scrFMin" control
    Then "#scrFloat" is minimised
    When I tap the "#scrFMin" control
    Then "#scrFloat" is not minimised
    When I tap the "#scrFDock" control
    Then the "Screen" tab is shown
    And the screen shows "Studio PC" live

  Scenario: The floating window keeps its place, and docks back from the tab
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    When I open the "Screen" tab
    And I tap the "#scrPop" control
    Then "#scrHole" contains "floating window"
    When I tap the "#scrHoleDock" control
    Then the floating window is closed

  Scenario: Closing the floating window stops the picture
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live
    When I tap the "#scrPop" control
    And I open the "Media" tab
    And I tap the "#scrFClose" control
    Then the floating window is closed
    And "Studio PC" sees the viewer leave

  Scenario: Leaving the tab stops the picture, coming back starts it
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live
    When I open the "Media" tab
    Then "Studio PC" sees the viewer leave
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live

  Scenario: A computer whose app is not running
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired but not running
    When I open the "Screen" tab
    Then the screen says "Studio PC is not reachable"
    And "#scrList" contains "not running"

  Scenario: Six screens already watching, and joining when one closes
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    And "Studio PC" turns viewers away with "busy"
    When I open the "Screen" tab
    Then the screen says "Studio PC is already on six screens"
    When "Studio PC" has room again
    Then the screen shows "Studio PC" live

  Scenario: A certificate the board did not vouch for is refused
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    And someone in the middle answers for "Studio PC"
    When I open the "Screen" tab
    Then the screen says "Stopped for your safety"

  Scenario: The board unplugged from the computer
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live
    When the board is unplugged from "Studio PC"
    Then the screen says "HID-Fi is not plugged into Studio PC"

  Scenario: The computer cannot be reached
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    And "Studio PC" turns viewers away with "unreachable"
    When I open the "Screen" tab
    Then the screen says "Cannot reach Studio PC"

  Scenario: Two computers, choosing one
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    And a computer "Den Laptop" is paired and running
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live
    When I tap "Show" for "Den Laptop"
    Then the screen shows "Den Laptop" live

  Scenario: Two computers and no choice made yet
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    And a computer "Den Laptop" is paired and running
    When I reload the dashboard
    And I open the "Screen" tab
    Then the screen says "Choose a computer below"

  Scenario: Removing a computer
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    When I open the "Screen" tab
    And I will answer "yes" to the next question
    And I tap "Remove" for "Studio PC"
    Then a confirmation asking "Its screen can no longer be shown here" was shown
    And the board receives {"cmd": "companion_unpair"}
    And the screen says "See a computer’s screen here"

  Scenario: The computer's app is not listening
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired but its app refuses connections
    When I open the "Screen" tab
    Then the screen says "Cannot reach Studio PC"

  # ---- Watch only: the picture alone on a screen that just watches ------------------------

  Scenario: A screen that only watches
    Given "Studio PC" is paired and running and this screen opens "#watch"
    Then the screen shows "Studio PC" live
    And the dashboard is hidden behind the picture
    And "#watchName" reads "Studio PC"
    And the trackpad is back in the Trackpad tab
    When I tap the "#watchExit" control
    Then the "Screen" tab is shown
    And the screen shows "Studio PC" live

  Scenario: Opening the screen on its own from the Screen tab
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    When I open the "Screen" tab
    And I open the screen on its own
    Then a new window opens at "#watch"

  Scenario: The bar fades from a live picture and comes back on a touch
    Given "Studio PC" is paired and running and this screen opens "#watch"
    Then the screen shows "Studio PC" live
    When 4 seconds pass with nothing touched
    Then the watch bar is hidden
    When I touch the picture
    Then the watch bar is shown

  Scenario: Full screen, and zooming from a keyboard
    Given "Studio PC" is paired and running and this screen opens "#watch"
    Then the screen shows "Studio PC" live
    When I tap the "#watchFs" control
    Then the page is full screen
    When I tap the "#watchFs" control
    Then the page is not full screen
    When I press "+" on the keyboard
    Then the picture is zoomed in
    When I press "0" on the keyboard
    Then the picture fits the screen
    When I press "F" on the keyboard
    Then the page is full screen

  Scenario: Choosing between two computers while only watching
    Given "Studio PC" and "Den Laptop" are paired and running and this screen opens "#watch"
    Then the screen says "Choose a computer"
    When I tap the "#watchPick2" control
    And I choose "Den Laptop" in the list
    Then the screen shows "Den Laptop" live
    When I tap the "#watchWho" control
    Then the dialog "Choose a computer" is open

  Scenario: Only watching with nothing paired yet
    Given nothing is paired and this screen opens "#watch"
    Then the screen says "Set it up first on the dashboard’s Screen tab"

  Scenario: The install guide is one tap away
    Given the dashboard is open and signed in with "4826"
    When I open the "Screen" tab
    And I open the install guide from "#scrGuide"
    Then the install guide opens on GitHub

  # The owner asked: what about 3-4 monitors? Each viewer picks any of them.
  Scenario: A computer with several displays shows any of them
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" with 3 displays is paired and running
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live
    And there is a display button
    And "#scrBadge" contains "Built-in display"
    When I tap the "#scrDisp" control
    Then the dialog "Choose the display" is open
    And "#sheet" contains "main display"
    And "#sheet" contains "2560 × 1440"
    When I choose "Display 2" in the display list
    Then "Studio PC" was asked to show display 2
    And "#scrBadge" contains "Display 2"

  Scenario: One display, no display button
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live
    And there is no display button

  Scenario: The display being watched is unplugged: the main one, and a message
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" with 3 displays is paired and running
    When I open the "Screen" tab
    And I tap the "#scrDisp" control
    And I choose "Display 3" in the display list
    Then "#scrBadge" contains "Display 3"
    When display 3 is unplugged from "Studio PC"
    Then I see the message "Display 3 is not connected"
    And "#scrBadge" contains "Built-in display"
    And the screen shows "Studio PC" live

  Scenario: The display chosen is chosen again next time
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" with 3 displays is paired and running
    When I open the "Screen" tab
    And I tap the "#scrDisp" control
    And I choose "Display 2" in the display list
    Then "Studio PC" was asked to show display 2
    When I reload the dashboard
    And I open the "Screen" tab
    Then the screen shows "Studio PC" live
    And "#scrBadge" contains "Display 2"

  # Found by a person: a phone left idle, then woken, asked for the PIN again,
  # signed in - and never showed the paired MacBook again until a reload. The
  # ticket request made while the phone was away never got an answer, and the
  # Screen tab waited for it forever.
  Scenario: After the phone sleeps and signs in again, the paired computer shows by itself
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live
    When the phone sleeps, and the board forgets its sign-in
    And the phone wakes up
    And I enter the PIN "4826"
    Then the screen shows "Studio PC" live

  Scenario: A ticket request lost with the connection is asked again
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    And the board will not answer the next screen ticket
    When I open the "Screen" tab
    And the board drops the connection
    Then the screen shows "Studio PC" live

  # Found on the real board: with one computer already paired, pairing a second
  # left the Screen tab on neither - the one just paired is the one wanted.
  Scenario: The computer just paired is the one shown, even beside another
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    And a computer "Den Laptop" is asking to pair
    When I open the "Screen" tab
    And I tap "Pair" for "Den Laptop"
    And "Den Laptop" shows its pairing code
    And I type the code "Den Laptop" shows
    And I confirm the code for "Den Laptop"
    Then I see the message "Paired with Den Laptop"
    And the Screen tab is on "Den Laptop"

  Scenario: The setup steps say what each OS will ask, and what to choose
    Given the board is plugged into a Mac computer
    And the dashboard is open and signed in with "4826"
    When I open the "Screen" tab
    Then "#scrList" contains "Screen Recording"
    And "#scrList" contains "Quit & Reopen"
    When I choose "Windows" in the install steps
    Then "#scrList" contains "administrator approval"
    And "#scrList" contains "Private"
    When I choose "Linux" in the install steps
    Then "#scrList" contains "X11"

  Scenario: A paired computer that is not running says where its app is, on its OS
    Given the board is plugged into a Windows computer
    And the dashboard is open and signed in with "4826"
    And a computer "Den Laptop" is paired but not running
    When I open the "Screen" tab
    Then the screen says "Den Laptop is not reachable"
    And the screen says "Start menu"

  # Seen live: the Mac's Screen Recording switch looked on (left from an older
  # build) while macOS refused this one; viewers sat at 0 fps with no word why.
  Scenario: A computer not allowed to record its screen says what to switch on
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired, running, and not allowed to record its screen
    When I open the "Screen" tab
    Then the screen says "Studio PC is not allowed to record its screen yet"
    And the screen says "switch it off and on again"

  # The owner asked: see every monitor at once, choose how many, pop each out
  # to drag it anywhere, full screen one or all - in one window or several.
  Scenario: All monitors at once, how many, and one popped out
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" with 3 displays is paired and running
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live
    When I tap the "#scrWall" control
    Then the wall shows 3 monitors, all live
    And "Studio PC" was asked to show display 2
    And "Studio PC" was asked to show display 3
    When I choose 2 monitors on the wall
    Then the wall shows 2 monitors, all live
    When I show the next monitor on the first tile
    Then "#wallGrid" contains "Display 2"
    When I pop out the first monitor
    Then a window opens showing only that monitor
    And the wall shows 1 monitors, all live
    When I tap the "#wallExit" control
    Then the "Screen" tab is shown
    And the screen shows "Studio PC" live

  Scenario: Every monitor in its own window at once
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" with 3 displays is paired and running
    When I open the "Screen" tab
    And I tap the "#scrWall" control
    Then the wall shows 3 monitors, all live
    When I tap the "#wallFs" control
    Then the wall fills the screen
    When I tap the "#wallFs" control
    And I make the first monitor fill the screen
    Then only that monitor fills the screen
    When I leave full screen
    And I am watching what the wall opens
    And I tap the "#wallPopAll" control
    Then 3 windows open, one per monitor

  # Found by the live test: a page opened straight at #wall left it at once
  # (start-up wrote the default tab into the address).
  Scenario: The wall opens straight from its address
    Given a computer "Studio PC" with 3 displays is paired and running, and this screen opens "#wall"
    Then the wall shows 3 monitors, all live


  # Reported: on the Screen tab, a double tap on the trackpad zoomed the page.
  # The trackpad there sits under the picture, so the page has scrolled to it -
  # where iOS Safari can forget that the pad handles its own touches.
  Scenario Outline: A double tap on the trackpad never zooms the page, scrolled or not
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    When I open the "<tab>" tab
    And I watch what the browser is allowed to do with touches
    And I double tap with one finger on "#padarea"
    Then the browser was told to leave every touch on "#padarea" alone
    And the page is not zoomed
    And the picture is not zoomed
    And the board receives two clicks of the "left" button

    Examples:
      | tab      |
      | Screen   |
      | Trackpad |

  Scenario: A double tap on the picture zooms the picture, never the page
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live
    When I watch what the browser is allowed to do with touches
    And I double tap with one finger on "#scrStage"
    Then the browser was told to leave every touch on "#scrStage" alone
    And the page is not zoomed
    And the picture is zoomed in

  Scenario: The screen's buttons still answer a tap
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live
    When I watch what the browser is allowed to do with touches
    And I tap with one finger on "#scrIn"
    Then the picture is zoomed in

  # ---- sound (docs/AUDIO.md) -------------------------------------------------------------
  Scenario: The computer's sound plays with its screen, and muting it is remembered
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live
    And the computer's sound is playing
    When I tap the "#scrSnd [data-snd=btn]" control
    Then the computer's sound is muted
    When I reload the dashboard
    And I open the "Screen" tab
    Then the screen shows "Studio PC" live
    And the computer's sound is muted

  Scenario: The volume is set on the picture and remembered
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live
    When I set the volume to 30%
    Then the volume is 30%
    When I reload the dashboard
    And I open the "Screen" tab
    Then the screen shows "Studio PC" live
    And the volume is 30%

  Scenario: Before the page has been touched, the browser waits for a tap to play sound
    Given this phone's browser has not been touched yet
    And the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live
    And the sound control says "Tap for sound"
    When I tap the "#scrSnd [data-snd=tap]" control
    Then the computer's sound is playing

  Scenario Outline: Tap for sound fits the toolbar on a phone, upright and on its side
    # Owner, 2026-11-26 on board 09F7C8: "a Tap for sound button horribly aligned in
    # the screen display window".
    Given this phone's browser has not been touched yet
    And the dashboard is open and signed in with "4826"
    And a computer "Studio PC" with 2 displays is paired and running
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live
    And the sound control says "Tap for sound"
    When the phone is <held>
    Then "Tap for sound" sits over the picture, clear of every control

    Examples:
      | held                     |
      | upright                  |
      | on its side              |
      | a small phone, upright   |

  Scenario: Tapping for sound never stops the picture
    # Owner, 2026-11-26: "after I tap that, the screen sharing freezes".
    Given this phone's browser has not been touched yet
    And the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live
    When I tap the "#scrSnd [data-snd=tap]" control
    Then the computer's sound is playing
    And the picture keeps moving

  Scenario: On an iPhone, tapping for sound never touches the picture
    # iOS froze the picture when its own element was unmuted: the sound plays through
    # an <audio> of its own there, and the picture's video stays muted and playing.
    Given this phone's browser is an iPhone's Safari
    And this phone's browser has not been touched yet
    And the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live
    And the sound control says "Tap for sound"
    When I tap the "#scrSnd [data-snd=tap]" control
    Then the computer's sound is playing
    And the sound plays through its own audio, and the picture's video was never unmuted or paused
    And the picture keeps moving
    When I tap the "#scrSnd [data-snd=btn]" control
    Then the computer's sound is muted
    And the picture keeps moving

  Scenario: A browser that refuses the sound and pauses the picture: the picture plays on
    # iOS Safari can refuse an unmuted play() and leave the video paused.
    Given this phone's browser has not been touched yet
    And this phone's browser refuses sound and pauses the video
    And the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live
    When I tap the "#scrSnd [data-snd=tap]" control
    Then the sound control says "Tap for sound"
    And the picture keeps moving

  Scenario: An iPhone mutes the sound and leaves the volume to its buttons
    Given this phone's browser cannot set a media element's volume
    And the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live
    And there is no volume slider
    When I tap the "#scrSnd [data-snd=btn]" control
    Then the computer's sound is muted

  Scenario Outline: When the computer does not share its sound, the dashboard says why
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" whose sound is "<system>" because "<why>" is paired and running
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live
    And the sound control is dimmed
    When I tap the "#scrSnd [data-snd=btn]" control
    Then I see the message "<says>"

    Examples:
      | system      | why                                     | says                                                     |
      | off         | -                                       | Sound is switched off in HID-Fi Companion on this computer |
      | unavailable | sharing sound needs macOS 13 or later   | No sound: sharing sound needs macOS 13 or later          |

  Scenario: The Companion's sound switch changes while the screen is watched
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    When I open the "Screen" tab
    Then the computer's sound is playing
    When "Studio PC" switches its sound off
    Then the sound control is dimmed
    When "Studio PC" switches its sound on
    Then the sound control is not dimmed

  Scenario: A shared microphone is shown, with one warning about echo
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" that also shares its microphone is paired and running
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live
    And the microphone indicator is shown
    And I see the message "microphone is shared"

  Scenario: A Companion from before sound: no sound control, the picture as before
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" from before sound is paired and running
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live
    And there is no sound control

  Scenario: The floating window and the watch view carry the same sound control
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    When I open the "Screen" tab
    Then the computer's sound is playing
    When I tap the "#scrPop" control
    Then the floating window is shown, still live
    And the sound control is in the floating window
    And the computer's sound is playing

  Scenario: The wall plays the computer's sound once, on its first tile
    Given a computer "Studio PC" with 3 displays is paired and running, and this screen opens "#wall"
    Then the wall shows 3 monitors, all live
    And exactly one tile has a sound control, and only one viewer asked for sound

  Scenario Outline: Another window playing the same computer: this one steps aside
    Given this phone's browser <speed>
    And the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    When I open the "Screen" tab
    Then the computer's sound is playing
    When another window starts playing "Studio PC"'s sound
    And a moment passes
    Then the computer's sound is muted
    And the sound control says "Play here"
    When I tap the "#scrSnd [data-snd=tap]" control
    Then the computer's sound is playing

    Examples:
      | speed                 |
      | starts playing slowly |
      | plays at once         |

  # D-38 (owner, 2026-12-17): on the computer it shows, the dashboard's sound echoes - it starts muted, says why,
  # and the person can still unmute ("If needed user should be able to unmute and hear the sound").
  Scenario: On the computer it shows, the sound starts muted to avoid an echo, and a tap still plays it
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running, and this dashboard is on it
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live
    And the computer's sound is muted
    And I see the message "Sound starts muted: this dashboard is on the computer itself"
    When I tap the "#scrSnd [data-snd=btn]" control
    Then the computer's sound is playing

  Scenario: From a phone, the sound plays as always
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    When I open the "Screen" tab
    Then the screen shows "Studio PC" live
    And the computer's sound is playing

  Scenario: The number keys choose the display of the computer being watched
    Given "Studio PC" with 3 displays is paired and running and this screen opens "#watch"
    Then the screen shows "Studio PC" live
    When I press "2" on the keyboard
    Then "Studio PC" was asked to show display 2
    When I press "x" on the keyboard
    Then the screen shows "Studio PC" live

  Scenario: The computer could not capture its screen - said as it is
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is paired and running
    And "Studio PC" turns viewers away with "capture"
    When I open the "Screen" tab
    Then "#scrMsg" contains "could not capture its screen"

  Scenario: Pairing cannot start - what the board said is shown
    Given the dashboard is open and signed in with "4826"
    And a computer "Studio PC" is asking to pair
    And the board will refuse the next "companion_pair" with "Two computers are paired already"
    When I open the "Screen" tab
    And I tap "Pair" for "Studio PC"
    Then I see the message "Two computers are paired already"
