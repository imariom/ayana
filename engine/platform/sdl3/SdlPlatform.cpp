// SDL3 implementation of the Platform interface.

#include "ayana/core/Log.h"
#include "ayana/platform/Platform.h"

#include <SDL3/SDL.h>

#if defined(SDL_PLATFORM_MACOS)
#include "SdlCocoa.h"
#define AYANA_COCOA 1
#endif

#include <algorithm>
#include <filesystem>
#include <mutex>
#include <unordered_map>

namespace ayana::platform {

int runProgram(const std::vector<std::string>& args, std::string* output, bool errors) {
    if (args.empty()) return -1;
    std::vector<const char*> argv;
    for (const std::string& a : args) argv.push_back(a.c_str());
    argv.push_back(nullptr);
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data());
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
    if (errors) SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
    else SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_Process* process = SDL_CreateProcessWithProperties(props);
    SDL_DestroyProperties(props);
    if (!process) return -1;
    size_t size = 0;
    int code = -1;
    void* data = SDL_ReadProcess(process, &size, &code); // reads to the end, then waits for it
    if (data && output) output->assign(static_cast<const char*>(data), size);
    SDL_free(data);
    SDL_DestroyProcess(process);
    return code;
}

namespace {

Key translateScancode(SDL_Scancode sc) {
    if (sc >= SDL_SCANCODE_A && sc <= SDL_SCANCODE_Z)
        return static_cast<Key>(static_cast<int>(Key::A) + (sc - SDL_SCANCODE_A));
    if (sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_9)
        return static_cast<Key>(static_cast<int>(Key::Num1) + (sc - SDL_SCANCODE_1));
    if (sc >= SDL_SCANCODE_F1 && sc <= SDL_SCANCODE_F12)
        return static_cast<Key>(static_cast<int>(Key::F1) + (sc - SDL_SCANCODE_F1));
    if (sc >= SDL_SCANCODE_KP_1 && sc <= SDL_SCANCODE_KP_9)
        return static_cast<Key>(static_cast<int>(Key::Keypad1) + (sc - SDL_SCANCODE_KP_1));
    switch (sc) {
    case SDL_SCANCODE_KP_0: return Key::Keypad0;
    case SDL_SCANCODE_KP_PERIOD: return Key::KeypadPeriod;
    case SDL_SCANCODE_KP_DIVIDE: return Key::KeypadDivide;
    case SDL_SCANCODE_KP_MULTIPLY: return Key::KeypadMultiply;
    case SDL_SCANCODE_KP_MINUS: return Key::KeypadMinus;
    case SDL_SCANCODE_KP_PLUS: return Key::KeypadPlus;
    case SDL_SCANCODE_KP_ENTER: return Key::KeypadEnter;
    case SDL_SCANCODE_NUMLOCKCLEAR: return Key::NumLock;
    case SDL_SCANCODE_CAPSLOCK: return Key::CapsLock;
    case SDL_SCANCODE_PRINTSCREEN: return Key::PrintScreen;
    case SDL_SCANCODE_SCROLLLOCK: return Key::ScrollLock;
    case SDL_SCANCODE_PAUSE: return Key::Pause;
    case SDL_SCANCODE_0: return Key::Num0;
    case SDL_SCANCODE_ESCAPE: return Key::Escape;
    case SDL_SCANCODE_RETURN: return Key::Enter;
    case SDL_SCANCODE_TAB: return Key::Tab;
    case SDL_SCANCODE_BACKSPACE: return Key::Backspace;
    case SDL_SCANCODE_SPACE: return Key::Space;
    case SDL_SCANCODE_DELETE: return Key::Delete;
    case SDL_SCANCODE_INSERT: return Key::Insert;
    case SDL_SCANCODE_HOME: return Key::Home;
    case SDL_SCANCODE_END: return Key::End;
    case SDL_SCANCODE_PAGEUP: return Key::PageUp;
    case SDL_SCANCODE_PAGEDOWN: return Key::PageDown;
    case SDL_SCANCODE_LEFT: return Key::Left;
    case SDL_SCANCODE_RIGHT: return Key::Right;
    case SDL_SCANCODE_UP: return Key::Up;
    case SDL_SCANCODE_DOWN: return Key::Down;
    case SDL_SCANCODE_LSHIFT: return Key::LeftShift;
    case SDL_SCANCODE_RSHIFT: return Key::RightShift;
    case SDL_SCANCODE_LCTRL: return Key::LeftCtrl;
    case SDL_SCANCODE_RCTRL: return Key::RightCtrl;
    case SDL_SCANCODE_LALT: return Key::LeftAlt;
    case SDL_SCANCODE_RALT: return Key::RightAlt;
    case SDL_SCANCODE_LGUI: return Key::LeftSuper;
    case SDL_SCANCODE_RGUI: return Key::RightSuper;
    case SDL_SCANCODE_MINUS: return Key::Minus;
    case SDL_SCANCODE_EQUALS: return Key::Equals;
    case SDL_SCANCODE_LEFTBRACKET: return Key::LeftBracket;
    case SDL_SCANCODE_RIGHTBRACKET: return Key::RightBracket;
    case SDL_SCANCODE_BACKSLASH: return Key::Backslash;
    case SDL_SCANCODE_SEMICOLON: return Key::Semicolon;
    case SDL_SCANCODE_APOSTROPHE: return Key::Apostrophe;
    case SDL_SCANCODE_COMMA: return Key::Comma;
    case SDL_SCANCODE_PERIOD: return Key::Period;
    case SDL_SCANCODE_SLASH: return Key::Slash;
    case SDL_SCANCODE_GRAVE: return Key::Grave;
    default: return Key::Unknown;
    }
}

Modifiers translateMods(SDL_Keymod m) {
    return {(m & SDL_KMOD_SHIFT) != 0, (m & SDL_KMOD_CTRL) != 0, (m & SDL_KMOD_ALT) != 0,
            (m & SDL_KMOD_GUI) != 0};
}

MouseButton translateMouseButton(Uint8 b) {
    switch (b) {
    case SDL_BUTTON_RIGHT: return MouseButton::Right;
    case SDL_BUTTON_MIDDLE: return MouseButton::Middle;
    case SDL_BUTTON_X1: return MouseButton::X1;
    case SDL_BUTTON_X2: return MouseButton::X2;
    default: return MouseButton::Left;
    }
}

class SdlWindow final : public Window {
public:
    // `owned`: it's closed with this.
    SdlWindow(SDL_Window* window, SurfaceKind surface, bool owned = true) : m_window(window), m_owned(owned), m_surfaceKind(surface) {
#if defined(SDL_PLATFORM_APPLE)
        if (surface == SurfaceKind::MetalLayer) m_metalView = SDL_Metal_CreateView(window);
#endif
    }

