// Nitrous in free roam: Fast & Furious's own nitrous, which its missions switch on per event (MissionEvents.Nitrous),
// on in free roam too, with its tank refilling over time.
//
// What's known: the car's physics body (car +0x4C08, CCarDynamics, vtable 0x2EFCED8) holds the nitrous: enabled at
// +0xA0C (its vtable +0x378, NitrousEnabled), firing at +0x15C (+0x388, IsNitrousOn), used so far at +0x160 of the
// tank at +0xA20 (+0x3B0), the buildup at +0x164 of +0xA1C (+0x3A0). The global NitrousPrototype component (the
// "nitrous" entity: TorqueScale 1.6, Duration 20, BuildupTime 0.5) reads its state from there each update
// (game+0x5EE060), and the body already has the tank and buildup the component gives it: only "enabled" is off outside
// a mission that has nitrous. From the car's update (its vtable slot game+0x2C9CAB0), for the player's car: it's
// switched on, and while it isn't firing, after a moment, what's been used of the tank (+0x160) goes back down, so the
// tank refills (the game's own refill is per event, or for skills in an event).
//
// FFExtraOptions.ini [Nitrous]: On=1, Refill=40 (seconds for an empty tank to fill; 0: no refill).
#include "features.h"

#include <atomic>

namespace ffeo {
namespace {

constexpr uintptr_t kCarUpdateSlot = 0x2C9CAB0;   // the car's update (game+0x2AF960; return_garage.cpp hooks it too)
constexpr uintptr_t kPlayerManager = 0x3515E60, kLocalPlayer = 0x225080, kPlayerCar = 0x2E0BB0;
constexpr uintptr_t kNitrousEnabled = 0x12FD900;

std::atomic<bool> g_on{true};
using CarUpdateFn = uintptr_t (*)(void* car, float dt, float frame_dt, unsigned frame);
CarUpdateFn g_car_update = nullptr;
std::atomic<float> g_refill{40.f};   // seconds from empty to full
DWORD g_fired_at = 0;

void* player_car() {
    void* manager = *reinterpret_cast<void**>(g_game + kPlayerManager);
    if (!manager) return nullptr;
    void* player = reinterpret_cast<void* (*)(void*, int)>(g_game + kLocalPlayer)(manager, 0);
    if (!player) return nullptr;
    void* car = nullptr;
    reinterpret_cast<void (*)(void*, void**)>(g_game + kPlayerCar)(player, &car);
    if (car) reinterpret_cast<void (*)(void*)>((*reinterpret_cast<void***>(car))[3])(car);
    return car;
}

void nitrous_on(void* car, float dt) {
    if (!g_on.load() || car != player_car()) return;
    auto* body = *reinterpret_cast<uint8_t**>(static_cast<uint8_t*>(car) + 0x4C08);
    // CCarDynamics (0x2EFCED8), or as the game makes it, TRefCountedObjectThreadSafe<CCarDynamics> (0x2EFE150): its
    // NitrousEnabled getter (vtable +0x378) is game+0x12FD900 in both
    if (!body || (*reinterpret_cast<uint8_t***>(body))[0x378 / 8] != g_game + kNitrousEnabled) return;
    auto i32 = [&](uintptr_t o) -> int32_t& { return *reinterpret_cast<int32_t*>(body + o); };
    auto f32 = [&](uintptr_t o) -> float& { return *reinterpret_cast<float*>(body + o); };
    if (!i32(0xA0C)) i32(0xA0C) = 1;
    if (!(f32(0xA20) > 0)) f32(0xA20) = 20.f;
    if (!(f32(0xA1C) > 0)) f32(0xA1C) = 0.5f;
    // the refill: not while it fires, nor for 2 s after
    const DWORD now = GetTickCount();
    if (i32(0x15C)) {
        g_fired_at = now;
        return;
    }
    const float refill = g_refill.load(), tank = f32(0xA20);
    float& used        = f32(0x160);
    if (refill <= 0 || !(dt > 0 && dt < 0.25f) || !(used > 0) || now - g_fired_at < 2000) return;
    used -= dt * tank / refill;
    if (used < 0) used = 0;
}

uintptr_t on_car_update(void* car, float dt, float frame_dt, unsigned frame) {
    __try {
        nitrous_on(car, dt);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return g_car_update(car, dt, frame_dt, frame);
}

void init() {
    g_on = add_switch("Nitrous", "On", "Nitrous in free roam", "Fast & Furious's nitrous, which its missions switch on, in free roam too.", true,
                      [](bool on) { g_on = on; });
    g_refill = add_slider("Nitrous", "Refill", "Nitrous refill time", "Seconds for an empty nitrous tank to fill again in free roam, starting 2 seconds after you let go. 0: it doesn't refill.",
                          0, 300, 5, 0, 40, [](float v) { g_refill = v; });
}

bool start() {
    void** slot = reinterpret_cast<void**>(g_game + kCarUpdateSlot);
    FH2Hook* h  = g_api->hook_pointer(g_mod, "the car's update (nitrous)", slot, reinterpret_cast<void*>(&on_car_update), reinterpret_cast<void**>(&g_car_update));
    return h && g_api->enable_hooks(g_mod, h);
}

} // namespace

const Feature kNitrous = {"nitrous", init, start};

} // namespace ffeo
