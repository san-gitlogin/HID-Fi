// E4: how many accessibility events arrive with nobody acting? Counts only.
import Cocoa
import ApplicationServices
var counts: [String: Int] = [:]
var perApp: [Int32: Int] = [:]
var names: [Int32: String] = [:]
let notes = ["AXFocusedUIElementChanged","AXValueChanged","AXUIElementDestroyed","AXCreated","AXWindowCreated",
  "AXTitleChanged","AXLayoutChanged","AXSelectedChildrenChanged","AXSelectedTextChanged","AXFocusedWindowChanged","AXMainWindowChanged","AXMoved","AXResized"]
var observers: [AXObserver] = []
let cb: AXObserverCallback = { _, el, note, _ in counts[note as String, default: 0] += 1; var pid: pid_t = 0; AXUIElementGetPid(el, &pid); perApp[pid, default: 0] += 1 }
var apps = 0
for app in NSWorkspace.shared.runningApplications where app.activationPolicy == .regular {
  var obs: AXObserver?
  guard AXObserverCreate(app.processIdentifier, cb, &obs) == .success, let o = obs else { continue }
  let ax = AXUIElementCreateApplication(app.processIdentifier)
  for n in notes { AXObserverAddNotification(o, ax, n as CFString, nil) }
  CFRunLoopAddSource(CFRunLoopGetCurrent(), AXObserverGetRunLoopSource(o), .defaultMode)
  observers.append(o); apps += 1; names[app.processIdentifier] = app.localizedName ?? "?"
}
let idleStart = CGEventSource.secondsSinceLastEventType(.combinedSessionState, eventType: CGEventType(rawValue: ~0)!)
RunLoop.current.run(until: Date().addingTimeInterval(20))
let idleEnd = CGEventSource.secondsSinceLastEventType(.combinedSessionState, eventType: CGEventType(rawValue: ~0)!)
print("apps observed:", apps, " human idle at start/end (s):", Int(idleStart), Int(idleEnd))
print("events in 20 s:", counts.values.reduce(0, +))
for (k, v) in counts.sorted(by: { $0.value > $1.value }) { print(" ", k, v) }
for (p, v) in perApp.sorted(by: { $0.value > $1.value }) { print("  from", names[p] ?? "?", v) }