    ~SdlWindow() override {
#if defined(AYANA_COCOA)
        if (m_integratedTitleBar) cocoa::disableIntegratedTitleBar(m_window);
#endif
#if defined(SDL_PLATFORM_APPLE)
        if (m_metalView) SDL_Metal_DestroyView(m_metalView);
#endif
        if (m_owned) SDL_DestroyWindow(m_window);
    }

    u32 id() const override { return SDL_GetWindowID(m_window); }
    void sizeInPoints(i32& w, i32& h) const override { SDL_GetWindowSize(m_window, &w, &h); }
    void sizeInPixels(i32& w, i32& h) const override { SDL_GetWindowSizeInPixels(m_window, &w, &h); }
    f32 pixelDensity() const override { return SDL_GetWindowPixelDensity(m_window); }
    f32 displayScale() const override { return SDL_GetWindowDisplayScale(m_window); }
    void setTitle(std::string_view title) override { SDL_SetWindowTitle(m_window, std::string(title).c_str()); }
    void setIcon(u32 width, u32 height, std::span<const u8> rgba) override {
        if (rgba.size() != static_cast<usize>(width) * height * 4) return;
        std::vector<u8> pixels(rgba.begin(), rgba.end()); // SDL wants them writable, and copies them
        SDL_Surface* icon = SDL_CreateSurfaceFrom(static_cast<int>(width), static_cast<int>(height), SDL_PIXELFORMAT_RGBA32,
                                                  pixels.data(), static_cast<int>(width) * 4);
        if (!icon || !SDL_SetWindowIcon(m_window, icon)) log::debug("No window icon: {}", SDL_GetError());
        SDL_DestroySurface(icon);
    }
    void setTextInput(bool on) override {
        SDL_Window* w = keyboardWindow();
        if (on == SDL_TextInputActive(w)) return;
        if (on) SDL_StartTextInput(w);
        else SDL_StopTextInput(w);
    }
    void setSize(i32 w, i32 h) override {
        if (SDL_GetWindowFlags(m_window) & SDL_WINDOW_MAXIMIZED) SDL_RestoreWindow(m_window);
        SDL_SetWindowSize(m_window, w, h);
        SDL_SyncWindow(m_window);
    }
    void setResizable(bool on) override {
        SDL_SetWindowResizable(m_window, on);
#if defined(AYANA_COCOA)
        cocoa::syncZoomButton(m_window);
#endif
    }
    void center() override {
        const SDL_DisplayID d = SDL_GetDisplayForWindow(m_window);
        SDL_SetWindowPosition(m_window, static_cast<int>(SDL_WINDOWPOS_CENTERED_DISPLAY(d)),
                              static_cast<int>(SDL_WINDOWPOS_CENTERED_DISPLAY(d)));
        SDL_SyncWindow(m_window);
    }
    void placeInRow(i32 index) override {
        SDL_Rect usable{};
        if (!SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(m_window), &usable) || usable.w <= 0 || usable.h <= 0) return;
        int top = 0, left = 0, bottom = 0, right = 0;
        SDL_GetWindowBordersSize(m_window, &top, &left, &bottom, &right);
        const int each = usable.w / 3, w = each - left - right - 8, h = w * 9 / 16;
        SDL_SetWindowSize(m_window, w, h);
        SDL_SetWindowPosition(m_window, usable.x + usable.w - each * (index % 3 + 1) + left + 4, usable.y + usable.h - h - bottom - 4);
        SDL_SyncWindow(m_window);
    }
    void fillScreen() override {
        SDL_Rect usable{};
        if (!SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(m_window), &usable) || usable.w <= 0 || usable.h <= 0) return;
        if (SDL_GetWindowFlags(m_window) & SDL_WINDOW_MAXIMIZED) SDL_RestoreWindow(m_window);
        int top = 0, left = 0, bottom = 0, right = 0; // the system's title bar and edges go around the size
        SDL_GetWindowBordersSize(m_window, &top, &left, &bottom, &right);
        SDL_SetWindowSize(m_window, usable.w - left - right, usable.h - top - bottom);
        SDL_SetWindowPosition(m_window, usable.x + left, usable.y + top);
        SDL_SyncWindow(m_window);
        int x = 0, y = 0, w = 0, h = 0;
        SDL_GetWindowPosition(m_window, &x, &y);
        SDL_GetWindowSize(m_window, &w, &h);
        log::debug("Window: {} x {} at {}, {} (the screen has {} x {} at {}, {}; its borders {} {} {} {})", w, h, x, y, usable.w, usable.h, usable.x, usable.y, top, left, bottom, right);
    }
