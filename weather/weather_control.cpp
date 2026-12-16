// FF Weather Control: lock the time of day and choose the weather in Forza Horizon 2 Presents Fast & Furious's free
// roam. A port of Extra Options' Weather Control plugin (fh2/plugins/weather-control: clock_hold.c, weather_hold.c),
// itself adapted from "Set Time & Weather FH2" by Pantsedit, to the 27 Jul 2015 exe as an FH2 Mod Platform mod.
// GPL-3.0, as both are: see LICENSE and CREDITS.md in this folder.
//
// The clock: each frame the world update calls TimeOfDay::Update(tod, dt, out) (game+0x19A4140), which advances
// tod+0x10 by dt unless the clock is stopped (+0x24), fixed (+0x25), stop-locked (+0x27) or heading for a target
// time (+0x28). With the lock on and the clock running freely, the hour is set with SetTime (game+0x19A3E90) and the
// update is given dt = 0. Stopped, fixed and timed clocks (races, missions, cutscenes) are the game's.
//
// The weather: from the same hook, the world's WeatherManager (world +0x488; the world is [[game+0x3515E60]+0x48]
// +0x98, its clock at +0x480) is steered with SetControl (game+0x19AAB60) as the game's own online-event options
// steer it: a preset found by name (FindPreset, game+0x19AB100) with its road wetness and rain. Only weather the game
// isn't controlling (a released control block, W+0xE0) or that's ours is changed; Current releases ours (Release,
// game+0x19AAF80). Nothing is done while the game's options turn weather scripts off (options +0x3B7D).
//
// Rows on its MODS page: Time of day lock (Off at each start), Locked hour (saved), Weather (Current at each start).
#include "fh2mod.h"

#include <windows.h>

#include <atomic>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace {

const FH2ModApi* g_api = nullptr;
FH2Mod* g_mod          = nullptr;
uint8_t* g_game        = nullptr;
std::wstring g_ini;

void logf(const char* fmt, ...) {
    char line[256];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    g_api->log(g_mod, line);
}

// ---- the 27 Jul 2015 exe ----
enum : uintptr_t {
    WORLD_GLOBAL  = 0x3515E60,   // [it]->[0x48]->[0x98] = the world
    TOD_UPDATE    = 0x19A4140,   // TimeOfDay::Update(tod, float dt, out)
    TOD_ADVANCE   = 0x19A417C,   // its "if (!stopped) time += dt * speed"
    TOD_SET_TIME  = 0x19A3E90,   // SetTime(tod, float seconds, int remap)
    TOD_GET_TIME  = 0x19A3850,   // float GetTime(tod, int remap)
    STOP_TAIL     = 0x9805B7 + 25,   // States::StopTimeOfDay: honours stop_locked
    SET_CONTROL   = 0x19AAB60,
    RELEASE       = 0x19AAF80,
    FIND_PRESET   = 0x19AB100,
    OPTIONS       = 0x29C450,    // the game options; [+0x3B7D] turns the weather behaviours off
    OPTIONS_CHECK = 0x9735B4,    // SetWeatherControl: cmp byte [rax+0x3B7D], 0

    TOD_TIME = 0x10, TOD_STOPPED = 0x24, TOD_FIXED = 0x25, TOD_STOP_LOCKED = 0x27, TOD_HAS_TARGET = 0x28,
    CONTROL = 0xE0, CONTROL_SIZE = 0x3C, NO_WEATHER_SCRIPTS = 0x3B7D,
};

