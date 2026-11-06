// CinterForgeConverter macOS WebKit host.
// Starts the packaged localhost server and uses the existing ConverterCLI API.
// Creative Suite application installation is owned by CinterForgeOS.
import Cocoa
import Foundation
import WebKit

final class ConverterApplication: NSObject, NSApplicationDelegate {
    private var window: NSWindow!
    private var browser: WKWebView!
    private var service: Process?

    func applicationDidFinishLaunching(_ notification: Notification) {
        browser = WKWebView(frame: .zero)
        window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 1280, height: 850),
                          styleMask: [.titled, .closable, .miniaturizable, .resizable],
                          backing: .buffered, defer: false)
        window.title = "CinterForge Converter"
        window.center()
        window.contentView = browser
        window.makeKeyAndOrderFront(nil)
        NSApp.activate(ignoringOtherApps: true)
        startLocalServer()
    }

    private func buildsRoot() -> URL? {
        let env = ProcessInfo.processInfo.environment
        if let provided = env["CINTER_BUILDS_ROOT"], !provided.isEmpty {
            return URL(fileURLWithPath: provided, isDirectory: true)
        }
        var current = Bundle.main.bundleURL
        while current.path != "/" {
            if current.lastPathComponent == "Builds" { return current }
            current.deleteLastPathComponent()
        }
        return nil
    }

    private func startLocalServer() {
        guard let resources = Bundle.main.resourceURL,
              let builds = buildsRoot(),
              let macos = Bundle.main.executableURL?.deletingLastPathComponent() else {
            fail("Set CINTER_BUILDS_ROOT to the designated Builds directory when running outside the staged Builds tree.")
            return
        }
        let localServer = resources.appendingPathComponent("ConverterLocalServer.py")
        let frontend = resources.appendingPathComponent("web", isDirectory: true)
        let cli = macos.appendingPathComponent("ConverterCLI")
        for needed in [localServer, frontend.appendingPathComponent("index.html"), cli] {
            guard FileManager.default.fileExists(atPath: needed.path) else {
                fail("Packaged Converter component missing: \(needed.lastPathComponent)")
                return
            }
        }
        let runner = Process()
        // Development runtime dependency: release packaging must bundle a verified
        // Python runtime before being marked self-contained for distribution.
        runner.executableURL = URL(fileURLWithPath: "/usr/bin/env")
        runner.arguments = ["python3", localServer.path, "--builds", builds.path,
                            "--frontend", frontend.path, "--cli", cli.path]
        runner.currentDirectoryURL = resources
        let output = Pipe()
        runner.standardOutput = output
        runner.standardError = FileHandle.standardError
        do {
            try runner.run()
        } catch {
            fail("Unable to start local Converter service: \(error)")
            return
        }
        service = runner
        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            let reader = output.fileHandleForReading
            var line = Data()
            while true {
                let byte = reader.readData(ofLength: 1)
                if byte.isEmpty { break }
                if byte == Data([10]) { break }
                line.append(byte)
                if line.count > 16384 { break }
            }
            guard let message = try? JSONSerialization.jsonObject(with: line) as? [String: Any],
                  let rawURL = message["converter_url"] as? String,
                  let url = URL(string: rawURL),
                  url.host == "127.0.0.1", url.scheme == "http" else {
                DispatchQueue.main.async { self?.fail("Converter local service failed to report its startup URL.") }
                return
            }
            DispatchQueue.main.async { self?.browser.load(URLRequest(url: url)) }
        }
    }

    private func fail(_ message: String) {
        let alert = NSAlert()
        alert.messageText = "CinterForge Converter cannot start"
        alert.informativeText = message
        alert.alertStyle = .critical
        alert.runModal()
    }

    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { true }

    func applicationWillTerminate(_ notification: Notification) {
        if let process = service, process.isRunning { process.terminate() }
    }
}

let app = NSApplication.shared
let delegate = ConverterApplication()
app.delegate = delegate
app.setActivationPolicy(.regular)
app.run()
