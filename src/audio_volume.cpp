// Audio: a master volume, and the game's own audio sliders really silent at 0, as Extra Options' (fh2/audio_volume.c,
// docs/AUDIO_ZERO_VOLUME_NOTES.md) in FH2.
//
//  - Master volume: the FMOD master channel group's volume (the engine, [game+0x36C6BE8] with vtable 0x2EBBB78, its
//    studio +0x7F0 -> core (game+0x1AC1460) -> master channel group (game+0x19BE800) -> setVolume (game+0x19BD460)).
//  - Silent at 0: the game's Audio options (music, effects, voices, cars, tyres) still mix in a little at 0; a
//    category at 0 is muted with its VCA's fader (found by its GUID, the same in Fast & Furious's
//    MasterBank.strings.bank, with game+0x1AC16E0), sent through FMOD's own command queue as the game's
//    setFaderLevel is (the queue's helpers game+0x1B124B0 ... game+0x1B12670, command vtable game+0x2372FF8), never
//    written into a live mixer.
// The engine's audio options (AudioEngineFmod::SetAudioOptions, its vtable slot game+0x2EBBBF8) and the snapshot
// manager's update (game+0x2EBE788) are hooked: the first says which categories are at 0, the second applies the
// mutes and the volume on the audio's own thread.
//
// FFExtraOptions.ini [Audio]: MasterVolume=100, SilentAtZero=1.
#include "features.h"

#include <atomic>

