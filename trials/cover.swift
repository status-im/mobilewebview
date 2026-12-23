import AppKit

let app = NSApplication.shared
app.setActivationPolicy(.regular)
let window = NSWindow(contentRect: NSScreen.main!.frame, styleMask: [.borderless], backing: .buffered, defer: false)
window.backgroundColor = .white
window.makeKeyAndOrderFront(nil)
app.activate(ignoringOtherApps: true)
app.run()
