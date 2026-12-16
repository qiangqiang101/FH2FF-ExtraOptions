// Driver model: the player's driver can be The Stig, as Extra Options' "player character" (fh2/driver_options.c) in
// FH2. Fast & Furious's DriverModels table has the same two models as FH2's (default, stig), and media\drivers has
// both.
//
//  - Each frame a car's render parameters are built by game+0xF8E1E0(car, out, request, flag), called at
//    game+0x29BB18. That call is hooked: for the player's car (game+0xF91470's local-driver test, or a car with the
//    player's car's owner, +0x4D00: the cinematic copies) the model's name goes into out+0x20 (an MSVC std::string,
//    assigned with the game's own game+0x233190), so it's never written to a save or the database.
//  - The free-roam driver is made separately, with the name "default" (a std::string made by game+0x2332E0, at
//    game+0x13B5943): that call is given the model's name instead.
//
// FFExtraOptions.ini [Driver]: Model=0 (0 the game's, 1 The Stig).
#include "features.h"

#include <atomic>

namespace ffeo {
namespace {

constexpr uintptr_t kBuildCall = 0x29BB18, kBuildCar = 0xF8E1E0;
constexpr uintptr_t kAssetCall = 0x13B5943, kMakeString = 0x2332E0;
constexpr uintptr_t kIsLocalDriver = 0xF91470, kAssign = 0x233190;
constexpr uintptr_t kPlayerManager = 0x3515E60, kLocalPlayer = 0x225080, kPlayerCar = 0x2E0BB0;
constexpr uintptr_t kOwner = 0x4D00;

constexpr const char* kChoices[] = {"The game's", "The Stig"};
constexpr const char* kMedia[]   = {nullptr, "stig"};
std::atomic<int> g_model{0};

struct MsvcString {
    union {
        char text[16];
        const char* pointer;
    };
    std::size_t size, capacity;
};

using BuildFn  = void (*)(void* car, uint8_t* out, void* request, unsigned char flag);
using StringFn = void* (*)(void* out, const char* text, std::size_t length);
BuildFn g_build   = nullptr;
StringFn g_string = nullptr;

void* player_car() {
    void* manager = *reinterpret_cast<void**>(g_game + kPlayerManager);
    if (!manager) return nullptr;
    void* player = reinterpret_cast<void* (*)(void*, int)>(g_game + kLocalPlayer)(manager, 0);
    if (!player) return nullptr;
    void* car = nullptr;
    reinterpret_cast<void (*)(void*, void**)>(g_game + kPlayerCar)(player, &car);
    if (car) reinterpret_cast<void (*)(void*)>((*reinterpret_cast<void***>(car))[3])(car);   // the game keeps its own reference
    return car;
}

bool is_player(uint8_t* car) {
    if (reinterpret_cast<unsigned char (*)(void*)>(g_game + kIsLocalDriver)(car)) return true;
    auto* player = static_cast<uint8_t*>(player_car());
    if (!player) return false;
    void* owner = *reinterpret_cast<void**>(car + kOwner);
    return car == player || (owner && owner == *reinterpret_cast<void**>(player + kOwner));
}

bool is_player_guarded(uint8_t* car) {
    __try {
        return is_player(car);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void on_build(void* car, uint8_t* out, void* request, unsigned char flag) {
    g_build(car, out, request, flag);
    const char* name = kMedia[g_model.load()];
    if (!name || !out || !is_player_guarded(static_cast<uint8_t*>(car))) return;
    MsvcString source{};
    source.pointer  = name;
    source.size     = std::strlen(name);
    source.capacity = 16;   // capacity >= 16: the text is at `pointer`
    reinterpret_cast<void* (*)(void*, const void*, std::size_t, std::size_t)>(g_game + kAssign)(out + 0x20, &source, 0, ~std::size_t{0});
}

void* on_asset(void* out, const char* text, std::size_t length) {
    if (const char* name = kMedia[g_model.load()]) text = name, length = std::strlen(name);
    return g_string(out, text, length);
}

void init() {
    g_model = add_choice("Driver", "Model", "Driver", "Who drives your car: the game's driver, or The Stig.", kChoices, 2, 0,
                         [](int i) { g_model = i; });
}

bool start() {
    if (!calls(kBuildCall, kBuildCar) || !calls(kAssetCall, kMakeString)) {
        logf("driver: the game's driver code isn't the 27 Jul 2015 exe's; the driver is the game's");
        return false;
    }
    FH2Hook* a = g_api->hook_call(g_mod, "the car's render parameters (its driver)", g_game + kBuildCall, reinterpret_cast<void*>(&on_build),
                                  reinterpret_cast<void**>(&g_build));
    FH2Hook* b = g_api->hook_call(g_mod, "the free-roam driver's model", g_game + kAssetCall, reinterpret_cast<void*>(&on_asset),
                                  reinterpret_cast<void**>(&g_string));
    return a && b && g_api->enable_hooks(g_mod, a) && g_api->enable_hooks(g_mod, b);
}

} // namespace

const Feature kDriverModel = {"driver", init, start};

} // namespace ffeo
