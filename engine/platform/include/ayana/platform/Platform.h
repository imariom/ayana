#pragma once

#include "ayana/core/Types.h"
#include "ayana/platform/Event.h"
#include "ayana/platform/Menu.h"

#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ayana::platform {

// Which native surface a graphics backend needs from the window. The
// platform creates the matching native object (e.g. a CAMetalLayer).
enum class SurfaceKind : u8 { None, MetalLayer, Win32Window, XlibWindow, WaylandSurface, Custom };

struct NativeSurface {
    SurfaceKind kind = SurfaceKind::None;
    void* handle = nullptr;  // CAMetalLayer*, HWND, Window, wl_surface*, ...
    void* display = nullptr; // HINSTANCE, Display*, wl_display*, ...
};

// Rectangle in points, origin at the window's top-left corner.
struct RectF {
    float x = 0, y = 0, w = 0, h = 0;
};

struct WindowDesc {
    std::string title = "Ayana";
    i32 width = 1600; // in points (logical units)
    i32 height = 1000;
    bool resizable = true;
    bool maximized = false;
    bool highDpi = true;
    bool borderless = false; // no OS frame: the app draws its own title bar (see setCustomChrome)
    SurfaceKind surface = SurfaceKind::None;
};

class Window {
public:
    virtual ~Window() = default;

    virtual u32 id() const = 0;
    // Size in points (logical units used for UI layout and mouse coordinates).
    virtual void sizeInPoints(i32& w, i32& h) const = 0;
    // Size in physical pixels (the backbuffer size).
    virtual void sizeInPixels(i32& w, i32& h) const = 0;
    // Pixels per point (2.0 on Retina).
    virtual f32 pixelDensity() const = 0;
    // UI content scale chosen by the user/OS (may differ from pixel density on Windows/Linux).
    virtual f32 displayScale() const = 0;

    virtual void setTitle(std::string_view title) = 0;
    // The window's icon (on macOS the app's, in the Dock): 8-bit RGBA, rows top to bottom. Wayland may not show it.
    virtual void setIcon(u32 /*width*/, u32 /*height*/, std::span<const u8> /*rgba*/) {}
    // Typed text arrives as TextInput events while this is on (the OS may show an on-screen keyboard or an
    // input method window). Cheap to call every frame.
    virtual void setTextInput(bool /*on*/) {}
    // Smallest size (points) the user can resize the window to. Grows the window if needed.
    virtual void setMinimumSize(i32 /*w*/, i32 /*h*/) {}
    // Resizes the window (points). The system may hold it to the minimum size or the screen. For checks, and games'
    // resolution settings (M3-G step 19).
    virtual void setSize(i32 /*w*/, i32 /*h*/) {}
    // Whether the user can resize (and maximize) the window. The Project Hub has a fixed size.
    virtual void setResizable(bool /*on*/) {}
    // Moves the window to the middle of its screen (the Project Hub and its splash).
    virtual void center() {}
    // As large as its screen allows beside the menu bar and the Dock or taskbar, without being maximized: it can still be moved and resized.
    virtual void fillScreen() {}
    // Beside others along the bottom of the screen, a third of it wide: `index` 0 is at the right.
    virtual void placeInRow(i32 /*index*/) {}
    // Hides the system's window buttons (macOS: close, minimize, zoom), for the splash screen.
    virtual void setSystemButtonsHidden(bool /*hidden*/) {}
    // The radius, in points, of the corners the system rounds the window to (0: square, or fullscreen). A frame
    // drawn around the window's edge follows it, so the corners don't cut it off.
    virtual float cornerRadius() const { return 0.0f; }
    // Fullscreen on the window's screen, at the desktop's resolution (borderless), or back to a window (M3-G step 19).
    virtual void setFullscreen(bool /*on*/) {}
    virtual bool fullscreen() const { return false; }

