enum LauncherInput {
    case up, down, left, right, confirm
}

final class LauncherGamepad {
    private var initialized = false
    private var gamepad: OpaquePointer?
    private var previous: LauncherInput?

    func poll() -> LauncherInput? {
        if !initialized {
            initialized = SDL_InitSubSystem(SDL_INIT_GAMEPAD)
            guard initialized else { return nil }
            SDL_SetGamepadEventsEnabled(false)
        }
        SDL_UpdateGamepads()
        if let gamepad, !SDL_GamepadConnected(gamepad) {
            SDL_CloseGamepad(gamepad)
            self.gamepad = nil
        }
        guard let gamepad else {
            var count: Int32 = 0
            guard let ids = SDL_GetGamepads(&count) else { return nil }
            defer { SDL_free(ids) }
            if count > 0, let opened = SDL_OpenGamepad(ids[0]) {
                self.gamepad = opened
                previous = read(opened)
            }
            return nil
        }
        let input = read(gamepad)
        defer { previous = input }
        return input == previous ? nil : input
    }

    func suspend() {
        if let gamepad { SDL_CloseGamepad(gamepad) }
        gamepad = nil
        previous = nil
        if initialized { SDL_QuitSubSystem(SDL_INIT_GAMEPAD) }
        initialized = false
    }

    private func read(_ gamepad: OpaquePointer) -> LauncherInput? {
        if SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_SOUTH) { return .confirm }
        if SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_UP) { return .up }
        if SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_DOWN) { return .down }
        if SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_LEFT) { return .left }
        if SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT) { return .right }
        let x = Int(SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTX))
        let y = Int(SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTY))
        if abs(y) > abs(x), abs(y) > 18_000 { return y < 0 ? .up : .down }
        if abs(x) > 18_000 { return x < 0 ? .left : .right }
        return nil
    }
}
