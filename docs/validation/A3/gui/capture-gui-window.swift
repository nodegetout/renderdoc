import CoreGraphics
import Foundation

guard CommandLine.arguments.count == 3, let pid = Int(CommandLine.arguments[1]) else {
    fputs("usage: swift capture-gui-window.swift GUI_PID SCREENSHOT_PATH\n", stderr)
    exit(2)
}

let windows = CGWindowListCopyWindowInfo([.excludeDesktopElements],
                                        kCGNullWindowID) as? [[String: Any]] ?? []
let candidates = windows.compactMap { window -> (id: Int, area: Double)? in
    guard window[kCGWindowOwnerPID as String] as? Int == pid,
          window[kCGWindowLayer as String] as? Int == 0,
          let id = window[kCGWindowNumber as String] as? Int,
          let bounds = window[kCGWindowBounds as String] as? [String: Double],
          let width = bounds["Width"], let height = bounds["Height"] else { return nil }
    return (id, width * height)
}
guard let mainWindow = candidates.max(by: { $0.area < $1.area }) else {
    fputs("No qrenderdoc window found for supplied PID\n", stderr)
    exit(1)
}
let capture = Process()
capture.executableURL = URL(fileURLWithPath: "/usr/sbin/screencapture")
capture.arguments = ["-x", "-o", "-l", String(mainWindow.id), CommandLine.arguments[2]]
try capture.run()
capture.waitUntilExit()
exit(capture.terminationStatus)
