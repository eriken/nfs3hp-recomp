#ifndef LIB_GAMEPAD_H_
#define LIB_GAMEPAD_H_

#include <lib/winapp.h>
#include <SDL3/SDL.h>
#include <optional>


namespace win32
{

enum InputType
{
    InputType_Keyboard,
    InputType_Mouse,
    InputType_Gamepad
};

class Input : public GenericResource
{
public:
    virtual x86::reg32 getButtonCount() const;
    virtual x86::reg32 getAxesCount() const;
    static void poll();
};

class Keyboard : public Input
{
};

class Mouse : public Input
{
};

struct GamepadState
{
    x86::reg64  buttons;
    x86::sreg16 axes[10];
    x86::reg8   hats[10];
};

class Gamepad : public Input
{
public:
    Gamepad(x86::reg32 gamepadIndex);
    ~Gamepad();

    virtual x86::reg32 getButtonCount() const;
    virtual x86::reg32 getAxesCount() const;

    static x86::reg32 getCount();
    static x86::reg32 connectedSlots();
    static constexpr x86::reg32 maxSlots = 16;
    static constexpr char name[] = "NFS Gamepad";

    GamepadState getState();
    static void updateKeys();
private:
    bool openJoystick(SDL_JoystickID id);
    void reconnect();

    x86::reg32 m_index;
    SDL_Joystick* m_joystick = nullptr;
    std::optional<SDL_GUID> m_guid;
    x86::reg64 m_menuConfirmButtons = 1;
};

void migratePrimaryGamepadLayout(WinApplication* app, x86::reg32 saved, x86::reg32 detected);
void beginGamepadBinding();
void rememberHeldGamepadButtons(WinApplication* app, x86::reg32 slot, x86::reg32 sample);
void filterHeldGamepadButtons(WinApplication* app, x86::reg32 slot, x86::reg32 sample);
bool raceBindingsNeedRefresh();
x86::reg32 raceBindings(WinApplication* app, x86::reg32 configured, std::optional<MemMap>& fallback);

}

#endif
