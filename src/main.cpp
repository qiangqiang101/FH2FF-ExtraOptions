// FF Extra Options: Extra Options' features for Forza Horizon 2 Presents Fast & Furious (the 27 Jul 2015 exe), as an
// FH2 Mod Platform mod (platform 2.10.0, API 14). It goes in fh2ff-mods next to azimuth.exe. Extra Options itself
// (ForzaHorizon2_ExtraOptions) patches FH2's 24 Nov 2015 exe and doesn't run in Fast & Furious; each feature here is
// its FH2 counterpart's, with Fast & Furious's addresses and checks. Each one's settings are on its MODS page and in
// fh2ff-mods\FFExtraOptions.ini.
#include "common.h"
#include "features.h"

#include <cstdarg>
#include <cstdio>
#include <cwchar>

namespace ffeo {

const FH2ModApi* g_api = nullptr;
FH2Mod* g_mod          = nullptr;
uint8_t* g_game        = nullptr;

namespace {

std::wstring g_ini;

std::wstring wide(const char* s) {
    std::wstring w;
    while (*s) w += static_cast<wchar_t>(static_cast<unsigned char>(*s++));
    return w;
}

// A row on the MODS page and where its value is kept.
struct Row {
    std::string section, key;
    std::string row;   // the MODS page's key: unique within the mod, so the section's in it ("SkipIntro_On")
    SwitchFn on_switch = nullptr;
    ChoiceFn on_choice = nullptr;
    SliderFn on_slide  = nullptr;
};
Row g_rows[96];
int g_nrows = 0;

Row* new_row(const char* section, const char* key) {
    if (g_nrows >= 96) return nullptr;
    Row& r = g_rows[g_nrows++];
    r      = Row{section, key, std::string(section) + "_" + key};
    return &r;
}

void row_changed(void* user, const char*, int value) {
    const Row& r = *static_cast<Row*>(user);
    ini_set(r.section.c_str(), r.key.c_str(), value);
    if (r.on_switch) r.on_switch(value != 0);
    if (r.on_choice) r.on_choice(value);
}

void row_slid(void* user, const char*, float value) {
    const Row& r = *static_cast<Row*>(user);
    ini_set_float(r.section.c_str(), r.key.c_str(), value);
    if (r.on_slide) r.on_slide(value);
}

DWORD WINAPI start(LPVOID) {
    g_game = static_cast<uint8_t*>(g_api->wait_for_code(0xFFFFFFFFu));
    if (!g_game) return 0;
    for (const Feature* f : kFeatures)
        if (f->start && !f->start()) logf("%s: off this session (see above)", f->name);
    return 0;
}

} // namespace

void logf(const char* fmt, ...) {
    char line[512];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    g_api->log(g_mod, line);
}

int ini_int(const char* section, const char* key, int fallback) {
    return static_cast<int>(GetPrivateProfileIntW(wide(section).c_str(), wide(key).c_str(), fallback, g_ini.c_str()));
}

void ini_set(const char* section, const char* key, int value) {
    WritePrivateProfileStringW(wide(section).c_str(), wide(key).c_str(), std::to_wstring(value).c_str(), g_ini.c_str());
}

float ini_float(const char* section, const char* key, float fallback) {
    wchar_t w[32] = {};
    GetPrivateProfileStringW(wide(section).c_str(), wide(key).c_str(), L"", w, 32, g_ini.c_str());
    wchar_t* end = nullptr;
    const float v = std::wcstof(w, &end);
    return end && end != w ? v : fallback;
}

void ini_set_float(const char* section, const char* key, float value) {
    char b[32];
    std::snprintf(b, sizeof b, "%g", value);
    WritePrivateProfileStringW(wide(section).c_str(), wide(key).c_str(), wide(b).c_str(), g_ini.c_str());
}

bool add_switch(const char* section, const char* key, const char* label, const char* description, bool fallback,
                SwitchFn changed, bool needs_restart) {
    const bool on = ini_int(section, key, fallback ? 1 : 0) != 0;
    Row* r        = new_row(section, key);
    if (!r) return on;
    r->on_switch = changed;
    FH2Setting row{};
    row.size          = sizeof row;
    row.key           = r->row.c_str();
    row.label         = label;
    row.description   = description;
    row.value         = on ? 1 : 0;
    row.needs_restart = needs_restart ? 1 : 0;
    row.on_change     = row_changed;
    row.user          = r;
    g_api->add_setting(g_mod, &row);
    return on;
}

int add_choice(const char* section, const char* key, const char* label, const char* description,
               const char* const* names, int count, int fallback, ChoiceFn changed, bool needs_restart) {
    int v = ini_int(section, key, fallback);
    if (v < 0 || v >= count) v = fallback;
    Row* r = new_row(section, key);
    if (!r) return v;
    r->on_choice = changed;
    FH2Setting row{};
    row.size          = sizeof row;
    row.key           = r->row.c_str();
    row.label         = label;
    row.description   = description;
    row.kind          = FH2_SETTING_CHOICE;
    row.choices       = names;
    row.choice_count  = static_cast<uint32_t>(count);
    row.value         = v;
    row.needs_restart = needs_restart ? 1 : 0;
    row.on_change     = row_changed;
    row.user          = r;
    g_api->add_setting(g_mod, &row);
    return v;
}

float add_slider(const char* section, const char* key, const char* label, const char* description, float min,
                 float max, float step, int decimals, float fallback, SliderFn changed) {
    float v = ini_float(section, key, fallback);
    if (!(v >= min && v <= max)) v = fallback;
    Row* r = new_row(section, key);
    if (!r) return v;
    r->on_slide = changed;
    FH2Setting row{};
    row.size         = sizeof row;
    row.key          = r->row.c_str();
    row.label        = label;
    row.description  = description;
    row.kind         = FH2_SETTING_SLIDER;
    row.min          = min;
    row.max          = max;
    row.step         = step;
    row.slider_value = v;
    row.decimals     = decimals;
    row.on_slide     = row_slid;
    row.user         = r;
    g_api->add_setting(g_mod, &row);
    return v;
}

bool code_is(uintptr_t rva, const void* bytes, std::size_t n) { return g_game && !std::memcmp(g_game + rva, bytes, n); }

bool calls(uintptr_t rva, uintptr_t target) {
    if (!g_game || g_game[rva] != 0xE8) return false;
    int32_t rel = 0;
    std::memcpy(&rel, g_game + rva + 1, 4);
    return g_game + rva + 5 + rel == g_game + target;
}

} // namespace ffeo

