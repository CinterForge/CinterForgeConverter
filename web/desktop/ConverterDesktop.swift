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
              let macos = Bundle.main.executableURL?.deletingLastPathComponent() else {
            fail("Converter application resources are missing.")
            return
        }
        let env = ProcessInfo.processInfo.environment
        let bundledSearch = resources.appendingPathComponent("Databases/ConverterSearch/converter_search.db")
        let bundledPython = resources.appendingPathComponent("Runtime/bin/python3")
        // Release assets always come from the app. Builds is only a developer
        // input, and never overrides the embedded catalog after distribution.
        let isInstalledRelease = FileManager.default.isExecutableFile(atPath: bundledPython.path)
        if isInstalledRelease && !FileManager.default.fileExists(atPath: bundledSearch.path) {
            fail("Converter release is missing its bundled search database.")
            return
        }
        let developmentBuilds = isInstalledRelease ? nil : buildsRoot()
        let dataRoot: URL
        if let builds = developmentBuilds {
            dataRoot = builds
        } else {
            // Users can launch the downloaded app without any shell variables.
            // Only authored jobs/drafts are written here, never into the app.
            let steamRoot: URL
            if let override = env["CINTER_STEAMAPPS_ROOT"], !override.isEmpty {
                steamRoot = URL(fileURLWithPath: override, isDirectory: true)
            } else {
                steamRoot = FileManager.default.homeDirectoryForCurrentUser
                    .appendingPathComponent("steamapps", isDirectory: true)
            }
            dataRoot = steamRoot.appendingPathComponent("CinterForge/Converter", isDirectory: true)
            do {
                try FileManager.default.createDirectory(at: dataRoot, withIntermediateDirectories: true)
            } catch {
                fail("Cannot create Converter runtime data directory: \(error)")
                return
            }
        }
        let shippedPython = resources.appendingPathComponent("Runtime/bin/python3")
        let python: URL
        let pythonArguments: [String]
        if FileManager.default.isExecutableFile(atPath: shippedPython.path) {
            python = shippedPython
            pythonArguments = []
        } else if developmentBuilds != nil {
            python = URL(fileURLWithPath: "/usr/bin/env")
            pythonArguments = ["python3"]
        } else {
            fail("Converter release is missing its verified Python runtime; development Python cannot be used for an installed release.")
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
        runner.executableURL = python
        runner.arguments = pythonArguments + [localServer.path, "--builds", dataRoot.path,
                            "--frontend", frontend.path, "--cli", cli.path]
        var variables = env
        // Finder-launched apps do not normally inherit a shell's Homebrew PATH.
        // Use Converter Setup's recorded engine locations for developer builds;
        // packaged release engines remain discoverable beside ConverterCLI.
        if let builds = developmentBuilds {
            let engineManifest = builds.appendingPathComponent("CreativeSuite/SDKs/cfconverter/mac/manifest.json")
            if let data = try? Data(contentsOf: engineManifest),
               let manifest = try? JSONSerialization.jsonObject(with: data) as? [String: Any],
               let engines = manifest["engines"] as? [String: [String: Any]] {
                let names = ["ffmpeg": "CFCONVERTER_FFMPEG", "ffprobe": "CFCONVERTER_FFPROBE",
                             "magick": "CFCONVERTER_MAGICK", "assimp": "CFCONVERTER_ASSIMP"]
                for (engineName, variableName) in names {
                    if let declared = engines[engineName]?["path"] as? String,
                       declared.hasPrefix("/"),
                       FileManager.default.isExecutableFile(atPath: declared) {
                        variables[variableName] = declared
                    }
                }
            }
        }
        if isInstalledRelease {
            variables["CFCONVERTER_SEARCH_DB"] = bundledSearch.path
        } else {
            // Never inherit a stale shell override for a packaged application.
            variables.removeValue(forKey: "CFCONVERTER_SEARCH_DB")
        }
        runner.environment = variables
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