#if defined(AYANA_COCOA)
    void setSystemButtonsHidden(bool hidden) override { cocoa::setWindowButtonsHidden(m_window, hidden); }
    float cornerRadius() const override { return fullscreen() ? 0.0f : cocoa::windowCornerRadius(m_window); }
#endif
    void setFullscreen(bool on) override {
        SDL_SetWindowFullscreenMode(m_window, nullptr); // borderless, at the desktop's resolution
        SDL_SetWindowFullscreen(m_window, on);
        SDL_SyncWindow(m_window);
    }
    bool fullscreen() const override { return (SDL_GetWindowFlags(m_window) & SDL_WINDOW_FULLSCREEN) != 0; }
    void setMinimumSize(i32 w, i32 h) override {
        // Never more than the screen can show (a large UI scale on a small screen): then the window can still be
        // placed, and its contents share what there is.
        SDL_Rect usable{};
        if (SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(m_window), &usable) && usable.w > 0 && usable.h > 0) {
            w = w < usable.w ? w : usable.w;
            h = h < usable.h ? h : usable.h;
        }
        SDL_SetWindowMinimumSize(m_window, w, h);
        i32 cw = 0, ch = 0;
        SDL_GetWindowSize(m_window, &cw, &ch);
        if (cw < w || ch < h) SDL_SetWindowSize(m_window, cw < w ? w : cw, ch < h ? h : ch);
    }
    void setRelativeMouseMode(bool enabled) override {
        SDL_Window* target = enabled ? keyboardWindow() : nullptr;
        if (target == m_relative) return;
        // By id: the one it was on may have been closed since.
        if (m_relative)
            if (SDL_Window* before = SDL_GetWindowFromID(m_relativeId)) SDL_SetWindowRelativeMouseMode(before, false);
        if (target) SDL_SetWindowRelativeMouseMode(target, true);
        m_relative = target;
        m_relativeId = target ? SDL_GetWindowID(target) : 0;
    }
    void setAbove(bool above) override {
        if (above == ((SDL_GetWindowFlags(m_window) & SDL_WINDOW_ALWAYS_ON_TOP) != 0)) return;
        SDL_SetWindowAlwaysOnTop(m_window, above);
    }
    void* nativeWindow() const override { return m_window; }

    void minimize() override { SDL_MinimizeWindow(m_window); }
    void toggleMaximize() override {
        if (isMaximized()) SDL_RestoreWindow(m_window);
        else SDL_MaximizeWindow(m_window);
    }
    bool isMaximized() const override { return (SDL_GetWindowFlags(m_window) & SDL_WINDOW_MAXIMIZED) != 0; }

    // Borderless window: SDL asks hitTest() where each press lands, so the OS
    // moves the window from the drag region and resizes it from the edges.
    bool setCustomChrome() override {
        if (!(SDL_GetWindowFlags(m_window) & SDL_WINDOW_BORDERLESS)) return false;
        m_customChrome = SDL_SetWindowHitTest(m_window, &SdlWindow::hitTest, this);
        return m_customChrome;
    }

    void setTitleBarDragRegion(const RectF& drag, const std::vector<RectF>& interactive) override {
#if defined(AYANA_COCOA)
        if (m_integratedTitleBar) cocoa::setDragRegion(m_window, drag, interactive);
#endif
        m_drag = drag;
        m_interactive = interactive;
    }