struct Check {
    uintptr_t rva;
    const char* bytes;
    std::size_t length;
    const char* what;
};
const Check kChecks[] = {
    {TOD_UPDATE, "\x48\x8b\xc4\x48\x89\x58\x08\x48\x89\x78\x10", 11, "TimeOfDay::Update"},
    {TOD_ADVANCE, "\x80\x79\x24\x00\xc5\xfa\x10\x3d\x24\xed\x97\x00\x75\x57\xc5\xfa\x10\x51\x10\xc5\xf2\x59\x41\x18\xc5\xfa\x58\xca\xc5\xf8\x2f\xcf\xc5\xfa\x11\x49\x10",
     37, "TimeOfDay::Update's advance"},
    {TOD_SET_TIME, "\x40\x53\x48\x83\xec\x20\x80\x79\x25\x00\x48\x8b\xd9\x75\x0a\x45\x85\xc0\x75\x12\xc5\xfa\x11\x49\x10\xc6\x81\x61\x03\x00\x00\x00\x48\x83\xc4\x20\x5b\xc3"
                   "\xe8\xe5\xfe\xff\xff\xc6\x83\x61\x03\x00\x00\x00\xc5\xfa\x11\x43\x10\x48\x83\xc4\x20\x5b\xc3",
     61, "TimeOfDay::SetTime"},
    {TOD_GET_TIME, "\x85\xd2\x75\x06\xc5\xfa\x10\x41\x10\xc3\xc5\xfa\x10\x49\x10\xe9\x4c\x01\x00\x00", 20, "TimeOfDay::GetTime"},
    {STOP_TAIL, "\x80\x78\x27\x00\x75\x03\x88\x58\x24", 9, "States::StopTimeOfDay"},
    {SET_CONTROL, "\x40\x53\x48\x81\xec\xa0\x00\x00\x00\xc5\xf8\x10\x81\xe0\x00\x00\x00\xc5\xf8\x10\x89\xf0\x00\x00\x00\x8b\x81\x18\x01\x00\x00", 31,
     "WeatherManager::SetControl"},
    {RELEASE, "\x48\x8b\xc4\x48\x83\xec\x68\xc5\xf8\x57\xc0\x48\x8d\x50\xb8\xc6\x40\xb8\x00\xc6\x40\xc0\x00\xc7\x40\xc4\x00\x00\x00\x00\xc6\x40\xc8\x00", 34,
     "WeatherManager::Release"},
    {FIND_PRESET, "\x40\x53\x48\x83\xec\x40\x48\x83\xb9\x58\x01\x00\x00\x00\x48\x8b\xd9\x74\x47", 19, "FindPreset"},
    {OPTIONS, "\x40\x53\x48\x83\xec\x30\x48\xc7\x44\x24\x20\xfe\xff\xff\xff\x8b", 16, "the game options"},
    {OPTIONS_CHECK, "\x80\xb8\x7d\x3b\x00\x00\x00", 7, "SetWeatherControl's options check"},
};

// ---- the settings (any thread) ----
std::atomic<bool> g_lock{false};    // session only
std::atomic<float> g_hour{12.0f};   // saved
std::atomic<int> g_weather{0};      // session only: 0 Current
std::atomic<long> g_version{0};

enum Weather { kCurrent, kSunny, kWet, kRain, kStorm, kWeathers };
const char* const kWeatherNames[kWeathers] = {"Current (the game's)", "Sunny", "Wet", "Rain", "Storm"};
const struct {
    const char* preset;
    float environmental, precipitation;
} kModes[kWeathers] = {
    {nullptr, 0, 0}, {"Clear", 0.0f, 0.0f}, {"ThreateningStormCCloudyA", 0.6f, 0.0f}, {"ThreateningStormACloudyB", 1.0f, 0.8f}, {"StormBCloudyA", 1.0f, 1.0f}};

// ---- the clock (the game thread) ----
using UpdateFn  = unsigned char (*)(uint8_t* tod, float dt, void* out, void* unused);
using SetTimeFn = void (*)(uint8_t* tod, float seconds, int remap);
UpdateFn g_update      = nullptr;
uint8_t* g_held_tod    = nullptr;
float g_held_time      = 0;
long g_clock_version   = -1;
uint8_t* g_last_tod    = nullptr;

void hold(uint8_t* tod) {
    float seconds = g_hour.load() * 3600.0f;
    if (seconds >= 86399.0f) seconds = 86399.0f;
    reinterpret_cast<SetTimeFn>(g_game + TOD_SET_TIME)(tod, seconds, 1);
    g_held_tod = tod;
    std::memcpy(&g_held_time, tod + TOD_TIME, 4);
}

bool still_held(uint8_t* tod) {
    float now;
    std::memcpy(&now, tod + TOD_TIME, 4);
    return tod == g_held_tod && !tod[TOD_STOPPED] && !tod[TOD_HAS_TARGET] && now == g_held_time;
}