namespace ffeo {
namespace {

constexpr uintptr_t kEngine = 0x36C6BE8, kEngineVtable = 0x2EBBB78;
constexpr uintptr_t kGetCore = 0x1AC1460, kGetVca = 0x1AC16E0, kMasterGroup = 0x19BE800, kSetVolume = 0x19BD460;
constexpr uintptr_t kLockContext = 0x1B124B0, kScopeEnter = 0x1B12620, kQueueFull = 0x1B14360, kQueueAlloc = 0x1B12E50,
                    kQueueSubmit = 0x1B13AB0, kScopeLeave = 0x1B12670, kFaderCommand = 0x2372FF8;
constexpr uintptr_t kOptionsSlot = 0x2EBBBF8, kOptions = 0x1045590, kMixerSlot = 0x2EBE788, kMixer = 0x1049D60;

// The game's five Audio Options VCAs (MasterBank.strings.bank): music, effects, voices, cars, tyres.
const unsigned char kCategories[5][16] = {
    {0x63, 0xd9, 0x65, 0x4f, 0x9a, 0xbb, 0xb8, 0x49, 0x80, 0xce, 0x16, 0xe9, 0xf3, 0xd7, 0x44, 0x0a},
    {0x65, 0x9e, 0xba, 0xc7, 0xb0, 0xd3, 0x8c, 0x4c, 0x95, 0x27, 0x65, 0xa1, 0x2d, 0xb6, 0x68, 0xc0},
    {0x45, 0x6d, 0x36, 0x6d, 0xfd, 0x47, 0xb9, 0x4d, 0xbf, 0x31, 0x19, 0x0b, 0x14, 0x1d, 0x09, 0xb5},
    {0x4b, 0xc3, 0x1c, 0x4b, 0xba, 0x60, 0xa3, 0x4d, 0x8d, 0x4f, 0xbf, 0x88, 0x80, 0xd5, 0x33, 0x54},
    {0x98, 0xf1, 0x89, 0x95, 0x4b, 0xb3, 0xf2, 0x41, 0x97, 0x4e, 0x86, 0x8a, 0x2c, 0x0a, 0x12, 0xc5}};

std::atomic<float> g_volume{100.f};
std::atomic<bool> g_silent{true};
std::atomic<long> g_version{1};
std::atomic<unsigned> g_desired{0};   // the categories at 0, as the game's options last said
unsigned g_applied   = 0;             // the audio thread's
void* g_mix_engine   = nullptr;
long g_volume_applied = 0;
ULONGLONG g_next_try  = 0;

using OptionsFn = void (*)(void* engine, const void* options);
using MixerFn   = void (*)(void* manager);
OptionsFn g_options = nullptr;
MixerFn g_mixer     = nullptr;

uint8_t* engine() {
    auto* e = *reinterpret_cast<uint8_t**>(g_game + kEngine);
    return e && *reinterpret_cast<uint8_t**>(e) == g_game + kEngineVtable ? e : nullptr;
}

// FMOD's setFaderLevel for a VCA, through its command queue.
int fader(void* studio, void* strip, bool mute) {
    void *context = nullptr, *scope = nullptr, *command = nullptr;
    int result = reinterpret_cast<int (*)(void*, void**)>(g_game + kLockContext)(studio, &context);
    if (result) return result;
    if (!static_cast<uint8_t*>(context)[0xFD]) return 0x65;
    result = reinterpret_cast<int (*)(void**, void*)>(g_game + kScopeEnter)(&scope, context);
    if (!result) {
        auto* queue = *reinterpret_cast<uint8_t**>(static_cast<uint8_t*>(context) + 0x78);
        command     = queue + 0x200;
        if (!reinterpret_cast<unsigned char (*)(void*)>(g_game + kQueueFull)(queue))
            result = reinterpret_cast<int (*)(void*, void**, unsigned)>(g_game + kQueueAlloc)(*reinterpret_cast<void**>(queue + 0x1E8), &command, 0x20);
        if (!result && command) {
            auto* bytes                                  = static_cast<uint8_t*>(command);
            *reinterpret_cast<void**>(bytes)             = g_game + kFaderCommand;
            *reinterpret_cast<uint64_t*>(bytes + 8)      = 0x20;
            *reinterpret_cast<unsigned*>(bytes + 0x10)   = static_cast<unsigned>(reinterpret_cast<uintptr_t>(strip));
            *reinterpret_cast<float*>(bytes + 0x18)      = mute ? 0.0f : 1.0f;
            result = reinterpret_cast<int (*)(void*, void*)>(g_game + kQueueSubmit)(queue, command);
        }
    }
    reinterpret_cast<int (*)(void**)>(g_game + kScopeLeave)(&scope);
    return result;
}

void refresh(uint8_t* e) {
    if (e != g_mix_engine) g_mix_engine = e, g_applied = 0, g_next_try = 0, g_volume_applied = 0;
    void* studio = *reinterpret_cast<void**>(e + 0x7F0);
    if (!studio) return;
    const unsigned desired = g_silent.load() ? g_desired.load() : 0;
    if (const unsigned changed = desired ^ g_applied; changed && GetTickCount64() >= g_next_try) {
        for (int i = 0; i < 5; ++i)
            if (changed & (1u << i)) {
                void* strip = nullptr;
                const int status = reinterpret_cast<int (*)(void*, const void*, unsigned, void**)>(g_game + kGetVca)(studio, kCategories[i], 0, &strip);
                if (!status && strip && !fader(studio, strip, (desired >> i) & 1)) g_applied = (g_applied & ~(1u << i)) | (desired & (1u << i));
            }
        g_next_try = GetTickCount64() + 500;
    }
    if (const long v = g_version.load(); v != g_volume_applied) {
        void *core = nullptr, *master = nullptr;
        if (!reinterpret_cast<int (*)(void*, void**)>(g_game + kGetCore)(studio, &core) && core &&
            !reinterpret_cast<int (*)(void*, void**)>(g_game + kMasterGroup)(core, &master) && master) {
            reinterpret_cast<int (*)(void*, float)>(g_game + kSetVolume)(master, g_volume.load() / 100.0f);
            g_volume_applied = v;
        }
    }
}

void on_mixer(void* manager) {
    __try {
        if (uint8_t* e = engine()) refresh(e);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    g_mixer(manager);
}

void on_options(void* e, const void* options) {
    g_options(e, options);
    unsigned mutes = 0;
    for (int i = 0; i < 5; ++i)
        if (*reinterpret_cast<const float*>(static_cast<const uint8_t*>(options) + 0xC + i * 4) <= 0) mutes |= 1u << i;
    g_desired = mutes;
    ++g_version;   // the options set the master group's volume too: ours again after
}

void init() {
    g_volume = add_slider("Audio", "MasterVolume", "Master volume", "All the game's sound together, on top of its own sliders.", 0, 100, 1, 0, 100,
                          [](float v) {
                              g_volume = v;
                              ++g_version;
                          });
    g_silent = add_switch("Audio", "SilentAtZero", "Audio sliders silent at 0",
                          "A sound category (music, effects, voices, cars, tyres) turned down to 0 in the Audio options is silent.", true,
                          [](bool on) { g_silent = on; });
}

bool start() {
    void** options_slot = reinterpret_cast<void**>(g_game + kOptionsSlot);
    void** mixer_slot   = reinterpret_cast<void**>(g_game + kMixerSlot);
    if (*options_slot != g_game + kOptions || *mixer_slot != g_game + kMixer) {
        logf("audio: the audio engine's code isn't the 27 Jul 2015 exe's; the audio is the game's");
        return false;
    }
    FH2Hook* a = g_api->hook_pointer(g_mod, "the audio options", options_slot, reinterpret_cast<void*>(&on_options), reinterpret_cast<void**>(&g_options));
    FH2Hook* b = g_api->hook_pointer(g_mod, "the audio mixer's update", mixer_slot, reinterpret_cast<void*>(&on_mixer), reinterpret_cast<void**>(&g_mixer));
    return a && b && g_api->enable_hooks(g_mod, a) && g_api->enable_hooks(g_mod, b);
}

} // namespace

const Feature kAudioVolume = {"audio", init, start};

} // namespace ffeo