#if defined(AYANA_COCOA)
    bool setIntegratedTitleBar(float height) override {
        m_integratedTitleBar = cocoa::enableIntegratedTitleBar(m_window, height);
        return m_integratedTitleBar;
    }
    float titleBarLeftInset() const override {
        return m_integratedTitleBar ? cocoa::titleBarLeftInset(m_window) : 0.0f;
    }
    bool snapshotNativeChrome(const std::string& path) override { return cocoa::snapshotChrome(m_window, path); }
    void postTestScroll(float dx, float dy) override { cocoa::postTrackpadScroll(m_window, dx, dy); }
    void postTestMouse(TestMouse phase, float x, float y) override {
        // SDL's Cocoa backend reads button positions from the real cursor: put it there first.
        if (phase == TestMouse::Move) SDL_WarpMouseInWindow(m_window, x, y);
        cocoa::postMouse(m_window, static_cast<int>(phase), x, y);
    }
#endif

    NativeSurface nativeSurface() const override {
        NativeSurface s;
#if defined(SDL_PLATFORM_APPLE)
        if (m_surfaceKind == SurfaceKind::MetalLayer && m_metalView) {
            s.kind = SurfaceKind::MetalLayer;
            s.handle = SDL_Metal_GetLayer(m_metalView);
        }
#else
        // Windows / Linux: the OS window for Vulkan (and later D3D12).
        const SDL_PropertiesID props = SDL_GetWindowProperties(m_window);
        if (void* hwnd = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr)) {
            s.kind = SurfaceKind::Win32Window;
            s.handle = hwnd;
            s.display = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WIN32_INSTANCE_POINTER, nullptr);
        } else if (void* wl = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, nullptr)) {
            s.kind = SurfaceKind::WaylandSurface;
            s.handle = wl;
            s.display = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER, nullptr);
        } else if (const Sint64 xwin = SDL_GetNumberProperty(props, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0)) {
            s.kind = SurfaceKind::XlibWindow;
            s.handle = reinterpret_cast<void*>(static_cast<uintptr_t>(xwin));
            s.display = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, nullptr);
        }
#endif
        return s;
    }

