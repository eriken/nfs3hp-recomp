import SwiftUI
import AppKit
import Combine
import UniformTypeIdentifiers

@MainActor
final class LauncherModel: ObservableObject {
    @Published var iso: URL?
    @Published private(set) var preparedDiscID: String?
    @Published var busy = false
    @Published var status = "Choose your game disc image to begin."
    @Published var error: String?
    @Published var needsTools = false
    @Published var gameIcon: NSImage?
    @Published private(set) var hasGameFiles = false
    @Published private(set) var isBuilt = false
    @Published fileprivate var selection = MenuItem.disc
    let gamepad = LauncherGamepad()

    let library = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
        .appendingPathComponent("NFS3HP", isDirectory: true)
    let gameFiles = FileManager.default.homeDirectoryForCurrentUser
        .appendingPathComponent("Games/NFS3HP", isDirectory: true)

    var discName: String? { iso?.lastPathComponent ?? (preparedDiscID == nil ? nil : "Imported disc") }
    /// The disc is not imported yet (first run, or after uninstalling).
    var needsImport: Bool { preparedDiscID == nil && iso != nil }
    /// Build imports the disc if needed and compiles the game; Launch only runs it.
    var needsBuild: Bool { needsImport || (preparedDiscID != nil && !isBuilt) }
    var readyStatus: String { needsBuild ? "Ready to build your game." : "Ready to launch." }

    init() {
        let defaults = UserDefaults.standard
        let iconPath = defaults.string(forKey: "gameIconPath")
        if let path = iconPath, let image = NSImage(contentsOfFile: path) {
            gameIcon = image
            NSApp.applicationIconImage = image
        }
        if let path = defaults.string(forKey: "lastISO") {
            iso = URL(fileURLWithPath: path)
        }
        if let savedID = defaults.string(forKey: "preparedDiscID") {
            // An empty ID means a different disc was selected and is awaiting import.
            preparedDiscID = Self.isDiscID(savedID) ? savedID : nil
        } else if let legacyID = legacyInstallationID(iconPath: iconPath) {
            preparedDiscID = legacyID
            defaults.set(legacyID, forKey: "preparedDiscID")
        }
        refreshGameFiles()
        if discName != nil {
            status = readyStatus
        }
    }

    func refreshGameFiles() {
        hasGameFiles = FileManager.default.fileExists(atPath: gameFiles.path)
        isBuilt = Self.buildIsCurrent(library: library, discID: preparedDiscID)
    }

    /// Mirrors the backend's build cache: a compiled game exists for this launcher's build ID.
    /// The backend still verifies hashes and rebuilds if anything is off.
    private static func buildIsCurrent(library: URL, discID: String?) -> Bool {
        struct Stamp: Decodable { let build_id: String }
        guard let discID, let resources = Bundle.main.resourceURL else { return false }
        let directory = library.appendingPathComponent("Installations/\(discID)", isDirectory: true)
        let decoder = JSONDecoder()
        guard let release = try? Data(contentsOf: resources.appendingPathComponent("release.json")),
              let expected = try? decoder.decode(Stamp.self, from: release),
              let stamp = try? Data(contentsOf: directory.appendingPathComponent("native-build.json")),
              let built = try? decoder.decode(Stamp.self, from: stamp) else { return false }
        return built.build_id == expected.build_id
            && FileManager.default.fileExists(atPath: directory.appendingPathComponent("bin/nfs3hp").path)
    }

    private func gameFilesSize() -> Int64 {
        let keys: Set<URLResourceKey> = [.totalFileAllocatedSizeKey, .isRegularFileKey]
        guard let files = FileManager.default.enumerator(at: gameFiles, includingPropertiesForKeys: Array(keys)) else { return 0 }
        var total: Int64 = 0
        for case let file as URL in files {
            guard let values = try? file.resourceValues(forKeys: keys), values.isRegularFile == true else { continue }
            total += Int64(values.totalFileAllocatedSize ?? 0)
        }
        return total
    }

    func confirmUninstall() -> Bool {
        let alert = NSAlert()
        alert.alertStyle = .warning
        alert.messageText = "Remove the imported game files?"
        let size = ByteCountFormatter.string(fromByteCount: gameFilesSize(), countStyle: .file)
        alert.informativeText = """
            This deletes the game files copied from your disc to ~/Games/NFS3HP (\(size)).

            Your saves, settings, and launcher preferences are kept. To play again, press Build; the game files are restored from your disc and your progress is still there.
            """
        alert.addButton(withTitle: "Remove Game Files").hasDestructiveAction = true
        alert.addButton(withTitle: "Cancel")
        return alert.runModal() == .alertFirstButtonReturn
    }

