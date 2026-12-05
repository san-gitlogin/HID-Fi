// E1/E5/E6: accessibility survey of running apps. Prints METRICS ONLY, never on-screen text.
import Cocoa
import ApplicationServices

let interactive: Set<String> = ["AXButton","AXTextField","AXTextArea","AXCheckBox","AXRadioButton","AXPopUpButton",
  "AXMenuButton","AXLink","AXComboBox","AXSlider","AXIncrementor","AXDisclosureTriangle","AXSearchField",
  "AXSegmentedControl","AXTab","AXSwitch","AXColorWell","AXDateField","AXCell","AXRow","AXMenuItem","AXToggle"]

func attr(_ e: AXUIElement, _ a: String) -> AnyObject? {
  var v: AnyObject?; return AXUIElementCopyAttributeValue(e, a as CFString, &v) == .success ? v : nil
}
func str(_ e: AXUIElement, _ a: String) -> String { (attr(e, a) as? String) ?? "" }

struct Stats { var nodes = 0, inter = 0, labeled = 0, fullChars = 0, compactChars = 0, maxDepth = 0, truncated = false }

func walk(_ e: AXUIElement, _ d: Int, _ s: inout Stats, _ deadline: Date) {
  if s.nodes >= 20000 || Date() > deadline { s.truncated = true; return }
  s.nodes += 1; s.maxDepth = max(s.maxDepth, d)
  let role = str(e, "AXRole")
  let title = str(e, "AXTitle"), desc = str(e, "AXDescription"), help = str(e, "AXHelp")
  let ph = str(e, "AXPlaceholderValue")
  let val = attr(e, "AXValue").map { "\($0)" } ?? ""
  // naive full dump: every node, role + all string attributes, indented
  s.fullChars += d + role.count + title.count + desc.count + help.count + val.prefix(200).count + 12
  if interactive.contains(role) {
    s.inter += 1
    let label = !title.isEmpty ? title : (!desc.isEmpty ? desc : (!ph.isEmpty ? ph : help))
    if !label.isEmpty { s.labeled += 1 }
    // compact: "#123 button "Label"" (role short, label capped at 40)
    s.compactChars += 6 + role.dropFirst(2).count + min(label.count, 40) + 3
  }
  if let kids = attr(e, "AXChildren") as? [AXUIElement] { for k in kids { walk(k, d + 1, &s, deadline) } }
}

func menuStats(_ app: AXUIElement) -> (items: Int, withKey: Int, chars: Int) {
  guard let bar = attr(app, "AXMenuBar") else { return (0,0,0) }
  var items = 0, withKey = 0, chars = 0
  func rec(_ e: AXUIElement, _ d: Int) {
    if d > 6 { return }
    if str(e, "AXRole") == "AXMenuItem" {
      let t = str(e, "AXTitle"); if !t.isEmpty { items += 1; chars += t.count + 4 }
      if !(str(e, "AXMenuItemCmdChar")).isEmpty { withKey += 1; chars += 6 }
    }
    if let kids = attr(e, "AXChildren") as? [AXUIElement] { for k in kids { rec(k, d + 1) } }
  }
  rec(bar as! AXUIElement, 0)
  return (items, withKey, chars)
}

print("app|window_nodes|interactive|labeled%|full_chars|compact_chars|depth|walk_ms|menu_items|menu_with_shortcut|menu_chars|locator_ms|trunc")
for app in NSWorkspace.shared.runningApplications where app.activationPolicy == .regular {
  let ax = AXUIElementCreateApplication(app.processIdentifier)
  AXUIElementSetMessagingTimeout(ax, 1.0)
  guard let wins = attr(ax, "AXWindows") as? [AXUIElement], let w = wins.first else { continue }
  var s = Stats()
  let t0 = Date(); walk(w, 0, &s, Date().addingTimeInterval(8)); let ms = Int(Date().timeIntervalSince(t0) * 1000)
  let m = menuStats(ax)
  // E5: locator cost - find the first button by walking until match (what a "click button X" resolve costs)
  let t1 = Date(); var found = false
  func find(_ e: AXUIElement, _ d: Int) { if found || d > 60 { return }
    if str(e, "AXRole") == "AXButton" && !str(e, "AXTitle").isEmpty { found = true; return }
    if let kids = attr(e, "AXChildren") as? [AXUIElement] { for k in kids { find(k, d + 1) } } }
  find(w, 0); let lms = Int(Date().timeIntervalSince(t1) * 1000)
  let pct = s.inter > 0 ? Int(100.0 * Double(s.labeled) / Double(s.inter)) : -1
  print("\(app.localizedName ?? "?")|\(s.nodes)|\(s.inter)|\(pct)|\(s.fullChars)|\(s.compactChars)|\(s.maxDepth)|\(ms)|\(m.items)|\(m.withKey)|\(m.chars)|\(lms)|\(s.truncated)")
}
