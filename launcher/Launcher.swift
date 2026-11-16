import SwiftUI
import AppKit
import UniformTypeIdentifiers

@MainActor
final class LauncherModel: ObservableObject {
    @Published var iso: URL?
    @Published var busy = false
    @Published var status = "Choose your game disc image to begin."
    @Published var error: String?
    @Published var needsTools = false
    @Published var gameIcon: NSImage?

    let library = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
        .appendingPathComponent("NFS3HP", isDirectory: true)

    init() {
        if let path = UserDefaults.standard.string(forKey: "gameIconPath"), let image = NSImage(contentsOfFile: path) {
            gameIcon = image
            NSApp.applicationIconImage = image
        }
        if let path = UserDefaults.standard.string(forKey: "lastISO"), FileManager.default.fileExists(atPath: path) {
            iso = URL(fileURLWithPath: path)
            status = "Ready to launch."
        }
    }

    func activateRunningGame() {
        guard busy, status == "Running Need for Speed III…",
              let game = NSRunningApplication.runningApplications(withBundleIdentifier: "local.nfs3hp.game").first,
              !game.isTerminated else { return }
        // Both Dock icons represent the user's current play session. Selecting
        // the hidden launcher should return to the game, including its Space.
        NSApp.hide(nil)
        game.activate(options: [.activateAllWindows])
    }

    func chooseISO() {
        let picker = NSOpenPanel()
        picker.title = "Choose your Need for Speed III disc"
        picker.prompt = "Choose Disc"
        picker.allowedContentTypes = ["cue", "bin", "iso"].compactMap { UTType(filenameExtension: $0) }
        picker.allowsMultipleSelection = false
        picker.canChooseDirectories = false
        if picker.runModal() == .OK, let selected = picker.url {
            iso = selected
            error = nil
            status = "Ready to launch."
            UserDefaults.standard.set(selected.path, forKey: "lastISO")
        }
    }

    func launch(fullscreen: Bool, playIdleDemo: Bool, disableIntro: Bool, nightVisibility: Double) {
        guard let iso, !busy, let resources = Bundle.main.resourceURL else { return }
        busy = true
        error = nil
        needsTools = false
        status = "Preparing to launch…"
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
                                  "--iso", iso.path, "--resources", resources.path,
                                  "--cache-root", library.path]
                if fullscreen { task.arguments?.append("--fullscreen") }
                if !playIdleDemo { task.arguments?.append("--disable-idle-demo") }
                if disableIntro { task.arguments?.append("--disable-intro") }
                task.arguments?.append(contentsOf: ["--night-visibility", String(Int(nightVisibility.rounded()))])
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

struct LauncherView: View {
    @AppStorage("fullscreen") private var fullscreen = false
    @AppStorage("disableIntro") private var disableIntro = false
    @AppStorage("playIdleDemo") private var playIdleDemo = true
    @AppStorage("nightVisibility") private var nightVisibility = 0.0
    @StateObject private var model = LauncherModel()
    private var nightVisibilityPreset: Double {
        guard nightVisibility.isFinite else { return 0 }
        return nightVisibility < 12.5 ? 0 : (nightVisibility < 37.5 ? 25 : 50)
    }
    var body: some View {
        VStack(alignment: .leading, spacing: 22) {
            HStack(spacing: 14) {
                if let icon = model.gameIcon {
                    Image(nsImage: icon).resizable().interpolation(.none).scaledToFit().frame(width: 56, height: 56)
                } else if let url = Bundle.main.url(forResource: "Launcher", withExtension: "png"), let image = NSImage(contentsOf: url) {
                    Image(nsImage: image).resizable().scaledToFit().frame(width: 56, height: 56)
                }
                VStack(alignment: .leading, spacing: 5) {
                    Text("Need for Speed III").font(.title2.bold())
                    Text("3dfx · Apple Silicon").foregroundStyle(.secondary)
                }
            }
            VStack(alignment: .leading, spacing: 10) {
                Text("Your game disc").font(.headline)
                HStack {
                    Text(model.iso?.lastPathComponent ?? "No disc selected")
                        .lineLimit(1).truncationMode(.middle).foregroundStyle(model.iso == nil ? .secondary : .primary)
                    Spacer()
                    Button("Choose Disc…") { model.chooseISO() }.disabled(model.busy)
                }
                Text("Choose a CUE/BIN or ISO disc image. First launch imports your game; later launches reuse it and keep your saves.")
                    .font(.callout).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            }
            Toggle("Fullscreen", isOn: $fullscreen).disabled(model.busy)
            Toggle("Disable intro on launch", isOn: $disableIntro).disabled(model.busy)
            Toggle("Play demo when idle", isOn: $playIdleDemo).disabled(model.busy)
            VStack(alignment: .leading, spacing: 5) {
                Picker("Night visibility", selection: Binding(
                    get: { nightVisibilityPreset },
                    set: { nightVisibility = $0 }
                )) {
                    Text("Original").tag(0.0)
                    Text("Brighter").tag(25.0)
                    Text("Brighter 2x").tag(50.0)
                }
                .pickerStyle(.menu)
                .disabled(model.busy)
                Text("Reveals more scenery at night. Daytime lighting stays the same.")
                    .font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            }
            Text("Option–Return toggles fullscreen during play.").font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            Text("In the game under Options → Graphics, Render Quality also sets the window size.")
                .font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            VStack(alignment: .leading, spacing: 8) {
                if model.busy { ProgressView().controlSize(.small) }
                Text(model.status).font(.callout)
                if let error = model.error {
                    Text(error).font(.callout).foregroundStyle(.red).textSelection(.enabled)
                }
            }.frame(minHeight: 65, alignment: .topLeading)
            HStack {
                if model.needsTools {
                    Button("Install Build Tools…") { model.installTools() }
                } else {
                    Text("Your disc image and game files stay on this Mac.").font(.caption).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
                }
                Spacer()
                if model.error != nil { Button("Open Log") { model.openLog() } }
                Button("Launch") {
                    model.launch(fullscreen: fullscreen, playIdleDemo: playIdleDemo, disableIntro: disableIntro, nightVisibility: nightVisibilityPreset)
                }
                    .buttonStyle(.borderedProminent).keyboardShortcut(.defaultAction)
                    .disabled(model.iso == nil || model.busy)
            }
        }
        .padding(28).frame(width: 540)
        .task { if model.iso == nil { model.chooseISO() } }
        .onReceive(NotificationCenter.default.publisher(for: NSApplication.didBecomeActiveNotification)) { _ in
            model.activateRunningGame()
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