    func uninstall() {
        guard !busy, let resources = Bundle.main.resourceURL else { return }
        busy = true
        error = nil
        status = "Removing the imported game files…"
        let library = library
        Task.detached { [self] in
            let task = Process()
            let pipe = Pipe()
            task.executableURL = URL(fileURLWithPath: "/usr/bin/python3")
            task.arguments = [resources.appendingPathComponent("backend.py").path, "--uninstall",
                              "--resources", resources.path, "--cache-root", library.path]
            task.standardOutput = pipe
            task.standardError = pipe
            var output = ""
            var failure: String?
            do {
                try task.run()
                output = String(decoding: pipe.fileHandleForReading.readDataToEndOfFile(), as: UTF8.self)
                task.waitUntilExit()
                if task.terminationStatus != 0 { failure = "The game files could not be removed. Open the log for details." }
            } catch {
                failure = error.localizedDescription
            }
            let lines = output.split(separator: "\n").map(String.init)
            let reported = lines.last { $0.hasPrefix("STATUS: ") }.map { String($0.dropFirst(8)) }
            let reportedError = lines.last { $0.hasPrefix("ERROR: ") }.map { String($0.dropFirst(7)) }
            let message = reportedError ?? failure
            await MainActor.run {
                self.busy = false
                self.refreshGameFiles()
                if let message {
                    self.error = message
                    self.status = "Uninstall failed."
                    return
                }
                // The prepared game needs its files again; the next launch re-imports the disc.
                self.preparedDiscID = nil
                UserDefaults.standard.set("", forKey: "preparedDiscID")
                self.refreshGameFiles()
                if let iso = self.iso, !FileManager.default.fileExists(atPath: iso.path) {
                    self.iso = nil
                    UserDefaults.standard.removeObject(forKey: "lastISO")
                }
                self.status = reported ?? "Game files removed."
            }
        }
    }

    private static func isDiscID(_ id: String) -> Bool {
        id.utf8.count == 64 && id.utf8.allSatisfy { (48...57).contains($0) || (97...102).contains($0) }
    }

    private func legacyInstallationID(iconPath: String?) -> String? {
        let installations = library.appendingPathComponent("Installations", isDirectory: true)
        func hasManifest(_ directory: URL) -> Bool {
            Self.isDiscID(directory.lastPathComponent)
                && FileManager.default.fileExists(atPath: directory.appendingPathComponent("installation.json").path)
        }
        if let iconPath {
            let directory = URL(fileURLWithPath: iconPath).deletingLastPathComponent()
            if directory.deletingLastPathComponent().path == installations.path, hasManifest(directory) {
                return directory.lastPathComponent
            }
        }
        let matches = (try? FileManager.default.contentsOfDirectory(
            at: installations, includingPropertiesForKeys: nil, options: .skipsHiddenFiles
        ))?.filter(hasManifest) ?? []
        return matches.count == 1 ? matches[0].lastPathComponent : nil
    }

    func chooseISO() -> Bool {
        let picker = NSOpenPanel()
        picker.title = "Choose your Need for Speed III disc"
        picker.prompt = "Choose Disc"
        picker.allowedContentTypes = ["cue", "bin", "iso"].compactMap { UTType(filenameExtension: $0) }
        picker.allowsMultipleSelection = false
        picker.canChooseDirectories = false
        guard picker.runModal() == .OK, let selected = picker.url else { return false }
        iso = selected
        preparedDiscID = nil
        error = nil
        status = readyStatus
        UserDefaults.standard.set(selected.path, forKey: "lastISO")
        UserDefaults.standard.set("", forKey: "preparedDiscID")
        return true
    }

