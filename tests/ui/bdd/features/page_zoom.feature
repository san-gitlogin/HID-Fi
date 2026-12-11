Feature: A page left zoomed in says so, and offers the way back
  A pinch already in flight, or an accessibility zoom, can leave the dashboard zoomed past the screen. The page
  says so and offers one tap back, rather than leaving someone hunting for text to pinch.

  Scenario: Zoomed in: a button says so, and tapping it resets the zoom
    Given this phone's page is zoomed in
    And the dashboard is open
    Then the page offers "Zoomed in - tap to reset"
    When I tap the zoom reset
    Then the page asks the browser to fit the screen again

  Scenario: Zoomed back out: the button goes away
    Given this phone's page is zoomed in
    And the dashboard is open
    Then the page offers "Zoomed in - tap to reset"
    When the page is zoomed back out
    Then the zoom reset is gone
