// Unlocks: Extra Options' privilege patches (patch group PARENTAL), with Fast & Furious's sites. (Its VIP patches aren't
// here: what VIP gives in FH2, wheelspins, rewards and the VIP cars' discounts, isn't in Fast & Furious.)
//
//  - Privileges: CGamerProfile's multiplayer (game+0x126FD30) and user content (game+0x126FF70) privilege requests
//    answer Allowed (4) straight away, for when Azimuth reports them restricted.
//
// FFExtraOptions.ini [Unlocks]: Privileges=0.
#include "features.h"

namespace ffeo {
namespace {

struct Patch {
    uintptr_t at;
    unsigned char original[10], patched[10];
    uint32_t size;
    FH2Hook* hook;
};
struct Group {
    const char *key, *label, *description, *log;
    bool needs_restart;
    Patch* patches;
    int count;
    bool on;
};

Patch g_privileges[] = {
    {0x126FD30, {0x48, 0x89, 0x4C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x30}, {0xC7, 0x41, 0x44, 0x04, 0x00, 0x00, 0x00, 0xC3, 0x90, 0x90}, 10, nullptr},
    {0x126FF70, {0x48, 0x89, 0x4C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x30}, {0xC7, 0x41, 0x48, 0x04, 0x00, 0x00, 0x00, 0xC3, 0x90, 0x90}, 10, nullptr},
};
Group g_groups[] = {
    {"Privileges", "Allow multiplayer and user content",
     "The profile's multiplayer and user-content privileges answer Allowed, for when Azimuth reports them restricted.", "privileges", false,
     g_privileges, 2, false},
};

void apply(Group& g, bool on) {
    for (int i = 0; i < g.count; ++i)
        if (g.patches[i].hook) (on ? g_api->enable_hooks : g_api->disable_hooks)(g_mod, g.patches[i].hook);
}

template <int I> void changed(bool on) {
    g_groups[I].on = on;
    if (g_game && !g_groups[I].needs_restart) apply(g_groups[I], on);
}
constexpr SwitchFn kChanged[] = {changed<0>};

void init() {
    for (int i = 0; i < 1; ++i)
        g_groups[i].on = add_switch("Unlocks", g_groups[i].key, g_groups[i].label, g_groups[i].description, false, kChanged[i], g_groups[i].needs_restart);
}

bool start() {
    bool any = false;
    for (Group& g : g_groups) {
        bool ok = true;
        for (int i = 0; i < g.count && ok; ++i)
            ok = code_is(g.patches[i].at, g.patches[i].original, g.patches[i].size);
        if (!ok) {
            logf("unlocks: the code for %s isn't the 27 Jul 2015 exe's; it stays the game's", g.log);
            continue;
        }
        for (int i = 0; i < g.count; ++i) {
            Patch& p        = g.patches[i];
            p.hook          = g_api->patch_bytes(g_mod, g.log, g_game + p.at, p.original, p.patched, p.size);
            ok              = ok && p.hook;
        }
        if (ok && g.on) apply(g, true);
        any = any || ok;
    }
    return any;
}

} // namespace

const Feature kUnlocks = {"unlocks", init, start};

} // namespace ffeo
