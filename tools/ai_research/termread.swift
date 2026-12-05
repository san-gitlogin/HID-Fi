// E8: can the terminal's text be read back through accessibility? Prints sizes and timing only.
import Cocoa
import ApplicationServices
func attr(_ e: AXUIElement, _ a: String) -> AnyObject? { var v: AnyObject?; return AXUIElementCopyAttributeValue(e, a as CFString, &v) == .success ? v : nil }
func find(_ e: AXUIElement, _ d: Int, _ out: inout [AXUIElement]) {
  if d > 12 { return }
  if (attr(e, "AXRole") as? String) == "AXTextArea" { out.append(e) }
  if let k = attr(e, "AXChildren") as? [AXUIElement] { for c in k { find(c, d + 1, &out) } }
}
for app in NSWorkspace.shared.runningApplications where app.localizedName == "Terminal" {
  let ax = AXUIElementCreateApplication(app.processIdentifier)
  for (i, w) in ((attr(ax, "AXWindows") as? [AXUIElement]) ?? []).enumerated() {
    var areas: [AXUIElement] = []; find(w, 0, &areas)
    for a in areas {
      let t = Date(); let v = (attr(a, "AXValue") as? String) ?? ""
      let ms = Double(Date().timeIntervalSince(t) * 1000)
      let lines = v.split(separator: "\n", omittingEmptySubsequences: false).count
      var n: AnyObject?; AXUIElementCopyAttributeValue(a, "AXNumberOfCharacters" as CFString, &n)
      print("window \(i): text area \(v.count) chars, \(lines) lines, read in \(String(format: "%.1f", ms)) ms, AXNumberOfCharacters=\(n as? Int ?? -1)")
    }
  }
}
