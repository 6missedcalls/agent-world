#include "desktop.hpp"
#include "path_utf8.hpp"
#include "raylib.h"

#include <cstdlib>

namespace agent_world::desktop {
namespace fs = std::filesystem;

WindowState state() { return {IsWindowFocused(), IsWindowMinimized()}; }
void run(const std::function<void(bool)>& tick, int) {
    static constexpr unsigned char icon_png[] = {
#include "agent_world_icon.inc"
    };
    Image icon = LoadImageFromMemory(".png", icon_png, sizeof(icon_png));
    if (IsImageValid(icon)) {
        ImageFormat(&icon, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
        SetWindowIcon(icon);
        UnloadImage(icon);
    }
    while (!WindowShouldClose()) tick(false);
}

#ifndef _WIN32
fs::path title_font() {
    return path_from_utf8(GetApplicationDirectory()) / "Jersey10-Regular.ttf";
}
#endif

fs::path regular_font() {
#ifdef _WIN32
    if (auto root = _wgetenv(L"WINDIR")) return fs::path(root) / "Fonts/segoeui.ttf";
#else
    for (const auto path : {"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
                            "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf",
                            "/usr/share/fonts/TTF/DejaVuSans.ttf",
                            "/usr/share/fonts/truetype/liberation2/LiberationSans-Regular.ttf"}) {
        std::error_code error;
        if (fs::is_regular_file(path, error)) return path;
    }
#endif
    return title_font();
}
}  // namespace agent_world::desktop
