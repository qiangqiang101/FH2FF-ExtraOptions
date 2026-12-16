// Three of Extra Options' presentation switches (fh2/presentation_controls.c), each On by default (the game's way):
//
//  - Skill counter shake: HUDSkillControl's TopBounds transform reads its noise (angle, x, y) and scale through
//    getters that box the float with game+0x402860 (FH2's 0x3F5990). The five calls to it are hooked; Off boxes 0
//    for the noise (game+0xB0934A, 0xB093FA, 0xB094AA: fields +0x144, +0x13C, +0x140) and 1 for the scale
//    (game+0xB0997A, 0xB09A2A: +0x148, +0x14C), so the counter stays still. The score and its noise go on as usual.
//  - Speed zone vignette: SpeedZoneActivationComponent sets its post effect's weight with game+0x11D8D90(manager,
//    name, weight) (FH2's 0x11B35B0); its fade update's call (game+0x6FC114) and its activation's (game+0x6FB5D7) are
//    hooked, and Off gives weight 0. The zone's timers are the game's.
//  - Vignette: ConstantBuffer<ImageProcPostProcessConstBuffer>'s upload (its vtable 0x2EC76F8's slot +8, game+0x13D07E0)
//    is hooked; Off zeroes the vignette's upper and lower alpha (the parameters' +0xAC and +0xDC) for the upload and
//    puts them back after, so only the GPU sees no vignette.
//
// FFExtraOptions.ini [Presentation]: SkillShake=1, SpeedZoneVignette=1, Vignette=1.
#include "features.h"

#include <atomic>

namespace ffeo {
namespace {

std::atomic<bool> g_shake{true}, g_zone{true}, g_vignette{true};

// ---- skill counter shake ----
constexpr uintptr_t kBoxFloat = 0x402860;
constexpr uintptr_t kShakeSites[] = {0xB0934A, 0xB093FA, 0xB094AA, 0xB0997A, 0xB09A2A};   // noise x3, scale x2
using BoxFn = void** (*)(void** out, const float* value);
BoxFn g_box[5] = {};

template <int I> void** on_box(void** out, const float* value) {
    static const float kStill = I < 3 ? 0.f : 1.f;
    return g_box[I](out, g_shake.load() ? value : &kStill);
}
constexpr BoxFn kBoxDetours[5] = {on_box<0>, on_box<1>, on_box<2>, on_box<3>, on_box<4>};

// ---- speed zone vignette ----
constexpr uintptr_t kSetWeight = 0x11D8D90;
constexpr uintptr_t kZoneSites[] = {0x6FC114, 0x6FB5D7};   // the fade update's, the activation's
using WeightFn = void (*)(void* manager, const void* name, float weight);
WeightFn g_weight[2] = {};

template <int I> void on_weight(void* manager, const void* name, float weight) { g_weight[I](manager, name, g_zone.load() ? weight : 0.f); }
constexpr WeightFn kWeightDetours[2] = {on_weight<0>, on_weight<1>};

// ---- vignette ----
constexpr uintptr_t kUploadSlot = 0x2EC7700;   // vtable 0x2EC76F8 + 8
constexpr uintptr_t kUpload     = 0x13D07E0;   // jmp game+0x11D8B20
using UploadFn = void (*)(void* buffer, void* graphics, void* parameters);
UploadFn g_upload = nullptr;

void on_upload(void* buffer, void* graphics, void* parameters) {
    if (g_vignette.load() || !parameters) return g_upload(buffer, graphics, parameters);
    auto* upper = reinterpret_cast<float*>(static_cast<uint8_t*>(parameters) + 0xAC);
    auto* lower = reinterpret_cast<float*>(static_cast<uint8_t*>(parameters) + 0xDC);
    const float u = *upper, l = *lower;
    *upper = *lower = 0.f;
    g_upload(buffer, graphics, parameters);
    *upper = u, *lower = l;
}

void init() {
    g_shake    = add_switch("Presentation", "SkillShake", "Skill counter shake",
                            "The skill score's counter shakes and grows as it climbs. Off: it stays still.", true,
                            [](bool on) { g_shake = on; });
    g_zone     = add_switch("Presentation", "SpeedZoneVignette", "Speed zone vignette",
                            "The dark edges in a speed zone. Off: the zone's screen stays as it is outside.", true,
                            [](bool on) { g_zone = on; });
    g_vignette = add_switch("Presentation", "Vignette", "Vignette",
                            "The screen's darker top and bottom edges. Off: none.", true, [](bool on) { g_vignette = on; });
}

bool start() {
    int hooked = 0;
    for (int i = 0; i < 5; ++i) {
        if (!calls(kShakeSites[i], kBoxFloat)) {
            logf("skill counter shake: the call at game+0x%llX isn't the game's; the counter shakes as usual", static_cast<unsigned long long>(kShakeSites[i]));
            break;
        }
        if (FH2Hook* h = g_api->hook_call(g_mod, "the skill counter's shake", g_game + kShakeSites[i], reinterpret_cast<void*>(kBoxDetours[i]),
                                          reinterpret_cast<void**>(&g_box[i])))
            hooked += g_api->enable_hooks(g_mod, h) ? 1 : 0;
    }
    for (int i = 0; i < 2; ++i) {
        if (!calls(kZoneSites[i], kSetWeight)) {
            logf("speed zone vignette: the call at game+0x%llX isn't the game's; the zone's vignette stays", static_cast<unsigned long long>(kZoneSites[i]));
            break;
        }
        if (FH2Hook* h = g_api->hook_call(g_mod, "the speed zone's vignette", g_game + kZoneSites[i], reinterpret_cast<void*>(kWeightDetours[i]),
                                          reinterpret_cast<void**>(&g_weight[i])))
            hooked += g_api->enable_hooks(g_mod, h) ? 1 : 0;
    }
    void** slot = reinterpret_cast<void**>(g_game + kUploadSlot);
    if (*slot != g_game + kUpload)
        logf("vignette: the post effect's upload isn't the game's; the vignette stays");
    else if (FH2Hook* h = g_api->hook_pointer(g_mod, "the post effect's upload (vignette)", slot, reinterpret_cast<void*>(&on_upload),
                                              reinterpret_cast<void**>(&g_upload)))
        hooked += g_api->enable_hooks(g_mod, h) ? 1 : 0;
    return hooked > 0;
}

} // namespace

const Feature kPresentation = {"presentation", init, start};

} // namespace ffeo