private:
    static SDL_HitTestResult SDLCALL hitTest(SDL_Window* window, const SDL_Point* p, void* data) {
        const auto* self = static_cast<const SdlWindow*>(data);
        int w = 0, h = 0;
        SDL_GetWindowSize(window, &w, &h);
        const float x = static_cast<float>(p->x), y = static_cast<float>(p->y);
        if (!self->isMaximized()) { // resize edges and corners
            constexpr float e = 6.0f;
            const bool l = x < e, r = x >= static_cast<float>(w) - e, t = y < e, b = y >= static_cast<float>(h) - e;
            if (t && l) return SDL_HITTEST_RESIZE_TOPLEFT;
            if (t && r) return SDL_HITTEST_RESIZE_TOPRIGHT;
            if (b && l) return SDL_HITTEST_RESIZE_BOTTOMLEFT;
            if (b && r) return SDL_HITTEST_RESIZE_BOTTOMRIGHT;
            if (t) return SDL_HITTEST_RESIZE_TOP;
            if (b) return SDL_HITTEST_RESIZE_BOTTOM;
            if (l) return SDL_HITTEST_RESIZE_LEFT;
            if (r) return SDL_HITTEST_RESIZE_RIGHT;
        }
        auto inside = [&](const RectF& rc) { return x >= rc.x && y >= rc.y && x < rc.x + rc.w && y < rc.y + rc.h; };
        if (!inside(self->m_drag)) return SDL_HITTEST_NORMAL;
        for (const RectF& rc : self->m_interactive)
            if (inside(rc)) return SDL_HITTEST_NORMAL;
        return SDL_HITTEST_DRAGGABLE;
    }

    SDL_Window* keyboardWindow() const {
        SDL_Window* w = SDL_GetKeyboardFocus();
        return w ? w : m_window;
    }

    SDL_Window* m_window = nullptr;
    bool m_owned = true;
    SDL_Window* m_relative = nullptr; // the window in relative mouse mode
    SDL_WindowID m_relativeId = 0;
    [[maybe_unused]] SurfaceKind m_surfaceKind = SurfaceKind::None; // read only on macOS
    [[maybe_unused]] bool m_integratedTitleBar = false;              // read only on macOS
    bool m_customChrome = false;
    RectF m_drag;
    std::vector<RectF> m_interactive;
#if defined(SDL_PLATFORM_APPLE)
    SDL_MetalView m_metalView = nullptr;
#endif
};

class SdlProgram final : public Program {
public:
    explicit SdlProgram(SDL_Process* process) : m_process(process) {}
    ~SdlProgram() override { SDL_DestroyProcess(m_process); }
    SdlProgram(const SdlProgram&) = delete;
    SdlProgram& operator=(const SdlProgram&) = delete;
    bool running() override { return !SDL_WaitProcess(m_process, false, nullptr); }
    void stop() override { SDL_KillProcess(m_process, false); }
    void kill() override { SDL_KillProcess(m_process, true); }
    std::string output() override {
        std::string text;
        SDL_IOStream* out = SDL_GetProcessOutput(m_process);
        char part[4096];
        for (size_t n = 0; out && text.size() < 256 * 1024 && (n = SDL_ReadIO(out, part, sizeof(part))) > 0;) text.append(part, n);
        return text;
    }

private:
    SDL_Process* m_process;
};

class SdlPlatform final : public Platform {
public:
    SdlPlatform() {
        SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
        if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD | SDL_INIT_EVENTS)) {
            log::error("SDL_Init failed: {}", SDL_GetError());
            return;
        }
#if defined(__APPLE__)
        cocoa::watchScrolling();
#endif
        int linked = SDL_GetVersion();
        log::info("Platform: SDL {}.{}.{}", SDL_VERSIONNUM_MAJOR(linked), SDL_VERSIONNUM_MINOR(linked),
                  SDL_VERSIONNUM_MICRO(linked));
    }

    ~SdlPlatform() override {
        for (auto& [id, pad] : m_gamepads) SDL_CloseGamepad(pad);
        SDL_Quit();
    }

    std::string_view name() const override { return "sdl3"; }

    std::unique_ptr<Window> createWindow(const WindowDesc& desc) override {
        SDL_WindowFlags flags = 0;
        if (desc.resizable) flags |= SDL_WINDOW_RESIZABLE;
        if (desc.highDpi) flags |= SDL_WINDOW_HIGH_PIXEL_DENSITY;
        if (desc.maximized) flags |= SDL_WINDOW_MAXIMIZED;
        if (desc.borderless) flags |= SDL_WINDOW_BORDERLESS;
        if (desc.surface == SurfaceKind::MetalLayer) flags |= SDL_WINDOW_METAL;
        SDL_Window* w = SDL_CreateWindow(desc.title.c_str(), desc.width, desc.height, flags);
        if (!w) {
            log::error("SDL_CreateWindow failed: {}", SDL_GetError());
            return nullptr;
        }
        return std::make_unique<SdlWindow>(w, desc.surface);
    }

    std::unique_ptr<Window> adoptWindow(void* native, SurfaceKind surface) override {
        auto* w = static_cast<SDL_Window*>(native);
        if (!w) return nullptr;
#if defined(AYANA_COCOA)
        cocoa::joinFullscreen(w);
#endif
        return std::make_unique<SdlWindow>(w, surface, false);
    }
    bool focused() const override { return SDL_GetKeyboardFocus() != nullptr; }

    void setNativeEventHook(NativeEventHook hook) override { m_hook = std::move(hook); }

