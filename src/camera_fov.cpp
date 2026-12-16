// Camera FOV sliders: the field of view of each driving camera, as Extra Options' (fh2/camera_fov.c) in FH2.
//
// Each driving camera's FOV getter is its vtable's slot +0x70, float (camera): the chase cameras' game+0x1059BD0
// (CCamFollow 0x2EC0690, CCamFollowLow 0x2EC0900, CCamFollowHigh 0x2EC0B70) and the cockpit ones' game+0x1059BA0
// (CCamDriver 0x2EC0410, CCamHood 0x2EC0198, CCamBumperHigh 0x2EB8690); both are FH2's 0x1034120 / 0x10340F0,
// instruction for instruction. Each slot is hooked; the game's answer is scaled by the slider's degrees over the
// camera's own base: a chase camera's in degrees at [camera+0x180]+0x1C (CameraSettings.ini's), a cockpit camera's
// in radians at camera+0x1D0. At its default (CameraSettings.ini's, the same in both games) a slider leaves the
// game's answer as it is; the split-screen halving inside the getters is kept.
//
// FFExtraOptions.ini [CameraFOV]: Chase=48.5 (Follow and Near), FarChase=58, Driver=48, Hood=66, Bumper=48.
#include "features.h"

#include <atomic>
#include <cmath>

namespace ffeo {
namespace {

constexpr uintptr_t kChaseFov = 0x1059BD0, kMountedFov = 0x1059BA0;
// cmp byte [rcx+0x188], 0 / mov rax, [rcx+0x180]; cmp byte [rcx+0x218], 0 / je +0x11
constexpr unsigned char kChaseStart[]   = {0x80, 0xB9, 0x88, 0x01, 0x00, 0x00, 0x00, 0x48, 0x8B, 0x81, 0x80, 0x01, 0x00, 0x00};
constexpr unsigned char kMountedStart[] = {0x80, 0xB9, 0x18, 0x02, 0x00, 0x00, 0x00, 0x74, 0x11};

enum Slider { kChase, kFarChase, kDriver, kHood, kBumper, kSliders };
constexpr const char* kKeys[kSliders]     = {"Chase", "FarChase", "Driver", "Hood", "Bumper"};
constexpr const char* kLabels[kSliders]   = {"FOV: chase", "FOV: far chase", "FOV: driver", "FOV: hood", "FOV: bumper"};
constexpr float kDefaults[kSliders]       = {48.5f, 58.f, 48.f, 66.f, 48.f};
std::atomic<float> g_degrees[kSliders];

using FovFn = float (*)(void* camera);
struct Camera {
    uintptr_t vtable;
    Slider slider;
    bool chase;
    FovFn original;   // the slot's own (or the next hook's)
};
Camera g_cameras[] = {
    {0x2EC0690, kChase, true, nullptr},     // CCamFollow
    {0x2EC0900, kChase, true, nullptr},     // CCamFollowLow (near)
    {0x2EC0B70, kFarChase, true, nullptr},  // CCamFollowHigh (far)
    {0x2EC0410, kDriver, false, nullptr},   // CCamDriver
    {0x2EC0198, kHood, false, nullptr},     // CCamHood
    {0x2EB8690, kBumper, false, nullptr},   // CCamBumperHigh
};

float scaled(const Camera& c, void* camera, float result) {
    const float degrees = g_degrees[c.slider].load();
    if (degrees == kDefaults[c.slider] || !std::isfinite(result)) return result;
    __try {
        if (c.chase) {
            const auto* settings = *reinterpret_cast<uint8_t* const*>(static_cast<uint8_t*>(camera) + 0x180);
            const float base     = settings ? *reinterpret_cast<const float*>(settings + 0x1C) : 0.f;
            return std::isfinite(base) && base > 0 ? result * (degrees / base) : result;
        }
        const float base = *reinterpret_cast<const float*>(static_cast<uint8_t*>(camera) + 0x1D0);
        return std::isfinite(base) && base > 0 ? result * (degrees * 0.017453292519943295f / base) : result;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return result;
    }
}

float on_fov(void* camera) {
    const uintptr_t vt = reinterpret_cast<uintptr_t>(*static_cast<void**>(camera)) - reinterpret_cast<uintptr_t>(g_game);
    for (const Camera& c : g_cameras)
        if (c.vtable == vt) return scaled(c, camera, c.original(camera));
    // not one of ours (a camera sharing the function through another slot): the game's own
    return reinterpret_cast<FovFn>(g_game + kChaseFov)(camera);
}

constexpr const char* kDescriptions[kSliders] = {
    "The chase and near chase cameras' field of view, in degrees. The game's is 48.5.",
    "The far chase camera's field of view, in degrees. The game's is 58.",
    "The driver's view's field of view, in degrees. The game's is 48.",
    "The hood camera's field of view, in degrees. The game's is 66.",
    "The bumper camera's field of view, in degrees. The game's is 48."};

template <int I> void changed(float v) { g_degrees[I] = v; }
constexpr SliderFn kChanged[kSliders] = {changed<0>, changed<1>, changed<2>, changed<3>, changed<4>};

void init() {
    for (int i = 0; i < kSliders; ++i)
        g_degrees[i] = add_slider("CameraFOV", kKeys[i], kLabels[i], kDescriptions[i], 20.f, 120.f, 0.5f, 1, kDefaults[i], kChanged[i]);
}

bool start() {
    if (!code_is(kChaseFov, kChaseStart, sizeof kChaseStart) || !code_is(kMountedFov, kMountedStart, sizeof kMountedStart)) {
        logf("camera FOV: the cameras' FOV code isn't the 27 Jul 2015 exe's; the game's FOVs stay");
        return false;
    }
    int hooked = 0;
    for (Camera& c : g_cameras) {
        void** slot = reinterpret_cast<void**>(g_game + c.vtable + 0x70);
        if (*slot != g_game + (c.chase ? kChaseFov : kMountedFov)) {
            logf("camera FOV: vtable 0x%llX's FOV slot isn't the game's; that camera keeps its FOV", static_cast<unsigned long long>(c.vtable));
            continue;
        }
        if (FH2Hook* h = g_api->hook_pointer(g_mod, "a driving camera's FOV", slot, reinterpret_cast<void*>(&on_fov),
                                             reinterpret_cast<void**>(&c.original)))
            hooked += g_api->enable_hooks(g_mod, h) ? 1 : 0;
    }
    return hooked > 0;
}

} // namespace

const Feature kCameraFov = {"camera FOV", init, start};

} // namespace ffeo
