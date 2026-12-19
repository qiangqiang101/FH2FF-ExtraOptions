// Skip the intro: the game starts at PRESS (A) TO START, without its "logo parade" (a still screen, then
// Universal_Sting.bk2 and T10_MS_Combined.bk2, about a minute in all), as Extra Options' "skip the developer opening
// videos" does in FH2.
//
// The parade is built at game+0x227DA0 as a list of up to 8 entries, and its length is stored at game+0x22814A
// (mov [rbp+0x880], ebx) before the list goes to the player. That store is hooked and the length changed as it's
// stored, so the videos are never queued; nothing in the game's files is changed. The hook has to be in within a
// second of the game's code being up, while every mod starts hooking at that moment (theirs queue up for half a second
// or more, and the game was there first now and then): so it goes in from the platform's at_code_ready (API 14), on
// the platform's own thread before any mod's wait_for_code returns. Without it (an older platform), from this mod's
// start like the other features, which start after main.cpp's FH2MOD_START_FIRST has this mod's init run first.
//
// FFExtraOptions.ini [SkipIntro]: On=1 (the MODS page's switch), Keep=0 (how many of the parade's entries are left,
// 0 to 8: 1 keeps the still screen).
#include "features.h"

#include <atomic>
#include <cstddef>

namespace ffeo {
namespace {

constexpr uintptr_t kStoreCount = 0x22814A;   // mov [rbp+0x880], ebx
constexpr unsigned char kStoreBytes[] = {0x89, 0x9D, 0x80, 0x08, 0x00, 0x00};
constexpr uintptr_t kThreeAt = 0x228133;      // mov ebx, 3 (the still screen and the two videos)
constexpr unsigned char kThreeBytes[] = {0xBB, 0x03, 0x00, 0x00, 0x00};

std::atomic<bool> g_on{true};
unsigned g_keep = 0;
std::atomic<int> g_early{0};   // 0 not asked, 1 to be hooked from at_code_ready, 2 hooked there, 3 failed there

void on_store(FH2Context* c, void*) {
    if (!g_on.load()) return;
    const uint64_t was = c->rbx & 0xFFFFFFFFu;
    if (was > g_keep) c->rbx = (c->rbx & ~0xFFFFFFFFull) | g_keep;
    logf("skip intro: the intro had %llu entries; %u left", static_cast<unsigned long long>(was),
         static_cast<unsigned>(was > g_keep ? g_keep : was));
}

bool install() {
    if (!code_is(kStoreCount, kStoreBytes, sizeof kStoreBytes) || !code_is(kThreeAt, kThreeBytes, sizeof kThreeBytes)) {
        logf("skip intro: the game's intro code isn't the 27 Jul 2015 exe's; the intro plays as usual");
        return false;
    }
    FH2Hook* h = g_api->hook_instruction(g_mod, "the intro's length", g_game + kStoreCount, &on_store, nullptr);
    return h && g_api->enable_hooks(g_mod, h);
}

// The platform's at_code_ready: on its thread, the moment the code is up, before the other mods' hooks.
void at_code_ready(void* game, void*) {
    if (!g_game) g_game = static_cast<uint8_t*>(game);
    g_early = install() ? 2 : 3;
}

void init() {
    g_on       = add_switch("SkipIntro", "On", "Skip the intro videos",
                            "The game starts at PRESS (A) TO START, without the logos and videos before it.", true,
                            [](bool on) { g_on = on; });
    const int keep = ini_int("SkipIntro", "Keep", 0);
    g_keep         = keep < 0 ? 0 : keep > 8 ? 8 : static_cast<unsigned>(keep);
    // at_code_ready is the API table's last member: a platform whose table ends before it hasn't got it.
    if (g_api->size >= offsetof(FH2ModApi, at_code_ready) + sizeof(void*) && g_api->at_code_ready &&
        g_api->at_code_ready(g_mod, &at_code_ready, nullptr))
        g_early = 1;
}

bool start() {
    if (g_early.load() >= 2) return g_early.load() == 2;   // done from at_code_ready (before wait_for_code returned)
    return install();
}

} // namespace

const Feature kSkipIntro = {"skip intro", init, start};

} // namespace ffeo