// ---- the weather (the game thread) ----
struct GameString {
    union {
        char buffer[16];
        const char* pointer;
    };
    std::size_t size, capacity;
};
using SetControlFn = void (*)(uint8_t* weather, const uint8_t* control);
using ReleaseFn    = void (*)(uint8_t* weather);
using FindPresetFn = int (*)(uint8_t* weather, const GameString* name);
uint8_t* g_last_weather = nullptr;
uint8_t g_ours[CONTROL_SIZE];
bool g_have_ours        = false;
long g_weather_version  = -1;

bool released(const uint8_t* w) {
    const uint8_t* c = w + CONTROL;
    return !c[0x00] && !c[0x08] && !c[0x10] && !c[0x18] && !c[0x20] && !c[0x28];
}
bool ours(const uint8_t* w) { return g_have_ours && !std::memcmp(w + CONTROL, g_ours, CONTROL_SIZE); }

void apply(uint8_t* w, int mode) {
    GameString name{};
    name.size = std::strlen(kModes[mode].preset);
    std::memcpy(name.buffer, kModes[mode].preset, name.size < 16 ? name.size + 1 : 0);
    if (name.size < 16) name.capacity = 15;
    else name.pointer = kModes[mode].preset, name.capacity = name.size;
    const int preset = reinterpret_cast<FindPresetFn>(g_game + FIND_PRESET)(w, &name);
    uint8_t control[0x40] = {};
    const float one = 1.0f;
    control[0x00]   = 1;
    std::memcpy(control + 0x04, &preset, 4);
    control[0x18] = 1;
    std::memcpy(control + 0x1C, &kModes[mode].environmental, 4);
    control[0x20] = 1;
    std::memcpy(control + 0x24, &kModes[mode].precipitation, 4);
    control[0x32] = 1;
    std::memcpy(control + 0x34, &one, 4);
    control[0x38] = 1;
    reinterpret_cast<SetControlFn>(g_game + SET_CONTROL)(w, control);
    std::memcpy(g_ours, w + CONTROL, CONTROL_SIZE);
    g_have_ours = true;
    logf("weather: %s (preset %s #%d)", kWeatherNames[mode], kModes[mode].preset, preset);
}

void weather_frame(uint8_t* tod) {
    uint8_t* global = *reinterpret_cast<uint8_t**>(g_game + WORLD_GLOBAL);
    uint8_t* holder = global ? *reinterpret_cast<uint8_t**>(global + 0x48) : nullptr;
    uint8_t* world  = holder ? *reinterpret_cast<uint8_t**>(holder + 0x98) : nullptr;
    if (!world || *reinterpret_cast<uint8_t**>(world + 0x480) != tod) return;   // only the clock's own world
    uint8_t* w = *reinterpret_cast<uint8_t**>(world + 0x488);
    if (!w) return;
    if (w != g_last_weather) g_last_weather = w, g_have_ours = false;
    const long version = g_version.load();
    const bool changed = version != g_weather_version;
    g_weather_version  = version;
    const int mode     = g_weather.load();
    const uint8_t* options = reinterpret_cast<uint8_t* (*)()>(g_game + OPTIONS)();
    if (options && options[NO_WEATHER_SCRIPTS]) return;
    if (mode == kCurrent) {
        if (ours(w)) {
            reinterpret_cast<ReleaseFn>(g_game + RELEASE)(w);
            g_have_ours = false;
            logf("weather: the game's own again");
        }
        return;
    }
    const bool own = ours(w);
    if (!released(w) && !(own && changed)) return;   // the game's own control: left alone
    apply(w, mode);
}

