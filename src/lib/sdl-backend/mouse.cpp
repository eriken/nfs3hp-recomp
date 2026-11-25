#include <lib/gamepad.h>
#include <algorithm>
#include <atomic>
#include <deque>
#include <mutex>
#include <optional>

namespace win32 {
namespace {
constexpr int motionOnly = -1;
constexpr size_t queueLimit = 64;
constexpr unsigned menuFrame = 1;
constexpr unsigned nativeCursor = 2;

struct MouseEvent
{
    SDL_Point position;
    int button;
    bool down;
    uint32_t time;
};

std::mutex mouseMutex;
std::deque<MouseEvent> events;
std::atomic<unsigned> frameFlags{0};
SDL_WindowID menuWindow = 0;
SDL_FRect menuArea{};
unsigned menuWidth = 0, menuHeight = 0;
unsigned heldButtons = 0, deliveredButtons = 0, cancelledButtons = 0;
uint32_t sequence = 0;
bool menuActive = false;

void cancelInput()
{
    events.clear();
    cancelledButtons |= deliveredButtons;
    heldButtons = deliveredButtons = 0;
}

std::optional<SDL_Point> mapPosition(float x, float y)
{
    if (!(x >= menuArea.x && x < menuArea.x + menuArea.w &&
          y >= menuArea.y && y < menuArea.y + menuArea.h))
        return std::nullopt;
    return SDL_Point{std::min(int(menuWidth) - 1, int((x - menuArea.x) * menuWidth / menuArea.w)),
                     std::min(int(menuHeight) - 1, int((y - menuArea.y) * menuHeight / menuArea.h))};
}

int buttonIndex(Uint8 button)
{
    switch (button) {
    case SDL_BUTTON_LEFT:   return 0;
    case SDL_BUTTON_RIGHT:  return 1;
    case SDL_BUTTON_MIDDLE: return 2;
    case SDL_BUTTON_X1:     return 3;
    default:               return motionOnly;
    }
}

bool SDLCALL watchMouse(void*, SDL_Event* event)
{
    switch (event->type) {
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
    case SDL_EVENT_WINDOW_FOCUS_LOST:
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        break;
    default:
        return true;
    }
    std::lock_guard<std::mutex> lock(mouseMutex);
    if (event->type == SDL_EVENT_WINDOW_FOCUS_LOST || event->type == SDL_EVENT_WINDOW_MOUSE_LEAVE) {
        if (event->window.windowID == menuWindow) {
            cancelInput();
            if (event->type == SDL_EVENT_WINDOW_FOCUS_LOST)
                menuActive = false;
        }
        return true;
    }
    const bool motion = event->type == SDL_EVENT_MOUSE_MOTION;
    if (!menuActive || (motion ? event->motion.windowID : event->button.windowID) != menuWindow)
        return true;
    const auto position = mapPosition(motion ? event->motion.x : event->button.x,
                                      motion ? event->motion.y : event->button.y);
    if (!position) {
        if (heldButtons)
            cancelInput();
        return true;
    }
    const auto time = uint32_t(event->common.timestamp / SDL_NS_PER_MS);
    if (motion) {
        const MouseEvent sample{*position, motionOnly, false, time};
        if (!events.empty() && events.back().button == motionOnly)
            events.back() = sample;
        else if (events.size() < queueLimit)
            events.push_back(sample);
        return true;
    }

    const int button = buttonIndex(event->button.button);
    if (button == motionOnly)
        return true;
    const unsigned mask = 1u << button;
    const bool down = event->type == SDL_EVENT_MOUSE_BUTTON_DOWN;
    if (down == ((heldButtons & mask) != 0))
        return true;
    if (events.size() == queueLimit) {
        cancelInput();
        return true;
    }
    events.push_back({*position, button, down, time});
    heldButtons ^= mask;
    return true;
}
}

Mouse::Mouse()
{
    if (!SDL_AddEventWatch(watchMouse, this))
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Menu mouse unavailable: %s", SDL_GetError());
}

Mouse::~Mouse()
{
    SDL_RemoveEventWatch(watchMouse, this);
    std::lock_guard<std::mutex> lock(mouseMutex);
    cancelInput();
    cancelledButtons = 0;
}

void Mouse::markMenuFrame(bool cursorDrawn)
{
    frameFlags.fetch_or(menuFrame | (cursorDrawn ? nativeCursor : 0));
}

void Mouse::present(SDL_Window* window, SDL_Rect viewport, int drawableWidth, int drawableHeight,
                    unsigned gameWidth, unsigned gameHeight)
{
    const auto flags = frameFlags.exchange(0);
    const bool focused = SDL_GetKeyboardFocus() == window;
    int width = 0, height = 0;
    SDL_GetWindowSize(window, &width, &height);
    const bool active = (flags & menuFrame) && focused && gameWidth && gameHeight &&
        width > 0 && height > 0 && drawableWidth > 0 && drawableHeight > 0 &&
        viewport.w > 0 && viewport.h > 0;
    const auto id = SDL_GetWindowID(window);
    bool hide = false;
    {
        std::lock_guard<std::mutex> lock(mouseMutex);
        if (menuActive && (!active || menuWindow != id))
            cancelInput();
        menuActive = active;
        menuWindow = id;
        if (active) {
            // SDL mouse coordinates are window points. OpenGL's viewport
            // uses drawable pixels, including the Retina scale and black bars.
            const float sx = float(width) / drawableWidth;
            const float sy = float(height) / drawableHeight;
            menuArea = {viewport.x * sx, viewport.y * sy, viewport.w * sx, viewport.h * sy};
            menuWidth = gameWidth;
            menuHeight = gameHeight;
            if ((flags & nativeCursor) && SDL_GetMouseFocus() == window) {
                float x, y;
                SDL_GetMouseState(&x, &y);
                hide = mapPosition(x, y).has_value();
            }
        }
    }
#ifdef __APPLE__
    if (!active && focused && (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN))
        hide = true;
#endif
    const bool visible = SDL_CursorVisible();
    if (hide && visible)
        SDL_HideCursor();
    else if (!hide && !visible)
        SDL_ShowCursor();
}

size_t Mouse::read(Record* records, size_t capacity, bool peek, Cursor cursor, unsigned& cancelled)
{
    std::lock_guard<std::mutex> lock(mouseMutex);
    if (!records) {
        const auto count = std::min(capacity, events.size());
        if (!peek && count)
            cancelInput();
        if (!peek) {
            cancelled = cancelledButtons;
            cancelledButtons = 0;
        }
        return count;
    }
    if (!peek) {
        cancelled = cancelledButtons;
        cancelledButtons = 0;
    }
    size_t count = 0, consumed = 0;
    for (const auto& event : events) {
        if (count == capacity)
            break;
        const auto append = [&](uint32_t offset, uint32_t data) {
            records[count] = {offset, data, event.time, sequence + uint32_t(count)};
            ++count;
        };
        if (cursor.minX <= cursor.maxX && cursor.minY <= cursor.maxY) {
            const int x = std::clamp(event.position.x, cursor.minX, cursor.maxX);
            const int y = std::clamp(event.position.y, cursor.minY, cursor.maxY);
            if (x != cursor.x) {
                append(0, uint32_t(x) - uint32_t(cursor.x));
                cursor.x = x;
            }
            if (y != cursor.y) {
                if (count == capacity)
                    break;
                append(4, uint32_t(y) - uint32_t(cursor.y));
                cursor.y = y;
            }
        }
        if (event.button != motionOnly) {
            if (count == capacity)
                break;
            append(uint32_t(12 + event.button), event.down ? 0x80u : 0u);
            if (!peek)
                deliveredButtons ^= 1u << event.button;
        }
        ++consumed;
        // The guest evaluates the click after processing the batch. Keep
        // subsequent motion from moving the click off its original target.
        if (event.button != motionOnly)
            break;
    }
    if (!peek) {
        events.erase(events.begin(), events.begin() + consumed);
        sequence += uint32_t(count);
    }
    return count;
}
}
