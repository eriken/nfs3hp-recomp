#include <lib/gamepad.h>
#include <lib/menuaxis.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cstring>
#include <iterator>


namespace win32
{

static x86::reg32 s_kbPoll = 3;

static GamepadState s_state;
static std::array<Gamepad*, Gamepad::maxSlots> s_gamepads;

namespace
{
std::array<MenuAxis, 2> s_menuAxes;

struct JoystickLock
{
    JoystickLock() { SDL_LockJoysticks(); }
    ~JoystickLock() { SDL_UnlockJoysticks(); }
};

// Accessed by the guest's Controls screen while it owns the execution lock.
std::array<x86::reg32, Gamepad::maxSlots> s_heldBindingButtons;
std::optional<x86::reg32> s_raceConnectedSlots;
constexpr x86::reg32 bindingButtonBytes = 0x30;
constexpr x86::reg32 bindingButtonMask = 0x70;
}

void Input::poll()
{
    JoystickLock lock;
    s_kbPoll = 3;
    SDL_UpdateJoysticks();
}

void Gamepad::updateKeys()
{
    JoystickLock lock;
    auto* primary = s_gamepads.front();
    if (!primary)
        return;

    SDL_UpdateJoysticks();
    GamepadState state{};
    if (s_kbPoll == 0)
    {
        state = primary->getState();
        // The window bridge turns synthetic button 7 into Return. Combine
        // A and the existing Start shortcut into one menu key state.
        const x86::reg64 confirm = primary->m_menuConfirmButtons;
        if (state.buttons & confirm)
            state.buttons = (state.buttons & ~confirm) | (x86::reg64{1} << 7);
    }
    else
        --s_kbPoll;

    // Filter only the menu's synthetic keys; racing reads the raw state.
    const auto now = SDL_GetTicks();
    for (std::size_t axis = 0; axis < s_menuAxes.size(); ++axis)
        state.axes[axis] = s_menuAxes[axis].update(state.axes[axis], now);

    SDL_Event event{};
    for (x86::reg32 axis = 0; axis < std::size(state.axes); ++axis)
    {
        if (state.axes[axis] != s_state.axes[axis])
        {
            event.type = SDL_EVENT_JOYSTICK_AXIS_MOTION;
            event.jaxis.which = 0;
            event.jaxis.axis = axis;
            event.jaxis.value = state.axes[axis];
            SDL_PushEvent(&event);
        }
    }
    for (x86::reg32 button = 0; button < 64; ++button)
    {
        const x86::reg64 mask = x86::reg64{1} << button;
        if ((s_state.buttons & mask) != (state.buttons & mask))
        {
            event.type = state.buttons & mask ? SDL_EVENT_JOYSTICK_BUTTON_DOWN : SDL_EVENT_JOYSTICK_BUTTON_UP;
            event.jbutton.which = 0;
            event.jbutton.button = button;
            event.jbutton.down = (state.buttons & mask) != 0;
            SDL_PushEvent(&event);
        }
    }
    s_state = state;
}

x86::reg32 Input::getButtonCount() const
{
    return 0;
}

x86::reg32 Input::getAxesCount() const
{
    return 0;
}

Gamepad::Gamepad(x86::reg32 gamepadIndex)
    :   m_index(gamepadIndex)
{
    JoystickLock lock;
    int count = 0;
    SDL_JoystickID *ids = SDL_GetJoysticks(&count);
    if (ids && gamepadIndex < static_cast<x86::reg32>(count))
        openJoystick(ids[gamepadIndex]);
    SDL_free(ids);
    SDL_SetJoystickEventsEnabled(false);
    if (m_index < s_gamepads.size())
        s_gamepads[m_index] = this;
}

Gamepad::~Gamepad()
{
    JoystickLock lock;
    if (m_index < s_gamepads.size() && s_gamepads[m_index] == this)
    {
        s_gamepads[m_index] = nullptr;
        if (m_index == 0)
        {
            s_state = {};
            s_menuAxes = {};
        }
    }
    if (m_joystick)
        SDL_CloseJoystick(m_joystick);
}

bool Gamepad::openJoystick(SDL_JoystickID id)
{
    m_joystick = SDL_OpenJoystick(id);
    if (!m_joystick)
        return false;
    m_guid = SDL_GetJoystickGUID(m_joystick);

    if (m_index == 0)
    {
        x86::reg64 confirm = 0;
        if (SDL_IsGamepad(id))
        {
            if (auto* gamepad = SDL_OpenGamepad(id))
            {
                const auto button = SDL_GetGamepadButtonLabel(gamepad, SDL_GAMEPAD_BUTTON_EAST) == SDL_GAMEPAD_BUTTON_LABEL_A
                    ? SDL_GAMEPAD_BUTTON_EAST : SDL_GAMEPAD_BUTTON_SOUTH;
                auto** bindings = SDL_GetGamepadBindings(gamepad, nullptr);
                for (auto** entry = bindings; entry && *entry; ++entry)
                {
                    const auto& binding = **entry;
                    if (binding.input_type == SDL_GAMEPAD_BINDTYPE_BUTTON &&
                        binding.output_type == SDL_GAMEPAD_BINDTYPE_BUTTON &&
                        binding.output.button == button && binding.input.button >= 0 && binding.input.button < 64)
                        confirm |= x86::reg64{1} << binding.input.button;
                }
                SDL_free(bindings);
                SDL_CloseGamepad(gamepad);
            }
        }
        // Raw joysticks without an SDL mapping use the usual first button.
        m_menuConfirmButtons = confirm ? confirm : 1;
    }
    return true;
}

void Gamepad::reconnect()
{
    if (m_joystick)
    {
        if (SDL_JoystickConnected(m_joystick))
            return;
        SDL_CloseJoystick(m_joystick);
        m_joystick = nullptr;
    }
    if (!SDL_HasJoystick())
        return;

    SDL_JoystickID* ids = SDL_GetJoysticks(nullptr);
    for (const auto* id = ids; id && *id; ++id)
    {
        const SDL_GUID guid = SDL_GetJoystickGUIDForID(*id);
        if (m_guid && std::memcmp(&guid, &*m_guid, sizeof(guid)) != 0)
            continue;
        if (SDL_GetJoystickFromID(*id))
            continue;
        if (openJoystick(*id))
            break;
    }
    SDL_free(ids);
}

x86::reg32 Gamepad::getCount()
{
    int count = 0;
    SDL_JoystickID *ids = SDL_GetJoysticks(&count);
    SDL_free(ids);
    return (x86::reg32)count;
}

x86::reg32 Gamepad::connectedSlots()
{
    JoystickLock lock;
    x86::reg32 connected = 0;
    for (x86::reg32 slot = 0; slot < s_gamepads.size(); ++slot)
    {
        if (auto* pad = s_gamepads[slot])
        {
            pad->reconnect();
            if (pad->m_joystick)
                connected |= x86::reg32{1} << slot;
        }
    }
    return connected;
}

x86::reg32 Gamepad::getButtonCount() const
{
    // The game uses these capabilities to validate saved bindings. Expose
    // the primary DirectInput layout even while its SDL joystick is absent.
    if (m_index == 0)
        return 16;
    JoystickLock lock;
    return m_joystick ? std::max(0, SDL_GetNumJoystickButtons(m_joystick)) : 0;
}

x86::reg32 Gamepad::getAxesCount() const
{
    if (m_index == 0)
        return 6;
    JoystickLock lock;
    return m_joystick ? std::max(0, SDL_GetNumJoystickAxes(m_joystick)) : 0;
}

GamepadState Gamepad::getState()
{
    JoystickLock lock;
    reconnect();
    GamepadState result{};
    if (!m_joystick)
        return result;

    const int buttons = std::min(64, SDL_GetNumJoystickButtons(m_joystick));
    const int axes = std::min(static_cast<int>(std::size(result.axes)), SDL_GetNumJoystickAxes(m_joystick));
    for (int button = 0; button < buttons; ++button)
    {
        if (SDL_GetJoystickButton(m_joystick, button))
            result.buttons |= x86::reg64{1} << button;
    }
    for (int axis = 0; axis < axes; ++axis)
    {
        result.axes[axis] = SDL_GetJoystickAxis(m_joystick, axis);
    }
    return result;
}

void migratePrimaryGamepadLayout(WinApplication* app, x86::reg32 saved, x86::reg32 detected)
{
    constexpr x86::reg32 nameOffset = 0x04;
    constexpr x86::reg32 buttonsOffset = 0x38;
    constexpr x86::reg32 axesOffset = 0x40;
    if (std::memcmp(&app->getMemory<char>(saved + nameOffset), Gamepad::name, sizeof(Gamepad::name)) != 0 ||
        std::memcmp(&app->getMemory<char>(detected + nameOffset), Gamepad::name, sizeof(Gamepad::name)) != 0)
        return;

    // Older builds saved the physical button and axis masks in this record.
    // Bring those fields up to date before the game's device comparison.
    app->getMemory<x86::reg32>(saved + buttonsOffset) = app->getMemory<x86::reg32>(detected + buttonsOffset);
    app->getMemory<x86::reg32>(saved + axesOffset) = app->getMemory<x86::reg32>(detected + axesOffset);
}

void beginGamepadBinding()
{
    s_heldBindingButtons.fill(0);
}

void rememberHeldGamepadButtons(WinApplication* app, x86::reg32 slot, x86::reg32 sample)
{
    s_heldBindingButtons[slot] = app->getMemory<x86::reg32>(sample + bindingButtonMask);
}

void filterHeldGamepadButtons(WinApplication* app, x86::reg32 slot, x86::reg32 sample)
{
    auto& held = s_heldBindingButtons[slot];
    if (!held)
        return;

    auto mask = app->getMemory<x86::reg32>(sample + bindingButtonMask);
    // A held button becomes eligible again as soon as a sample shows it up.
    held &= mask;
    mask &= ~held;
    for (x86::reg32 button = 0; button < 32; ++button)
    {
        if (held & (x86::reg32{1} << button))
            app->getMemory<x86::reg8>(sample + bindingButtonBytes + button) = 0;
    }
}

bool raceBindingsNeedRefresh()
{
    return s_raceConnectedSlots && Gamepad::connectedSlots() != *s_raceConnectedSlots;
}

x86::reg32 raceBindings(WinApplication* app, x86::reg32 configured, std::optional<MemMap>& fallback)
{
    constexpr x86::reg32 splitScreenBindings = 0x6fd240;
    constexpr x86::reg32 singleKeyboardDefaults = 0x490430;
    constexpr x86::reg32 splitKeyboardDefaults = 0x490464;
    constexpr x86::reg32 actionsPerPlayer = 13;
    constexpr auto bindingSize = sizeof(x86::reg32);

    const auto connected = Gamepad::connectedSlots();
    s_raceConnectedSlots = connected;
    const bool splitScreen = configured == splitScreenBindings;
    const auto defaults = splitScreen ? splitKeyboardDefaults : singleKeyboardDefaults;
    const auto count = splitScreen ? 2 * actionsPerPlayer : actionsPerPlayer;
    std::array<x86::reg32, 2 * actionsPerPlayer> bindings;
    bool changed = false;
    for (x86::reg32 action = 0; action < count; ++action)
    {
        const auto offset = action * bindingSize;
        const x86::reg32 saved = app->getMemory<x86::reg32>(configured + offset);
        const auto type = saved & 0xff;
        const auto slot = saved >> 28;
        if (type >= 1 && type <= 3 && !(connected & (x86::reg32{1} << slot)))
        {
            bindings[action] = app->getMemory<x86::reg32>(defaults + offset);
            changed = true;
        }
        else
        {
            bindings[action] = saved;
        }
    }
    if (!changed)
        return configured;

    // The race copies this temporary table into its active controls. The
    // Controls menu and the save file still use the original assignments.
    const auto bytes = count * bindingSize;
    const auto address = fallback.emplace(bytes).getBlockStart();
    std::memcpy(&app->getMemory<void>(address), bindings.data(), bytes);
    return address;
}

}
