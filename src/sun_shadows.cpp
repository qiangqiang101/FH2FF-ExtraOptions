// Smooth sun shadows: the sun's shadow map renders all its cascades every frame and refreshes their directions every
// frame, so shadows don't step as the car and the sun move, as Extra Options' "real-time shadows" (fh2/sun_shadows.c)
// does in FH2. Three patches in ShadowMapGeneratorAnthem11 (vtable 0x2ECAEA8), the same bytes as FH2's:
//  - its update (game+0x1157760): the cascades a frame, mov eax,[r14+0x21BC], becomes 4 (all of them), at 0x1157A12;
//  - the cascades' directions (game+0x1179670): always refreshed, jne -> jmp at 0x1179C4A;
//  - the focus direction (game+0x117B400): always copied to +0x2400, jae -> nops at 0x117B4A5.
// Off puts the game's bytes back. If something else (Azimuth's shadow_redraw) has already made the same changes,
// they're left as they are.
//
// FFExtraOptions.ini [SunShadows]: On=0.
#include "features.h"

namespace ffeo {
namespace {

struct Patch {
    uintptr_t at;
    unsigned char original[7], patched[7];
    uint32_t size;
    FH2Hook* hook;
};
Patch g_patches[] = {
    {0x1157A12, {0x41, 0x8B, 0x86, 0xBC, 0x21, 0x00, 0x00}, {0xB8, 0x04, 0x00, 0x00, 0x00, 0x90, 0x90}, 7, nullptr},
    {0x1179C4A, {0x75, 0x0C}, {0xEB, 0x0C}, 2, nullptr},
    {0x117B4A5, {0x73, 0x06}, {0x90, 0x90}, 2, nullptr},
};
bool g_on = false;

void apply(bool on) {
    for (Patch& p : g_patches)
        if (p.hook) (on ? g_api->enable_hooks : g_api->disable_hooks)(g_mod, p.hook);
    logf("sun shadows: %s", on ? "every cascade every frame" : "the game's");
}

void init() {
    g_on = add_switch("SunShadows", "On", "Smooth sun shadows",
                      "The sun's shadows are drawn whole every frame, so they don't step as you drive. Costs some frame rate.",
                      false, [](bool on) {
                          g_on = on;
                          if (g_game) apply(on);
                      });
}

bool start() {
    int already = 0;
    for (const Patch& p : g_patches) {
        if (code_is(p.at, p.patched, p.size)) ++already;
        else if (!code_is(p.at, p.original, p.size)) {
            logf("sun shadows: the shadow code at game+0x%llX isn't the 27 Jul 2015 exe's; shadows stay the game's", static_cast<unsigned long long>(p.at));
            return false;
        }
    }
    if (already == 3) {
        logf("sun shadows: already drawn every frame (Azimuth's shadow redraw?): left as they are");
        return true;
    }
    for (Patch& p : g_patches) {
        if (code_is(p.at, p.patched, p.size)) continue;
        p.hook = g_api->patch_bytes(g_mod, "smooth sun shadows", g_game + p.at, p.original, p.patched, p.size);
        if (!p.hook) return false;
    }
    if (g_on) apply(true);
    return true;
}

} // namespace

const Feature kSunShadows = {"sun shadows", init, start};

} // namespace ffeo
