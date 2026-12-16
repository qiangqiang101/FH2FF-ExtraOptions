// The minimap follows the camera: it turns as the camera does, looking round with the right stick or looking back,
// as Extra Options' "minimap follows the orbit camera" (fh2/minimap.c) does in FH2.
//
// The minimap's tracking update (MapViewControllerTrackingMiniMap, game+0xBDE9F0; FH2's 0xBAAEC0, the same code) calls
// game+0xBE0370(controller, position, direction, speed, zoom) at game+0xBDEB26 to work out the map's matrices, with
// the car's heading as the direction. That call is hooked and given the camera's heading instead: the look direction
// of the camera shown, from the camera director's cached view matrix (director +0x260, its third column; the director
// is the primary view's +0xC0, from the player manager [game+0x3515E60] +0x48, +0x98, +0x2D0). Only when the map
// turns at all (game+0xBE2DA0, the controller's rotation setting: a north-up map stays north up), and with the car's
// own heading whenever the camera can't be read or looks straight up or down. The map's position, speed and zoom, and
// the icons on it, are the game's.
//
// FFExtraOptions.ini [MinimapCamera]: On=1 (the MODS page's switch).
#include "features.h"

#include <atomic>
#include <cmath>

namespace ffeo {
namespace {

constexpr uintptr_t kMapCall       = 0xBDEB26;   // call game+0xBE0370, in the tracking minimap's update
constexpr uintptr_t kMapMatrices   = 0xBE0370;   // (controller, position, direction, speed, zoom)
constexpr uintptr_t kMapRotates    = 0xBE2DA0;   // bool (controller): the map turns
constexpr uintptr_t kPlayerManager = 0x3515E60;
constexpr uintptr_t kViewA = 0x2CA5C48, kViewB = 0x2EB6B70;   // SplitView, MultiCamView
constexpr uintptr_t kDirector      = 0x2CAC2E8;               // ForzaMultiCam
constexpr unsigned char kMatricesStart[] = {0x48, 0x8B, 0xC4, 0x55, 0x53, 0x56};
constexpr unsigned char kRotatesStart[]  = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20};

using MatricesFn = void (*)(void* controller, const float* position, const float* direction, float speed, float zoom);
using RotatesFn  = unsigned char (*)(void* controller);
MatricesFn g_matrices = nullptr;   // the call's original target (or the next hook on it)
std::atomic<bool> g_on{true};

template <class T> T read(const void* at, uintptr_t offset) { return *reinterpret_cast<const T*>(static_cast<const uint8_t*>(at) + offset); }

// The camera's heading on the ground (x, 0, z, 0), or false. Runs every frame on the game's thread: its reads are
// guarded by the caller's __try rather than checked one by one (VirtualQuery is slow with the game's big heaps).
bool camera_heading_raw(float out[4]) {
    void* manager = read<void*>(g_game, kPlayerManager);
    void* sim     = manager ? read<void*>(manager, 0x48) : nullptr;
    void* views   = sim ? read<void*>(sim, 0x98) : nullptr;
    void** list   = views ? read<void**>(views, 0x2D0) : nullptr;
    void* view    = list ? list[0] : nullptr;
    if (!view) return false;
    void* vt = read<void*>(view, 0);
    if (vt != g_game + kViewA && vt != g_game + kViewB) return false;
    void* director = read<void*>(view, 0xC0);
    if (!director || read<void*>(director, 0) != g_game + kDirector) return false;
    float m[16];
    std::memcpy(m, static_cast<uint8_t*>(director) + 0x260, sizeof m);
    // the view matrix's third column is where it looks
    const float x = m[2], y = m[6], z = m[10];
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return false;
    const float ground = x * x + z * z, length = ground + y * y;
    if (!(ground > 0.000001f && length > 0.5f && length < 1.5f)) return false;
    out[0] = x, out[1] = 0, out[2] = z, out[3] = 0;
    return true;
}

bool camera_heading(float out[4]) {
    __try {
        return camera_heading_raw(out);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void on_map_matrices(void* controller, const float* position, const float* direction, float speed, float zoom) {
    alignas(16) float heading[4];
    if (g_on.load() && reinterpret_cast<RotatesFn>(g_game + kMapRotates)(controller) && camera_heading(heading)) direction = heading;
    g_matrices(controller, position, direction, speed, zoom);
}

void init() {
    g_on = add_switch("MinimapCamera", "On", "Minimap follows the camera",
                      "The minimap turns as the camera does, looking round with the right stick or looking back. Off: it turns with the car.",
                      true, [](bool on) { g_on = on; });
}

bool start() {
    if (!calls(kMapCall, kMapMatrices) || !code_is(kMapMatrices, kMatricesStart, sizeof kMatricesStart) ||
        !code_is(kMapRotates, kRotatesStart, sizeof kRotatesStart)) {
        logf("minimap camera: the game's minimap code isn't the 27 Jul 2015 exe's; the minimap follows the car as usual");
        return false;
    }
    FH2Hook* h = g_api->hook_call(g_mod, "the minimap's matrices (its heading)", g_game + kMapCall,
                                  reinterpret_cast<void*>(&on_map_matrices), reinterpret_cast<void**>(&g_matrices));
    return h && g_api->enable_hooks(g_mod, h);
}

} // namespace

const Feature kMinimapCamera = {"minimap camera", init, start};

} // namespace ffeo