#if defined(AYANA_COCOA)
    bool setNativeMenuBar(const std::vector<MenuItem>& menus, const AppMenuInfo& app) override {
        return cocoa::setMenuBar(menus, app);
    }
#endif

    bool pollEvents(std::vector<Event>& out) override {
        // Results of file dialogs (their callbacks may run on another thread).
        std::vector<std::function<void()>> done;
        {
            std::lock_guard lock(m_mainMutex);
            done.swap(m_mainQueue);
        }
        for (auto& fn : done) fn();
        bool running = true;
        SDL_Event se;
        while (SDL_PollEvent(&se)) {
            if (m_hook) m_hook(&se);
            Event e;
            switch (se.type) {
            case SDL_EVENT_QUIT:
                e.type = EventType::Quit;
                running = false;
                break;
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED: e.type = EventType::WindowCloseRequested; break;
            case SDL_EVENT_WINDOW_RESIZED: e.type = EventType::WindowResized; break;
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: e.type = EventType::WindowPixelSizeChanged; break;
            case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED: e.type = EventType::WindowScaleChanged; break;
            case SDL_EVENT_WINDOW_FOCUS_GAINED: e.type = EventType::WindowFocusGained; break;
            case SDL_EVENT_WINDOW_FOCUS_LOST: e.type = EventType::WindowFocusLost; break;
            case SDL_EVENT_KEY_DOWN:
            case SDL_EVENT_KEY_UP:
                e.type = se.type == SDL_EVENT_KEY_DOWN ? EventType::KeyDown : EventType::KeyUp;
                e.windowId = se.key.windowID;
                e.key = translateScancode(se.key.scancode);
                e.repeat = se.key.repeat;
                e.mods = translateMods(se.key.mod);
                break;
            case SDL_EVENT_DROP_FILE:
                e.type = EventType::FileDropped;
                e.windowId = se.drop.windowID;
                e.text = se.drop.data ? se.drop.data : "";
                break;
            case SDL_EVENT_TEXT_INPUT:
                e.type = EventType::TextInput;
                e.windowId = se.text.windowID;
                e.text = se.text.text ? se.text.text : "";
                break;
            case SDL_EVENT_MOUSE_MOTION:
                e.type = EventType::MouseMove;
                e.windowId = se.motion.windowID;
                e.x = se.motion.x;
                e.y = se.motion.y;
                e.dx = se.motion.xrel;
                e.dy = se.motion.yrel;
                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
            case SDL_EVENT_MOUSE_BUTTON_UP:
                e.type = se.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? EventType::MouseButtonDown
                                                                : EventType::MouseButtonUp;
                e.windowId = se.button.windowID;
                e.mouseButton = translateMouseButton(se.button.button);
                e.x = se.button.x;
                e.y = se.button.y;
                break;
            case SDL_EVENT_MOUSE_WHEEL:
                e.type = EventType::MouseWheel;
                e.windowId = se.wheel.windowID;
                e.wheelX = se.wheel.x;
                e.wheelY = se.wheel.y;
#if defined(__APPLE__)
                if (const cocoa::TrackpadScroll s = cocoa::takeScroll(); s.trackpad) {
                    // SDL gives a tenth of the points, as the content goes: with "natural" scrolling that's where the fingers go.
                    const float way = se.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? 10.0f : -10.0f;
                    e.trackpad = true;
                    e.began = s.began;
                    e.dx = -se.wheel.x * way;
                    e.dy = se.wheel.y * way;
                }
#endif
                break;
            case SDL_EVENT_PINCH_UPDATE:
                e.type = EventType::Pinch;
                e.windowId = se.pinch.windowID;
                e.scale = se.pinch.scale;
                break;
            case SDL_EVENT_GAMEPAD_ADDED:
                if (SDL_Gamepad* pad = SDL_OpenGamepad(se.gdevice.which)) {
                    m_gamepads[se.gdevice.which] = pad;
                    log::info("Gamepad connected: {}", SDL_GetGamepadName(pad));
                }
                e.type = EventType::GamepadAdded;
                e.gamepadId = se.gdevice.which;
                break;
            case SDL_EVENT_GAMEPAD_REMOVED:
                if (auto it = m_gamepads.find(se.gdevice.which); it != m_gamepads.end()) {
                    SDL_CloseGamepad(it->second);
                    m_gamepads.erase(it);
                    log::info("Gamepad disconnected");
                }
                e.type = EventType::GamepadRemoved;
                e.gamepadId = se.gdevice.which;
                break;
            case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
            case SDL_EVENT_GAMEPAD_BUTTON_UP:
                if (se.gbutton.button >= static_cast<Uint8>(GamepadButton::Count)) break;
                e.type = se.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ? EventType::GamepadButtonDown
                                                                  : EventType::GamepadButtonUp;
                e.gamepadId = se.gbutton.which;
                e.gamepadButton = static_cast<GamepadButton>(se.gbutton.button);
                break;
            case SDL_EVENT_GAMEPAD_AXIS_MOTION:
                if (se.gaxis.axis >= static_cast<Uint8>(GamepadAxis::Count)) break;
                e.type = EventType::GamepadAxisMoved;
                e.gamepadId = se.gaxis.which;
                e.gamepadAxis = static_cast<GamepadAxis>(se.gaxis.axis);
                e.axisValue = se.gaxis.value < 0 ? static_cast<f32>(se.gaxis.value) / 32768.0f
                                                 : static_cast<f32>(se.gaxis.value) / 32767.0f;
                break;
            default: break;
            }
            if (se.type >= SDL_EVENT_WINDOW_FIRST && se.type <= SDL_EVENT_WINDOW_LAST) {
                e.windowId = se.window.windowID;
                e.width = se.window.data1;
                e.height = se.window.data2;
            }
            if (e.type != EventType::None) out.push_back(e);
        }
        return running;
    }

    u64 ticksNanoseconds() const override { return SDL_GetTicksNS(); }

    void showOpenFileDialog(Window* parent, std::vector<FileFilter> filters, std::string defaultLocation, bool multiple,
                            FileDialogCallback callback) override {
        auto* req = makeRequest(std::move(filters), std::move(callback));
        SDL_ShowOpenFileDialog(&SdlPlatform::dialogDone, req, parent ? static_cast<SDL_Window*>(parent->nativeWindow()) : nullptr,
                               req->sdlFilters.data(), static_cast<int>(req->sdlFilters.size()),
                               defaultLocation.empty() ? nullptr : defaultLocation.c_str(), multiple);
    }
    void showSaveFileDialog(Window* parent, std::vector<FileFilter> filters, std::string defaultLocation,
                            FileDialogCallback callback) override {
        auto* req = makeRequest(std::move(filters), std::move(callback));
        SDL_ShowSaveFileDialog(&SdlPlatform::dialogDone, req, parent ? static_cast<SDL_Window*>(parent->nativeWindow()) : nullptr,
                               req->sdlFilters.data(), static_cast<int>(req->sdlFilters.size()),
                               defaultLocation.empty() ? nullptr : defaultLocation.c_str());
    }
    void showOpenFolderDialog(Window* parent, std::string defaultLocation, FileDialogCallback callback) override {
        auto* req = makeRequest({}, std::move(callback));
        SDL_ShowOpenFolderDialog(&SdlPlatform::dialogDone, req, parent ? static_cast<SDL_Window*>(parent->nativeWindow()) : nullptr,
                                 defaultLocation.empty() ? nullptr : defaultLocation.c_str(), false);
    }
    bool openUrl(std::string_view url) override { return SDL_OpenURL(std::string(url).c_str()); }
    bool launchProcess(const std::vector<std::string>& args) override {
        if (args.empty()) return false;
        std::vector<const char*> argv;
        for (const std::string& a : args) argv.push_back(a.c_str());
        argv.push_back(nullptr);
        SDL_Process* process = SDL_CreateProcess(argv.data(), false);
        if (!process) return false;
        SDL_DestroyProcess(process); // only our handle: the program goes on
        return true;
    }
    std::unique_ptr<Program> startProgram(const std::vector<std::string>& args) override {
        if (args.empty()) return nullptr;
        std::vector<const char*> argv;
        for (const std::string& a : args) argv.push_back(a.c_str());
        argv.push_back(nullptr);
        const SDL_PropertiesID props = SDL_CreateProperties();
        SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data());
        SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
        SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
        SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
        SDL_Process* process = SDL_CreateProcessWithProperties(props);
        SDL_DestroyProperties(props);
        return process ? std::make_unique<SdlProgram>(process) : nullptr;
    }
    int runProcess(const std::vector<std::string>& args, std::string* output, bool errors) override { return runProgram(args, output, errors); }
    bool revealInFileManager(std::string_view path) override {
#if defined(AYANA_COCOA)
        return cocoa::revealInFinder(std::string(path));
#else
        std::filesystem::path p(path);
        return SDL_OpenURL(("file://" + (std::filesystem::is_directory(p) ? p : p.parent_path()).string()).c_str());
#endif
    }
    bool moveToTrash(std::string_view path) override {
#if defined(AYANA_COCOA)
        return cocoa::moveToTrash(std::string(path));
#else
        (void)path;
        return false; // the editor asks before deleting permanently
#endif
    }

    void setClipboardText(std::string_view text) override { SDL_SetClipboardText(std::string(text).c_str()); }

    bool systemPrefersDark() const override { return SDL_GetSystemTheme() != SDL_SYSTEM_THEME_LIGHT; }