    func launch(fullscreen: Bool, playIdleDemo: Bool, disableIntro: Bool, nightVisibility: Double) {
        guard !busy, let resources = Bundle.main.resourceURL else { return }
        let source: [String]
        if let preparedDiscID {
            source = ["--installation", preparedDiscID]
        } else if let iso {
            source = ["--iso", iso.path]
        } else {
            return
        }
        // Build imports and compiles, then stops; the next press launches.
        let buildOnly = needsBuild
        busy = true
        error = nil
        needsTools = false
        status = buildOnly ? "Preparing to build…" : "Preparing to launch…"
        let library = library
        Task.detached { [self] in
            let tools = Process()
            tools.executableURL = URL(fileURLWithPath: "/usr/bin/xcode-select")
            tools.arguments = ["-p"]
            tools.standardOutput = FileHandle.nullDevice
            tools.standardError = FileHandle.nullDevice
            do {
                try tools.run()
                tools.waitUntilExit()
                if tools.terminationStatus != 0 {
                    await MainActor.run {
                        self.needsTools = true
                        self.error = "Apple’s Command Line Tools are needed to prepare your game. Install them, then press Launch again."
                        self.status = "One-time setup required."
                        self.busy = false
                    }
                    return
                }
                let task = Process()
                let pipe = Pipe()
                task.executableURL = URL(fileURLWithPath: "/usr/bin/python3")
                task.arguments = [resources.appendingPathComponent("backend.py").path,
                                  "--resources", resources.path, "--cache-root", library.path] + source
                if fullscreen { task.arguments?.append("--fullscreen") }
                if !playIdleDemo { task.arguments?.append("--disable-idle-demo") }
                if disableIntro { task.arguments?.append("--disable-intro") }
                task.arguments?.append(contentsOf: ["--night-visibility", String(Int(nightVisibility.rounded()))])
                if buildOnly { task.arguments?.append("--build-only") }
                task.standardOutput = pipe
                task.standardError = pipe
                try task.run()
                var pending = ""
                while true {
                    let data = pipe.fileHandleForReading.availableData
                    if data.isEmpty { break }
                    pending += String(decoding: data, as: UTF8.self)
                    while let newline = pending.firstIndex(of: "\n") {
                        let line = String(pending[..<newline])
                        pending.removeSubrange(...newline)
                        await MainActor.run {
                            if line.hasPrefix("PREPARED: ") {
                                let id = String(line.dropFirst(10))
                                if Self.isDiscID(id) {
                                    self.preparedDiscID = id
                                    UserDefaults.standard.set(id, forKey: "preparedDiscID")
                                    self.refreshGameFiles()
                                }
                            }
                            if line.hasPrefix("ICON: "), let image = NSImage(contentsOfFile: String(line.dropFirst(6))) {
                                self.gameIcon = image
                                NSApp.applicationIconImage = image
                                UserDefaults.standard.set(String(line.dropFirst(6)), forKey: "gameIconPath")
                            }
                            if line.hasPrefix("STATUS: ") {
                                self.status = String(line.dropFirst(8))
                                if self.status == "Running Need for Speed III…" { NSApp.hide(nil) }
                            }
                            if line.hasPrefix("ERROR: ") { self.error = String(line.dropFirst(7)); self.status = "Launch failed." }
                        }
                    }
                }
                task.waitUntilExit()
                await MainActor.run {
                    self.busy = false
                    self.refreshGameFiles()
                    if task.terminationStatus == 0 && buildOnly && !self.isBuilt {
                        self.error = "The build finished but the game was not found. Open the log for details."
                        self.status = "Build failed."
                    }
                    NSApp.unhide(nil)
                    NSApp.activate(ignoringOtherApps: true)
                    if task.terminationStatus != 0 && self.error == nil {
                        self.error = "The game could not be prepared. Open the log for details."
                        self.status = "Launch failed."
                    }
                }
            } catch {
                await MainActor.run {
                    self.error = error.localizedDescription
                    self.busy = false
                }
            }
        }
    }

    func installTools() {
        let task = Process()
        task.executableURL = URL(fileURLWithPath: "/usr/bin/xcode-select")
        task.arguments = ["--install"]
        try? task.run()
    }

    func openLog() {
        NSWorkspace.shared.open(library.appendingPathComponent("launcher.log"))
    }
}

private enum MenuItem: String, CaseIterable {
    case disc = "Choose Disc…"
    case fullscreen = "Fullscreen"
    case intro = "Intro movie"
    case demo = "Idle demo"
    case night = "Night visibility"
    case tools = "Install Build Tools…"
    case uninstall = "Uninstall Game Files…"
    case log = "Open Log"
    case launch = "Launch"
}