    // --- Integrated title bar (macOS: content under a transparent title bar,
    // like VS Code). Returns false where unsupported; the window then keeps
    // its normal decorations.
    virtual bool setIntegratedTitleBar(float /*heightPoints*/) { return false; }
    // Width (points) reserved at the left of the integrated title bar for the
    // system window buttons (0 when not integrated or in fullscreen).
    virtual float titleBarLeftInset() const { return 0.0f; }
    // --- Custom chrome (borderless windows, Windows/Linux): the app draws the
    // title bar and window buttons; the platform hit-tests the drag region and
    // the resize edges. Returns false where unsupported.
    virtual bool setCustomChrome() { return false; }
    virtual void minimize() {}
    virtual void toggleMaximize() {}
    virtual bool isMaximized() const { return false; }

    // Areas of the integrated title bar / custom chrome bar that move the window
    // when dragged: `drag` minus `interactive` (buttons, fields). Updated every frame.
    virtual void setTitleBarDragRegion(const RectF& /*drag*/, const std::vector<RectF>& /*interactive*/) {}
    // Debug aid: write the native window frame (title bar, system buttons) to a PNG.
    virtual bool snapshotNativeChrome(const std::string& /*pngPath*/) { return false; }
    // Debug aid: post synthetic left-button mouse events at a point (points,
    // top-left origin) through the OS event queue.
    enum class TestMouse : u8 { Move, Down, Drag, Up };
    virtual void postTestMouse(TestMouse /*phase*/, float /*x*/, float /*y*/) {}
    virtual void postTestScroll(float /*dx*/, float /*dy*/) {} // two fingers put down on a trackpad and moved (macOS)
    void postTestClick(float x, float y) {
        postTestMouse(TestMouse::Move, x, y); // button events report the last known cursor position
        postTestMouse(TestMouse::Down, x, y);
        postTestMouse(TestMouse::Up, x, y);
    }
    // Both act on whichever of the app's windows has the keyboard (the editor's panels can be windows of their own).
    virtual void setRelativeMouseMode(bool enabled) = 0;
    // Keeps the window above the app's other ones.
    virtual void setAbove(bool /*above*/) {}
    virtual NativeSurface nativeSurface() const = 0;
    // The platform library's own window object (SDL_Window* for the SDL3 backend).
    virtual void* nativeWindow() const = 0;
};

// Raw native events (SDL_Event* for the SDL3 backend) are passed to this hook
// before translation. The editor uses it to feed Dear ImGui's platform backend.
using NativeEventHook = std::function<void(const void* nativeEvent)>;

// File dialogs. A filter is a display name and ';'-separated extensions ("scene", "png;jpg").
struct FileFilter {
    std::string name;
    std::string extensions;
};
// Called on the main thread (from pollEvents) with the chosen paths; empty = cancelled.
using FileDialogCallback = std::function<void(std::vector<std::string> paths)>;

// A program that was started and goes on beside this one (Platform::startProgram).
class Program {
public:
    virtual ~Program() = default; // the program goes on
    virtual bool running() = 0;
    virtual void stop() = 0;           // asks it to end; `kill` doesn't ask
    virtual void kill() = 0;
    virtual std::string output() = 0;  // what it wrote since the last call, without waiting; empty when nothing
};

class Platform {
public:
    virtual ~Platform() = default;

    virtual std::string_view name() const = 0;
    virtual std::unique_ptr<Window> createWindow(const WindowDesc& desc) = 0;
    // A window that a library made (the editor's UI library, for panels outside the main window), to draw into. It isn't
    // closed with the result, which must go first. `native`: Window::nativeWindow() of that window.
    virtual std::unique_ptr<Window> adoptWindow(void* /*native*/, SurfaceKind /*surface*/) { return nullptr; }
    // Whether one of the app's windows has the keyboard.
    virtual bool focused() const { return true; }
    // Appends all pending events. Returns false if a quit was requested.
    virtual bool pollEvents(std::vector<Event>& out) = 0;
    virtual void setNativeEventHook(NativeEventHook hook) = 0;