unsigned char on_update(uint8_t* tod, float dt, void* out, void* unused) {
    if (tod) {
        __try {
            const long version = g_version.load();
            const bool changed = version != g_clock_version;
            g_clock_version    = version;
            if (tod != g_last_tod) g_last_tod = tod, g_held_tod = nullptr;   // another world
            if (g_lock.load() && !tod[TOD_FIXED] && !tod[TOD_STOP_LOCKED] && !tod[TOD_STOPPED] && !tod[TOD_HAS_TARGET]) {
                if (changed || !still_held(tod)) hold(tod);
                dt = 0.0f;
            } else if (g_held_tod == tod) {
                g_held_tod = nullptr;
            }
            weather_frame(tod);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
    return g_update(tod, dt, out, unused);
}

DWORD WINAPI start(LPVOID) {
    g_game = static_cast<uint8_t*>(g_api->wait_for_code(0xFFFFFFFFu));
    if (!g_game) return 0;
    for (const Check& c : kChecks)
        if (std::memcmp(g_game + c.rva, c.bytes, c.length)) {
            logf("the game's code at game+0x%llX (%s) isn't the 27 Jul 2015 exe's; time and weather are the game's",
                 static_cast<unsigned long long>(c.rva), c.what);
            return 0;
        }
    FH2Hook* h = g_api->hook_function(g_mod, "TimeOfDay::Update", g_game + TOD_UPDATE, reinterpret_cast<void*>(&on_update),
                                      reinterpret_cast<void**>(&g_update));
    if (h && g_api->enable_hooks(g_mod, h)) logf("ready");
    return 0;
}

void save_hour(float hour) {
    wchar_t b[32];
    std::swprintf(b, 32, L"%g", hour);
    WritePrivateProfileStringW(L"WeatherControl", L"Hour", b, g_ini.c_str());
}

} // namespace

FH2MOD_EXPORT int fh2mod_init(const FH2ModApi* api) {
    if (api->api_version < 13 || api->game() != FH2MOD_GAME_FF) return 1;
    g_api = api;
    FH2ModInfo info{};
    info.size             = sizeof info;
    info.name             = "FF Weather Control";
    info.version          = FFWC_VERSION;
    info.platform_version = FH2MOD_PLATFORM_VERSION;
    info.check_updates    = 0;
    info.description      = "Lock the time of day and choose the weather in free roam (after Set Time & Weather FH2 by Pantsedit).";
    g_mod                 = api->register_mod(&info);
    if (!g_mod) return 1;
    g_ini = std::wstring(api->azimuth_dir) + L"\\fh2ff-mods\\FFWeatherControl.ini";
    wchar_t b[32] = {};
    GetPrivateProfileStringW(L"WeatherControl", L"Hour", L"12", b, 32, g_ini.c_str());
    float hour = std::wcstof(b, nullptr);
    if (!(hour >= 0 && hour <= 23.75f)) hour = 12;
    g_hour = hour;

    FH2Setting s{};
    s.size        = sizeof s;
    s.key         = "Lock";
    s.label       = "Time of day lock";
    s.description = "Holds free roam's clock at the locked hour. Races, missions and cutscenes keep their own time. Off at each start.";
    s.on_change   = [](void*, const char*, int v) {
        g_lock = v != 0;
        ++g_version;
    };
    api->add_setting(g_mod, &s);
    s              = FH2Setting{};
    s.size         = sizeof s;
    s.key          = "Hour";
    s.label        = "Locked hour";
    s.description  = "The hour the clock is held at: 0 is midnight, 12 noon, 18.5 half past six in the evening.";
    s.kind         = FH2_SETTING_SLIDER;
    s.min          = 0;
    s.max          = 23.75f;
    s.step         = 0.25f;
    s.decimals     = 2;
    s.slider_value = hour;
    s.on_slide     = [](void*, const char*, float v) {
        g_hour = v;
        ++g_version;
        save_hour(v);
    };
    api->add_setting(g_mod, &s);
    s              = FH2Setting{};
    s.size         = sizeof s;
    s.key          = "Weather";
    s.label        = "Weather";
    s.description  = "Free roam's weather. Current: the game's own. Races, missions and cutscenes keep theirs. Current at each start.";
    s.kind         = FH2_SETTING_CHOICE;
    s.choices      = kWeatherNames;
    s.choice_count = kWeathers;
    s.on_change    = [](void*, const char*, int v) {
        g_weather = v;
        ++g_version;
    };
    api->add_setting(g_mod, &s);
    if (HANDLE t = CreateThread(nullptr, 0, start, nullptr, 0, nullptr)) CloseHandle(t);
    return 0;
}
