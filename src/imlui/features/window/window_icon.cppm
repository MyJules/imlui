// Module wrapper around the native window's icon, for imlui.platform.window: SDL's SDL_SetWindowIcon, except on Windows,
// where WindowIcon makes the HICON itself.
//
// SDL makes the HICON with CreateIconFromResource, which makes a shared icon: DestroyIcon doesn't free one, so every
// call leaks 3 GDI objects and 1 USER object, of the 10000 of each a process may have, and the Engine sets the icon on
// every script load. This one is the same icon (the same bytes, at the system's icon size, for the title bar and the
// task bar both), not shared, and destroyed when another replaces it or the window is gone.
module;

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#endif
#include <SDL3/SDL.h>
#if defined(_WIN32)
#include <windows.h>
#endif

export module imlui.platform.window_icon;

import std;

import imlui.log;

export namespace imlui::platform {

/// The icon of one native window. Kept beside the window and released after it (release()).
class WindowIcon {
public:
    WindowIcon() = default;
    ~WindowIcon();
    WindowIcon(const WindowIcon&) = delete;
    WindowIcon& operator=(const WindowIcon&) = delete;

    /// Sets `window`'s icon: `width` x `height` RGBA pixels (as Window::setIcon, which checked the sizes). Nothing to do
    /// for the pixels it has already. False (and logs why) when the OS or SDL rejects it: the last one stays.
    bool set(SDL_Window* window, std::span<const std::uint8_t> rgba, int width, int height);
    /// Shows the small icon again after `window` left fullscreen, on Windows: SDL does it for the icon it made alone.
    void afterFullscreen(SDL_Window* window) const;
    /// Frees the icon and forgets its pixels: after the window was destroyed.
    void release();

private:
    /// The pixels set last: their size and hash.
    struct Image {
        int width = 0, height = 0;
        std::uint64_t hash = 0;
        bool operator==(const Image&) const = default;
    };

    std::optional<Image> m_image;
    void* m_handle = nullptr; ///< the HICON, on Windows
};

} // namespace imlui::platform

module :private;

namespace imlui::platform {

namespace {

/// 64-bit FNV-1a, by pixel.
std::uint64_t hashOf(std::span<const std::uint8_t> rgba) {
    std::uint64_t h = 14695981039346656037ull;
    for (std::size_t i = 0; i + 4 <= rgba.size(); i += 4) {
        std::uint32_t pixel = 0;
        std::memcpy(&pixel, &rgba[i], sizeof pixel);
        h = (h ^ pixel) * 1099511628211ull;
    }
    return h;
}

#if defined(_WIN32)
HWND hwndOf(SDL_Window* window) {
    return static_cast<HWND>(
        SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
}

/// The icon as SDL makes it: an icon resource's image (a BITMAPINFOHEADER of twice the height, the BGRA rows bottom to
/// top, then the 1-bit mask, its rows padded to 4 bytes, which the alpha replaces), scaled to the system's icon size.
HICON makeIcon(std::span<const std::uint8_t> rgba, int width, int height) {
    const auto w = static_cast<std::size_t>(width), h = static_cast<std::size_t>(height);
    const std::size_t rowSize = 4 * w, maskSize = (w + 31) / 32 * 4 * h;
    if (rowSize * h > std::numeric_limits<DWORD>::max() / 2) return nullptr; // the sizes below are 32-bit
    BITMAPINFOHEADER header{};
    header.biSize = sizeof header;
    header.biWidth = width;
    header.biHeight = 2 * height;
    header.biPlanes = 1;
    header.biBitCount = 32;
    header.biCompression = BI_RGB;
    header.biSizeImage = static_cast<DWORD>(rowSize * h);
    std::vector<BYTE> image(sizeof header + rowSize * h + maskSize, BYTE{0xFF});
    std::memcpy(image.data(), &header, sizeof header);
    BYTE* to = image.data() + sizeof header;
    for (std::size_t y = h; y-- > 0;) {
        for (std::size_t x = 0; x < w; ++x, to += 4) {
            const std::uint8_t* from = &rgba[y * rowSize + 4 * x];
            to[0] = from[2];
            to[1] = from[1];
            to[2] = from[0];
            to[3] = from[3];
        }
    }
    // LR_DEFAULTSIZE without LR_SHARED: CreateIconFromResource passes both.
    return CreateIconFromResourceEx(image.data(), static_cast<DWORD>(image.size()), TRUE, 0x00030000, 0, 0,
                                    LR_DEFAULTSIZE);
}
#else
void logIconSdlError(std::string_view what) {
    log::write(log::Level::Error, std::format("{}: {}", what, SDL_GetError()), "sdl");
}
#endif

} // namespace

WindowIcon::~WindowIcon() { release(); }

bool WindowIcon::set(SDL_Window* window, std::span<const std::uint8_t> rgba, int width, int height) {
    const Image image{.width = width, .height = height, .hash = hashOf(rgba)};
    if (m_image == image) return true;
#if defined(_WIN32)
    HWND hwnd = hwndOf(window);
    HICON icon = hwnd ? makeIcon(rgba, width, height) : nullptr;
    if (!icon) {
        log::error("the window's icon can't be made (error {})", GetLastError());
        return false;
    }
    SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(icon));
    SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(icon));
    release(); // the one before: the window no longer uses it
    m_handle = icon;
#else
    // RGBA32 is R, G, B, A bytes in memory whatever the byte order. SDL copies the pixels: the surface only borrows them.
    SDL_Surface* surface = SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_RGBA32,
                                                 const_cast<std::uint8_t*>(rgba.data()), width * 4);
    if (!surface) {
        logIconSdlError("SDL_CreateSurfaceFrom");
        return false;
    }
    const bool ok = SDL_SetWindowIcon(window, surface);
    if (!ok) logIconSdlError("SDL_SetWindowIcon");
    SDL_DestroySurface(surface);
    if (!ok) return false;
#endif
    m_image = image;
    return true;
}

void WindowIcon::afterFullscreen([[maybe_unused]] SDL_Window* window) const {
#if defined(_WIN32)
    HWND hwnd = m_handle ? hwndOf(window) : nullptr;
    if (!hwnd) return;
    // Taken away first, as SDL does: Windows draws the same icon again only so.
    SendMessageW(hwnd, WM_SETICON, ICON_SMALL, 0);
    SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(m_handle));
#endif
}

void WindowIcon::release() {
#if defined(_WIN32)
    if (m_handle) DestroyIcon(static_cast<HICON>(m_handle));
#endif
    m_handle = nullptr;
    m_image.reset();
}

} // namespace imlui::platform
