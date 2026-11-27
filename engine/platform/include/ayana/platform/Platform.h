#pragma once

#include "ayana/core/Types.h"
#include "ayana/platform/Event.h"

#include <functional>
#include <memory>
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

struct WindowDesc {
    std::string title = "Ayana";
    i32 width = 1600; // in points (logical units)
    i32 height = 1000;
    bool resizable = true;
    bool maximized = false;
    bool highDpi = true;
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
    virtual void setRelativeMouseMode(bool enabled) = 0;
    virtual NativeSurface nativeSurface() const = 0;
    // The platform library's own window object (SDL_Window* for the SDL3 backend).
    virtual void* nativeWindow() const = 0;
};

// Raw native events (SDL_Event* for the SDL3 backend) are passed to this hook
// before translation. The editor uses it to feed Dear ImGui's platform backend.
using NativeEventHook = std::function<void(const void* nativeEvent)>;

class Platform {
public:
    virtual ~Platform() = default;

    virtual std::string_view name() const = 0;
    virtual std::unique_ptr<Window> createWindow(const WindowDesc& desc) = 0;
    // Appends all pending events. Returns false if a quit was requested.
    virtual bool pollEvents(std::vector<Event>& out) = 0;
    virtual void setNativeEventHook(NativeEventHook hook) = 0;

    // High-resolution monotonic clock.
    virtual u64 ticksNanoseconds() const = 0;

    virtual void setClipboardText(std::string_view text) = 0;
    virtual std::string clipboardText() const = 0;
};

// --- Backend registry ------------------------------------------------------
using PlatformFactory = std::unique_ptr<Platform> (*)();

void registerPlatform(std::string_view name, PlatformFactory factory);
// Creates the named platform, or the first registered one if name is empty.
std::unique_ptr<Platform> createPlatform(std::string_view name = {});
std::vector<std::string> registeredPlatforms();

} // namespace ayana::platform
