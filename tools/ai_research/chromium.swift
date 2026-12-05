// E7: does asking Chromium/Electron for accessibility expose the page? Metrics only; reverts the flag after.
import Cocoa
import ApplicationServices
func attr(_ e: AXUIElement, _ a: String) -> AnyObject? { var v: AnyObject?; return AXUIElementCopyAttributeValue(e, a as CFString, &v) == .success ? v : nil }
func count(_ e: AXUIElement, _ d: Int, _ n: inout Int, _ inter: inout Int, _ chars: inout Int, _ dl: Date) {
  if n > 30000 || Date() > dl { return }; n += 1
  let r = (attr(e, "AXRole") as? String) ?? ""
  if ["AXButton","AXLink","AXTextField","AXTextArea","AXCheckBox","AXPopUpButton","AXComboBox","AXRadioButton","AXMenuItem","AXTab"].contains(r) {
    inter += 1; let t = ((attr(e, "AXTitle") as? String) ?? (attr(e, "AXDescription") as? String) ?? ""); chars += 8 + min(t.count, 40) }
  if let k = attr(e, "AXChildren") as? [AXUIElement] { for c in k { count(c, d + 1, &n, &inter, &chars, dl) } }
}
func measure(_ ax: AXUIElement) -> (Int, Int, Int, Int) {
  guard let w = (attr(ax, "AXWindows") as? [AXUIElement])?.first else { return (0,0,0,0) }
  var n = 0, i = 0, c = 0; let t = Date(); count(w, 0, &n, &i, &c, Date().addingTimeInterval(10))
  return (n, i, c, Int(Date().timeIntervalSince(t) * 1000))
}
for app in NSWorkspace.shared.runningApplications where ["Google Chrome","Code","Brave Browser"].contains(app.localizedName ?? "") {
  let ax = AXUIElementCreateApplication(app.processIdentifier); AXUIElementSetMessagingTimeout(ax, 2)
  let before = measure(ax)
  let flag = "AXManualAccessibility"
  let setRes = AXUIElementSetAttributeValue(ax, flag as CFString, kCFBooleanTrue)
  Thread.sleep(forTimeInterval: 5.0)
  let after = measure(ax)
  AXUIElementSetAttributeValue(ax, flag as CFString, kCFBooleanFalse)   // revert
  print("\(app.localizedName!) flag=\(flag) set=\(setRes.rawValue) before(nodes,inter,compact_chars,ms)=\(before) after=\(after)")
}
