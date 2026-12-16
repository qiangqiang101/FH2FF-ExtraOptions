// Photo Mode: the camera without its limits, and the driver hidden with RB, as Extra Options' (patch group
// PHOTO_CAMERA; fh2/driver_options.c's photo visibility) in FH2, at Fast & Furious's sites.
//
//  - Unrestricted camera: the world photo camera's update (CCamPhotoMode, game+0x39CE30) skips its collision and
//    bounds (the jne at game+0x39CEC8 always taken to its end), and the photo UI's restrictions (game+0xADACD0) skip
//    their collision (game+0xADAD31) and height clamp (game+0xADADAB), so the camera goes through walls and as high
//    and low as you like. The bounds pass (game+0x39D300) is also what works out the ALTITUDE Photo Mode shows (the
//    camera's +0x28C: its height over the ground, at most its maximum, +0x290), so skipped it leaves the number
//    stuck: it's still run, from the end of the update (game+0x39CF62), with its own clamp of the camera skipped
//    (its jbe at game+0x39D4F4 always taken) and the height stored as it is (game+0x39D5C0 stores xmm4, the height,
//    not the clamped xmm1).
//  - Hide the driver: Photo Mode's help bar gets "RB Hide driver" / "RB Show driver" (A_PhotoMode.xaml's DefaultHelpPanel,
//    the game's own copy, its RB slot bound to a page text of ours), and RB flips it: the car's driver drawing checks the photo
//    flag (cmp byte [r15+0x538], 0 at game+0x13C2B25) and the je after it (game+0x13C2B2D) becomes a jmp. RB is read
//    from the current player's pad in Photo Mode's update (game+0xDE75FD); the driver's shown again whenever Photo Mode
//    starts or ends (PhotoModeScene's vtable slots game+0x2E5DB58 and game+0x2E5DBC8).
//
// FFExtraOptions.ini [PhotoMode]: FreeCamera=1, DriverButton=1.
#include "features.h"

#include <atomic>
#include <cstdio>
#include <string>
#include <vector>

