// FF Extra Options: what the features share.
#pragma once
#include "fh2mod.h"

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

namespace ffeo {

extern const FH2ModApi* g_api;
extern FH2Mod* g_mod;
extern uint8_t* g_game;   // the game's base, once its code is up (Feature::start's)

void logf(const char* fmt, ...);

// fh2ff-mods\FFExtraOptions.ini, [section] key.
int ini_int(const char* section, const char* key, int fallback);
void ini_set(const char* section, const char* key, int value);

float ini_float(const char* section, const char* key, float fallback);
void ini_set_float(const char* section, const char* key, float value);

// Rows on the MODS page, each kept in the ini ([section] key). Call from a feature's init; each returns the value.
using SwitchFn = void (*)(bool on);
using ChoiceFn = void (*)(int index);
using SliderFn = void (*)(float value);
bool add_switch(const char* section, const char* key, const char* label, const char* description, bool fallback,
                SwitchFn changed, bool needs_restart = false);
int add_choice(const char* section, const char* key, const char* label, const char* description,
               const char* const* names, int count, int fallback, ChoiceFn changed, bool needs_restart = false);
float add_slider(const char* section, const char* key, const char* label, const char* description, float min,
                 float max, float step, int decimals, float fallback, SliderFn changed);

// The 27 Jul 2015 exe's bytes at game+rva are these.
bool code_is(uintptr_t rva, const void* bytes, std::size_t n);
// A rel32 call at game+rva goes to game+target.
bool calls(uintptr_t rva, uintptr_t target);

// One feature: init from fh2mod_init (its settings), start once the game's code is up (its hooks). start's return
// is logged; false means it stays off this session.
struct Feature {
    const char* name;
    void (*init)();
    bool (*start)();
};

} // namespace ffeo
