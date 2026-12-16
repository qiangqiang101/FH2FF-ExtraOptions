// Photo Mode samples: how many samples Photo Mode's final picture takes (its smoothness: depth of field, motion,
// edges), as Extra Options' (fh2/photo_sampling.c, docs/PHOTO_SAMPLING_NOTES.md) in FH2.
//
//  - The samples come from a density the sample generator (game+0x11D28B0) reads at game+0x2ECB804: 295 as the game
//    ships, 129 samples a picture. A choice picks a target count; the density giving the nearest count is found by
//    counting the generator's own grid (a square grid of `density` points, those within 0.75 of the centre), as
//    Extra Options does, and written there. The generator reads it as the game starts: a restart.
//  - While a picture is saved (PhotoModeScene's state, +0x1194, PreSave to the save's wait: 3 to 6), the scene's
//    update (game+0xDE75F0) still restarts the sampling now and then (a preview at game+0xDE783B, a settled one at
//    game+0xDE789A, both calling game+0x353610), which would save the quick preview instead of the full picture.
//    Those two calls are skipped then. The scene's state is read where the update reads it (game+0xDE75FD).
//
// FFExtraOptions.ini [PhotoSamples]: Samples=0 (0 the game's; 256, 512, 1024, 2048, 4096), Keep=1 (the full picture
// kept while it's saved).
#include "features.h"

#include <atomic>
#include <cmath>

namespace ffeo {
namespace {

constexpr uintptr_t kDensity     = 0x2ECB804;
constexpr uint32_t kGameDensity  = 295;
constexpr uintptr_t kSceneUpdate = 0xDE75FD;   // mov ecx, [rcx+0x1194]
constexpr unsigned char kSceneBytes[] = {0x8B, 0x89, 0x94, 0x11, 0x00, 0x00};
constexpr uintptr_t kRestart = 0x353610;
constexpr uintptr_t kRestartSites[] = {0xDE783B, 0xDE789A};   // preview, settled

constexpr const char* kChoices[] = {"The game's (129)", "256", "512", "1024", "2048", "4096"};
constexpr unsigned kTargets[]    = {0, 256, 512, 1024, 2048, 4096};
int g_choice = 0;
std::atomic<bool> g_keep{true};

unsigned grid_count(unsigned density) {
    const float step = 2.0f / std::sqrt(static_cast<float>(density));
    unsigned count   = 0;
    for (float y = -1.0f; y < 1.0f; y += step)
        for (float x = -1.0f; x < 1.0f; x += step)
            if (std::sqrt(x * x + y * y) < 0.75f) ++count;
    return count;
}

uint32_t density_for(unsigned target) {
    const unsigned centre = static_cast<unsigned>(static_cast<float>(target) * 2.263537f + 0.5f);
    unsigned best = kGameDensity, smallest = ~0u;
    for (unsigned d = centre > 16 ? centre - 16 : 1; d <= centre + 16; ++d) {
        const unsigned n = grid_count(d), error = n > target ? n - target : target - n;
        if (error < smallest) best = d, smallest = error;
        if (!error) break;
    }
    return best;
}

// ---- the full picture kept while it's saved ----
thread_local const uint8_t* t_scene = nullptr;   // the scene whose update runs on this thread

void on_scene_update(FH2Context* c, void*) { t_scene = reinterpret_cast<const uint8_t*>(c->rcx); }

using RestartFn = void (*)(void* renderer, unsigned count, unsigned frames, unsigned char flag);
RestartFn g_restart[2] = {};

bool saving() {
    const uint8_t* scene = t_scene;
    if (!scene) return false;
    __try {
        const uint32_t state = *reinterpret_cast<const uint32_t*>(scene + 0x1194);
        return state >= 3 && state <= 6;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

template <int I> void on_restart(void* renderer, unsigned count, unsigned frames, unsigned char flag) {
    if (g_keep.load() && saving()) return;
    g_restart[I](renderer, count, frames, flag);
}
constexpr RestartFn kRestartDetours[2] = {on_restart<0>, on_restart<1>};

void init() {
    g_choice = add_choice("PhotoSamples", "Samples", "Photo Mode samples",
                          "How many samples Photo Mode's saved picture takes: more is smoother and slower to save. Needs a restart.",
                          kChoices, 6, 0, [](int) {}, true);
    g_keep   = add_switch("PhotoSamples", "Keep", "Photo Mode: keep the full picture",
                          "While a photo is saved, the game can start its sampling over and save the quick preview instead. On: it can't.",
                          true, [](bool on) { g_keep = on; });
}

bool start() {
    bool ok = true;
    // the density
    uint32_t now = 0;
    std::memcpy(&now, g_game + kDensity, 4);
    if (const unsigned target = kTargets[g_choice]; target && target != 129 && now != kGameDensity) {
        // Something set it before the game started (Azimuth's motion blur setting writes it), and the platform keeps
        // others' changes to the game: theirs stays.
        logf("photo samples: the density was already %u before the game started (Azimuth's motion blur setting sets it): "
             "%u a picture. To choose here, set Azimuth's motion blur to its default", now, grid_count(now));
    } else if (target && target != 129) {
        const uint32_t density = density_for(target);
        FH2Hook* h = density != now ? g_api->patch_bytes(g_mod, "Photo Mode's sample density", g_game + kDensity, &now, &density, 4) : nullptr;
        if (density == now || (h && g_api->enable_hooks(g_mod, h)))
            logf("photo samples: %u a picture (density %u; it was %u)", grid_count(density), density, now);
        else
            ok = false;
    } else if (now != kGameDensity) {
        logf("photo samples: the density is %u (set before the game started: Azimuth's?), %u a picture", now, grid_count(now));
    }
    // the full picture kept
    if (!code_is(kSceneUpdate, kSceneBytes, sizeof kSceneBytes) || !calls(kRestartSites[0], kRestart) || !calls(kRestartSites[1], kRestart)) {
        logf("photo samples: Photo Mode's code isn't the 27 Jul 2015 exe's; the saved picture is the game's");
        return false;
    }
    FH2Hook* s = g_api->hook_instruction(g_mod, "Photo Mode's update (its state)", g_game + kSceneUpdate, &on_scene_update, nullptr);
    if (!s || !g_api->enable_hooks(g_mod, s)) return false;
    for (int i = 0; i < 2; ++i)
        if (FH2Hook* h = g_api->hook_call(g_mod, "Photo Mode's sampling restart", g_game + kRestartSites[i], reinterpret_cast<void*>(kRestartDetours[i]),
                                          reinterpret_cast<void**>(&g_restart[i])))
            ok = g_api->enable_hooks(g_mod, h) && ok;
        else
            ok = false;
    return ok;
}

} // namespace

const Feature kPhotoSamples = {"photo samples", init, start};

} // namespace ffeo