// Started before the other mods: SkipIntro has to hook within a second of the game's code being up, which a slow mod
// loaded before it (Platform.NET loads .NET) would make it miss.
FH2MOD_START_FIRST

FH2MOD_EXPORT int fh2mod_init(const FH2ModApi* api) {
    using namespace ffeo;
    // Fast & Furious came with API 14. Asking which game runs also tells the platform this mod knows: in Fast &
    // Furious it refuses hooks from mods that never asked, as they were made for Forza Horizon 2.
    if (api->api_version < 14 || api->game() != FH2MOD_GAME_FF) return 1;
    g_api = api;
    FH2ModInfo info{};
    info.size             = sizeof info;
    info.name             = "FF Extra Options";
    info.version          = FFEO_VERSION;
    info.platform_version = FH2MOD_PLATFORM_VERSION;
    info.check_updates    = 1;
    info.github_repo      = "qiangqiang101/FH2FF-ExtraOptions";
    info.description      = "Extra Options' features for Fast & Furious: skip the intro, the minimap following the camera, and more.";
    g_mod                 = api->register_mod(&info);
    if (!g_mod) return 1;
    g_ini = std::wstring(api->azimuth_dir) + L"\\fh2ff-mods\\FFExtraOptions.ini";
    for (const Feature* f : kFeatures)
        if (f->init) f->init();
    if (HANDLE t = CreateThread(nullptr, 0, start, nullptr, 0, nullptr)) CloseHandle(t);
    return 0;
}