    // High-resolution monotonic clock.
    virtual u64 ticksNanoseconds() const = 0;

    // Installs a native application menu bar. Returns false if the platform
    // has none (the application then draws its own menus).
    virtual bool setNativeMenuBar(const std::vector<MenuItem>& /*menus*/, const AppMenuInfo& /*app*/) {
        return false;
    }

    // The OS appearance (light or dark), for "Match system" themes.
    virtual bool systemPrefersDark() const { return true; }
    // The system's "reduce motion" accessibility setting: the editor's animations become instant (D-304).
    virtual bool systemReducesMotion() const { return false; }

    virtual void setClipboardText(std::string_view text) = 0;
    virtual std::string clipboardText() const = 0;

    // Game input (M3-G step 9). Rumbles a gamepad (by Event::gamepadId): `low` and `high` are the two motors'
    // strengths (0 to 1), for `milliseconds` (0 stops). False if the pad isn't there or can't rumble.
    virtual bool rumbleGamepad(u32 /*gamepadId*/, f32 /*low*/, f32 /*high*/, u32 /*milliseconds*/) { return false; }
    // Shows or hides the mouse cursor over the app's windows.
    virtual void setCursorVisible(bool /*visible*/) {}

    // Native open / save dialogs (asynchronous). `defaultLocation` is a folder or a file path.
    virtual void showOpenFileDialog(Window* /*parent*/, std::vector<FileFilter> /*filters*/, std::string /*defaultLocation*/,
                                    bool /*multiple*/, FileDialogCallback callback) {
        callback({});
    }
    virtual void showSaveFileDialog(Window* /*parent*/, std::vector<FileFilter> /*filters*/, std::string /*defaultLocation*/,
                                    FileDialogCallback callback) {
        callback({});
    }
    // Native folder picker (asynchronous); the callback gets one folder, or none if cancelled.
    virtual void showOpenFolderDialog(Window* /*parent*/, std::string /*defaultLocation*/, FileDialogCallback callback) {
        callback({});
    }
    // Opens a URL or a file (file://...) with the system's default application.
    virtual bool openUrl(std::string_view /*url*/) { return false; }
    // Shows a file selected in Finder / Explorer (or opens its folder).
    virtual bool revealInFileManager(std::string_view /*path*/) { return false; }
    // Starts a program and doesn't wait for it: `args` is the program, then its arguments. False if it can't start.
    virtual bool launchProcess(const std::vector<std::string>& /*args*/) { return false; }
    // Starts one to keep an eye on: null if it can't start.
    virtual std::unique_ptr<Program> startProgram(const std::vector<std::string>& /*args*/) { return nullptr; }
    // Runs a program and waits for it. Its output (stdout and, with `errors`, stderr) goes to `output` when given. The exit code, or
    // -1 if it can't start.
    virtual int runProcess(const std::vector<std::string>& /*args*/, std::string* /*output*/ = nullptr, bool /*errors*/ = true) { return -1; }
    // Moves a file or folder to the Trash / Recycle Bin. Returns false if it couldn't.
    virtual bool moveToTrash(std::string_view /*path*/) { return false; }
};

// --- Backend registry ------------------------------------------------------
using PlatformFactory = std::unique_ptr<Platform> (*)();

void registerPlatform(std::string_view name, PlatformFactory factory);
// Creates the named platform, or the first registered one if name is empty.
std::unique_ptr<Platform> createPlatform(std::string_view name = {});
// Before createPlatform: windows open without taking the keyboard or the front from what someone is doing (tests, pictures).
void stayInBackground();
std::vector<std::string> registeredPlatforms();
// Platform::runProcess for a program without a Platform (ayana-build). No shell is involved: arguments arrive as they are.
int runProgram(const std::vector<std::string>& args, std::string* output = nullptr, bool errors = true);

} // namespace ayana::platform