namespace ffeo {
namespace {

struct Patch {
    uintptr_t at;
    unsigned char original[8], patched[8];
    uint32_t size;
    FH2Hook* hook;
};
Patch g_camera[] = {
    {0x39CEC8, {0x0F, 0x85, 0x94, 0x00, 0x00, 0x00}, {0xE9, 0x95, 0x00, 0x00, 0x00, 0x90}, 6, nullptr},   // world camera: to its end
    {0xADAD31, {0x75, 0x78}, {0xEB, 0x78}, 2, nullptr},                                                   // UI: no collision
    {0xADADAB, {0xC5, 0xFA, 0x10, 0x54, 0x24, 0x74}, {0xE9, 0x53, 0x00, 0x00, 0x00, 0x90}, 6, nullptr},   // UI: no height clamp
    {0x39D4F4, {0x0F, 0x86, 0x80, 0x00, 0x00, 0x00}, {0xE9, 0x81, 0x00, 0x00, 0x00, 0x90}, 6, nullptr},   // bounds: no camera clamp
    {0x39D5C0, {0xC5, 0xFA, 0x11, 0x8F, 0x8C, 0x02, 0x00, 0x00}, {0xC5, 0xFA, 0x11, 0xA7, 0x8C, 0x02, 0x00, 0x00}, 8, nullptr},   // the real height
};
constexpr int kCameraPatches = 5;
Patch g_driver[] = {{0x13C2B2D, {0x74, 0x2D}, {0xEB, 0x2D}, 2, nullptr}};
constexpr unsigned char kDriverTest[] = {0x41, 0x80, 0xBF, 0x38, 0x05, 0x00, 0x00, 0x00};   // cmp byte [r15+0x538], 0 at game+0x13C2B25

constexpr uintptr_t kUpdateEnd = 0x39CF62;   // vmovaps xmm6, [rsp+0x80]: rbx is the camera
constexpr unsigned char kUpdateEndBytes[] = {0xC5, 0xF8, 0x28, 0xB4, 0x24, 0x80, 0x00, 0x00, 0x00};
constexpr uintptr_t kBounds = 0x39D300;
constexpr uintptr_t kSceneUpdate = 0xDE75FD;   // mov ecx, [rcx+0x1194]
constexpr uintptr_t kSceneStartSlot = 0x2E5DB58, kSceneStart = 0xDE3CC0, kSceneEndSlot = 0x2E5DBC8, kSceneEnd = 0xDE5DD0;
constexpr uintptr_t kInputs = 0x36C6FD8, kCurrentInput = 0xB8A8;
constexpr uint16_t kRB = 0x0200;   // XInput's

std::atomic<bool> g_free{true}, g_button{true};
std::atomic<bool> g_hidden{false};
bool g_camera_ok = false, g_driver_ok = false;

void apply(Patch* patches, int n, bool on) {
    for (int i = 0; i < n; ++i)
        if (patches[i].hook) (on ? g_api->enable_hooks : g_api->disable_hooks)(g_mod, patches[i].hook);
}

bool make(Patch* patches, int n, const char* name) {
    for (int i = 0; i < n; ++i)
        if (!code_is(patches[i].at, patches[i].original, patches[i].size)) return false;
    for (int i = 0; i < n; ++i)
        if (!(patches[i].hook = g_api->patch_bytes(g_mod, name, g_game + patches[i].at, patches[i].original, patches[i].patched, patches[i].size)))
            return false;
    return true;
}

// ---- the altitude ----
void on_update_end(FH2Context* c, void*) {
    if (!g_free.load() || !g_camera_ok || !c->rbx) return;
    reinterpret_cast<void (*)(void*)>(g_game + kBounds)(reinterpret_cast<void*>(c->rbx));
}

// ---- the driver ----
void show_driver(bool hidden) {
    if (g_hidden.exchange(hidden) == hidden) return;
    if (g_driver_ok) apply(g_driver, 1, hidden);
    g_api->page_text_changed(g_mod, "FFExtraOptions_Driver", nullptr);
}

uint16_t pad_buttons() {
    uint8_t* all   = *reinterpret_cast<uint8_t**>(g_game + kInputs);
    uint8_t* input = all ? *reinterpret_cast<uint8_t**>(all + kCurrentInput) : nullptr;
    return input ? *reinterpret_cast<uint16_t*>(input + 0x70 + 0x50) : 0;   // this frame's XInput wButtons
}

void on_scene_update(FH2Context*, void*) {
    static bool was = true;   // held as Photo Mode opened: let go first
    if (!g_button.load() || !g_driver_ok) return;
    bool down = false;
    __try {
        down = (pad_buttons() & kRB) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    if (down && !was) show_driver(!g_hidden.load());
    was = down;
}

using SceneFn = void* (*)(void* scene, void* a, void* b, void* c);
SceneFn g_scene_start = nullptr, g_scene_end = nullptr;
void* on_scene_start(void* scene, void* a, void* b, void* c) {
    show_driver(false);
    return g_scene_start(scene, a, b, c);
}
void* on_scene_end(void* scene, void* a, void* b, void* c) {
    show_driver(false);
    return g_scene_end(scene, a, b, c);
}

// A_PhotoMode.xaml, the game's own, with RB on the help bar: its RB slot (bound to the page's RBumperDescription, empty
// in free roam's Photo Mode) reads the platform's page text FFExtraOptions_Driver: "Hide driver" or "Show driver".
void driver_text(void*, void*, char* out, size_t size) {
    std::snprintf(out, size, "%s", g_hidden.load() ? "Show driver" : "Hide driver");
}

void add_help_button() {
    if (!g_api->add_page_text(g_mod, "FFExtraOptions_Driver", driver_text, nullptr)) return;
    const size_t size = g_api->read_game_file(g_mod, "UI.zip", "Scenes/Anthem/A_PhotoMode.xaml", nullptr, 0);
    if (!size) return;
    std::string xaml(size, '\0');
    g_api->read_game_file(g_mod, "UI.zip", "Scenes/Anthem/A_PhotoMode.xaml", xaml.data(), size);
    const std::string from = "local:ControllerButtonPanel.RBumperDescription=\"{Binding RBumperDescription}\"";
    const size_t at        = xaml.find(from);
    if (at == std::string::npos || xaml.find(from, at + 1) != std::string::npos) {
        logf("photo mode: A_PhotoMode.xaml's help bar isn't as expected; RB works without its prompt");
        return;
    }
    xaml.replace(at, from.size(), "local:ControllerButtonPanel.RBumperDescription=\"{Binding FH2Mod_Text_FFExtraOptions_Driver}\"");
    if (!g_api->set_file(g_mod, "UI/Scenes/Anthem/A_PhotoMode.xaml", xaml.data(), xaml.size()))
        logf("photo mode: A_PhotoMode.xaml couldn't be replaced (another mod has it?); RB works without its prompt");
}

void init() {
    g_free   = add_switch("PhotoMode", "FreeCamera", "Photo Mode: unrestricted camera",
                          "Photo Mode's camera goes through walls and the ground, as high and as far as you like.", true, [](bool on) {
                            g_free = on;
                            if (g_game && g_camera_ok) apply(g_camera, kCameraPatches, on);
                        });
    g_button = add_switch("PhotoMode", "DriverButton", "Photo Mode: RB hides the driver",
                          "In Photo Mode, RB hides or shows the car's driver (it's on the help bar). Takes effect the next time you start the game for the help bar.",
                          true, [](bool on) {
                              g_button = on;
                              if (!on) show_driver(false);
                          });
    if (g_button) add_help_button();
}

bool start() {
    g_camera_ok = make(g_camera, kCameraPatches, "Photo Mode's camera unrestricted") && code_is(kUpdateEnd, kUpdateEndBytes, sizeof kUpdateEndBytes);
    if (g_camera_ok) {
        FH2Hook* h = g_api->hook_instruction(g_mod, "the photo camera's update (its altitude)", g_game + kUpdateEnd, &on_update_end, nullptr);
        g_camera_ok = h && g_api->enable_hooks(g_mod, h);
    }
    if (!g_camera_ok) logf("photo mode: the photo camera's code isn't the 27 Jul 2015 exe's; its limits stay");
    else if (g_free) apply(g_camera, kCameraPatches, true);

    g_driver_ok = code_is(0x13C2B25, kDriverTest, sizeof kDriverTest) &&
                  // (game+0xDE75FD isn't checked here: photo_samples.cpp may have hooked it already; the platform checks it)
                 
                  *reinterpret_cast<void**>(g_game + kSceneStartSlot) == g_game + kSceneStart &&
                  *reinterpret_cast<void**>(g_game + kSceneEndSlot) == g_game + kSceneEnd && make(g_driver, 1, "Photo Mode's driver hidden");
    if (g_driver_ok) {
        FH2Hook* u = g_api->hook_instruction(g_mod, "Photo Mode's update (RB)", g_game + kSceneUpdate, &on_scene_update, nullptr);
        FH2Hook* s = g_api->hook_pointer(g_mod, "Photo Mode's start (the driver back)", reinterpret_cast<void**>(g_game + kSceneStartSlot),
                                         reinterpret_cast<void*>(&on_scene_start), reinterpret_cast<void**>(&g_scene_start));
        FH2Hook* e = g_api->hook_pointer(g_mod, "Photo Mode's end (the driver back)", reinterpret_cast<void**>(g_game + kSceneEndSlot),
                                         reinterpret_cast<void*>(&on_scene_end), reinterpret_cast<void**>(&g_scene_end));
        g_driver_ok = u && s && e && g_api->enable_hooks(g_mod, u) && g_api->enable_hooks(g_mod, s) && g_api->enable_hooks(g_mod, e);
    }
    if (!g_driver_ok) logf("photo mode: the driver drawing isn't the 27 Jul 2015 exe's; RB doesn't hide it");
    return g_camera_ok || g_driver_ok;
}

} // namespace

const Feature kPhotoMode = {"photo mode", init, start};

} // namespace ffeo