#if defined(AYANA_COCOA)
    bool systemReducesMotion() const override { return cocoa::reduceMotion(); }
#endif

    std::string clipboardText() const override {
        char* t = SDL_GetClipboardText();
        std::string s = t ? t : "";
        SDL_free(t);
        return s;
    }

    bool rumbleGamepad(u32 gamepadId, f32 low, f32 high, u32 milliseconds) override {
        const auto it = m_gamepads.find(static_cast<SDL_JoystickID>(gamepadId));
        if (it == m_gamepads.end()) return false;
        const auto strength = [](f32 v) { return static_cast<Uint16>(std::clamp(v, 0.0f, 1.0f) * 65535.0f); };
        return SDL_RumbleGamepad(it->second, strength(low), strength(high), milliseconds);
    }

    void setCursorVisible(bool visible) override {
        if (visible) SDL_ShowCursor();
        else SDL_HideCursor();
    }

private:
    NativeEventHook m_hook;

    // A pending file dialog: keeps the filter strings alive until SDL calls back.
    struct DialogRequest {
        SdlPlatform* self = nullptr;
        std::vector<FileFilter> filters;
        std::vector<SDL_DialogFileFilter> sdlFilters;
        FileDialogCallback callback;
    };
    DialogRequest* makeRequest(std::vector<FileFilter> filters, FileDialogCallback callback) {
        auto* req = new DialogRequest{this, std::move(filters), {}, std::move(callback)};
        for (const FileFilter& f : req->filters) req->sdlFilters.push_back({f.name.c_str(), f.extensions.c_str()});
        return req;
    }
    static void SDLCALL dialogDone(void* userdata, const char* const* files, int /*filter*/) {
        auto* req = static_cast<DialogRequest*>(userdata);
        std::vector<std::string> paths;
        if (!files) log::error("File dialog failed: {}", SDL_GetError());
        else
            for (const char* const* f = files; *f; ++f) paths.emplace_back(*f);
        std::lock_guard lock(req->self->m_mainMutex);
        req->self->m_mainQueue.push_back([req, paths = std::move(paths)]() mutable {
            req->callback(std::move(paths));
            delete req;
        });
    }
    std::mutex m_mainMutex;
    std::vector<std::function<void()>> m_mainQueue;
    std::unordered_map<SDL_JoystickID, SDL_Gamepad*> m_gamepads;
};

std::unique_ptr<Platform> createSdlPlatform() { return std::make_unique<SdlPlatform>(); }

} // namespace
void stayInBackground() {
    SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1");
    SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
    SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_RAISED, "0");
}

} // namespace ayana::platform

extern "C" void ayana_register_ayana_platform_sdl3() {
    ayana::platform::registerPlatform("sdl3", &ayana::platform::createSdlPlatform);
}