private let menuAccent = Color(red: 1, green: 0.72, blue: 0.33)

struct LauncherView: View {
    @AppStorage("fullscreen") private var fullscreen = false
    @AppStorage("disableIntro") private var disableIntro = false
    @AppStorage("playIdleDemo") private var playIdleDemo = true
    @AppStorage("nightVisibility") private var nightVisibility = 0.0
    @StateObject private var model = LauncherModel()
    @FocusState private var menuFocused: Bool
    private let inputClock = Timer.publish(every: 1.0 / 30, on: .main, in: .common).autoconnect()
    private let nightPresets = [0.0, 25.0, 50.0]

    private var nightIndex: Int {
        guard nightVisibility.isFinite else { return 0 }
        return nightVisibility < 12.5 ? 0 : (nightVisibility < 37.5 ? 1 : 2)
    }

    private var items: [MenuItem] {
        MenuItem.allCases.filter { item in
            switch item {
            case .tools: model.needsTools
            case .uninstall: model.hasGameFiles
            case .log: model.error != nil
            default: true
            }
        }
    }

    var body: some View {
        ZStack(alignment: .leading) {
            NightRoad().accessibilityHidden(true)
            LinearGradient(stops: [
                .init(color: Color(red: 0.03, green: 0.05, blue: 0.08), location: 0.18),
                .init(color: Color(red: 0.03, green: 0.05, blue: 0.08).opacity(0.86), location: 0.49),
                .init(color: .clear, location: 0.85)
            ], startPoint: .leading, endPoint: .trailing)
            VStack(alignment: .leading, spacing: 21) {
                VStack(alignment: .leading, spacing: 2) {
                    Text("Need for Speed III")
                        .font(.system(size: 43, weight: .black).width(.condensed).italic())
                        .accessibilityAddTraits(.isHeader)
                    Text("HOT PURSUIT")
                        .font(.system(size: 15, weight: .semibold, design: .monospaced))
                        .tracking(6).foregroundStyle(menuAccent)
                }
                VStack(spacing: 4) {
                    ForEach(items.filter { $0 != .launch }, id: \.self, content: menuRow)
                }
                .frame(width: 354)
                VStack(alignment: .leading, spacing: 5) {
                    HStack(spacing: 9) {
                        if model.busy { ProgressView().controlSize(.small) }
                        Text(model.status).font(.callout.weight(.medium))
                    }
                    if let error = model.error {
                        Text(error).font(.caption).foregroundStyle(Color(red: 1, green: 0.64, blue: 0.58))
                            .textSelection(.enabled)
                    } else if model.discName == nil {
                        Text("Use a CUE/BIN or ISO from your PC disc.")
                            .font(.caption).foregroundStyle(.white.opacity(0.65))
                    }
                }
                .frame(minHeight: 46, alignment: .topLeading)
                .frame(width: 388, alignment: .leading)
                launchButton
                Text("↑ ↓  Move     ← →  Adjust     ↵  Select")
                    .font(.system(size: 11, weight: .medium, design: .monospaced))
                    .foregroundStyle(.white.opacity(0.65))
            }
            .padding(.leading, 42)
        }
        .frame(width: 860, height: 592)
        .foregroundStyle(.white)
        .preferredColorScheme(.dark)
        .focusable()
        .focusEffectDisabled()
        .focused($menuFocused)
        .onKeyPress(.upArrow) { handle(.up); return .handled }
        .onKeyPress(.downArrow) { handle(.down); return .handled }
        .onKeyPress(.leftArrow) { handle(.left); return .handled }
        .onKeyPress(.rightArrow) { handle(.right); return .handled }
        .onKeyPress(.return) { handle(.confirm); return .handled }
        .onAppear {
            model.selection = model.discName == nil ? .disc : .launch
            menuFocused = true
        }
        .onChange(of: items) { _, visible in
            if !visible.contains(model.selection) { model.selection = .disc }
        }
        .onDisappear { model.gamepad.suspend() }
        .onReceive(inputClock) { _ in
            guard NSApp.isActive, NSApp.modalWindow == nil, !model.busy else {
                model.gamepad.suspend()
                return
            }
            if let input = model.gamepad.poll() { handle(input) }
        }
    }

    private func isEnabled(_ item: MenuItem) -> Bool {
        !model.busy && (item != .launch || model.discName != nil)
    }

    private var launchButton: some View {
        let highlighted = model.selection == .launch
        return Button {
            model.selection = .launch
            activate(.launch)
            menuFocused = true
        } label: {
            Text(model.needsBuild ? "Build" : MenuItem.launch.rawValue)
                .font(.system(size: 21, weight: .black))
                .foregroundStyle(Color(red: 0.10, green: 0.07, blue: 0.04))
                .frame(width: 354, height: 54)
                .background(menuAccent.opacity(highlighted ? 1 : 0.88))
                .overlay {
                    Rectangle().strokeBorder(.white.opacity(highlighted ? 0.86 : 0), lineWidth: 2)
                }
                .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityAddTraits(highlighted ? .isSelected : [])
        .disabled(!isEnabled(.launch))
        .opacity(isEnabled(.launch) ? 1 : 0.45)
    }

    private func menuRow(_ item: MenuItem) -> some View {
        let highlighted = model.selection == item
        return Button {
            model.selection = item
            activate(item)
            menuFocused = true
        } label: {
            HStack(spacing: 11) {
                Text(item.rawValue)
                    .font(.system(size: 15, weight: .semibold))
                    .fixedSize()
                Spacer(minLength: 10)
                if let value = value(for: item) {
                    Text(value)
                        .font(.system(size: 12, weight: .medium, design: .monospaced))
                        .lineLimit(1).truncationMode(.middle)
                        .foregroundStyle(highlighted ? menuAccent : .white.opacity(0.68))
                }
            }
            .padding(.horizontal, 12)
            .frame(height: 33)
            .background(highlighted ? menuAccent.opacity(0.16) : .black.opacity(0.2))
            .overlay(alignment: .leading) {
                Rectangle().fill(highlighted ? menuAccent : .white.opacity(0.17)).frame(width: 2)
            }
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel(item.rawValue)
        .accessibilityValue(value(for: item) ?? "")
        .accessibilityAddTraits(highlighted ? .isSelected : [])
        .disabled(!isEnabled(item))
        .opacity(isEnabled(item) ? 1 : 0.45)
    }

    private func value(for item: MenuItem) -> String? {
        switch item {
        case .disc: model.discName ?? "No disc"
        case .fullscreen: fullscreen ? "On" : "Off"
        case .intro: disableIntro ? "Off" : "On"
        case .demo: playIdleDemo ? "On" : "Off"
        case .night: ["Original", "Brighter", "Brighter 2×"][nightIndex]
        default: nil
        }
    }

    private func handle(_ input: LauncherInput) {
        switch input {
        case .up, .down:
            let enabled = items.filter(isEnabled)
            guard !enabled.isEmpty else { return }
            let step = input == .up ? -1 : 1
            let index = enabled.firstIndex(of: model.selection) ?? (step > 0 ? -1 : 0)
            model.selection = enabled[(index + step + enabled.count) % enabled.count]
        case .left: activate(model.selection, adjustment: -1)
        case .right: activate(model.selection, adjustment: 1)
        case .confirm: activate(model.selection)
        }
    }

    private func activate(_ item: MenuItem, adjustment: Int? = nil) {
        guard isEnabled(item) else { return }
        switch item {
        case .fullscreen: fullscreen.toggle()
        case .intro: disableIntro.toggle()
        case .demo: playIdleDemo.toggle()
        case .night: nightVisibility = nightPresets[(nightIndex + (adjustment ?? 1) + nightPresets.count) % nightPresets.count]
        case .disc where adjustment == nil:
            model.gamepad.suspend()
            if model.chooseISO() { model.selection = .launch }
            menuFocused = true
        case .launch where adjustment == nil:
            model.gamepad.suspend()
            model.launch(fullscreen: fullscreen, playIdleDemo: playIdleDemo,
                         disableIntro: disableIntro, nightVisibility: nightPresets[nightIndex])
        case .tools where adjustment == nil: model.installTools()
        case .uninstall where adjustment == nil:
            model.gamepad.suspend()
            if model.confirmUninstall() { model.uninstall() }
            menuFocused = true
        case .log where adjustment == nil: model.openLog()
        default: break
        }
    }
}

@main
struct NFS3HPLauncher: App {
    private let version = Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? "Development"

    var body: some Scene {
        Window("Need for Speed III — \(version)", id: "launcher") { LauncherView() }
            .windowResizability(.contentSize)
    }
}
