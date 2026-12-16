// Display units: power in hp, PS or kW, whatever the units setting, as Extra Options' (fh2/display_units.c) in FH2: in
// Fast & Furious, the car select's power. (Extra Options' spring rates aren't here: they're only shown in tuning, which
// Fast & Furious doesn't have.)
//
// The game builds its units table (0x18A8 bytes: a vtable, then 7 unit systems x 45 dimensions of {dimension, unit,
// format, label, decimals}) with game+0x12670F0 and publishes it at game+0x36CC1B8 (mov [rip], rbx at
// game+0x1263D3A); everything that shows a value reads it from there. That store is hooked: copies of the table are
// made with the power (dimension 16) or spring (26) rows of every system set to the chosen unit, from the game's own
// formats and labels, and the chosen copy is the one published. A change on the MODS page swaps the published
// pointer; the copies are never changed after they're made.
//
// FFExtraOptions.ini [Units]: Power=0 (the game's, hp, PS, kW).
#include "features.h"

#include <atomic>

namespace ffeo {
namespace {

constexpr uintptr_t kStore   = 0x1263D3A;   // mov [rip+0x2468477], rbx: the table published
constexpr uintptr_t kTablePtr = 0x36CC1B8;
constexpr unsigned char kStoreBytes[] = {0x48, 0x89, 0x1D, 0x77, 0x84, 0x46, 0x02};
constexpr int kSystems = 7, kDimensions = 45, kPower = 16, kSpring = 26;

struct Row {
    int dimension, unit, format, label, decimals;
};
struct Table {
    void* vtable;
    Row rows[kSystems][kDimensions];
    unsigned padding;
};
static_assert(sizeof(Table) == 0x18A8, "the game's units table");

Table* g_vanilla = nullptr;
Table g_copies[4][4];
std::atomic<int> g_power{0}, g_spring{0};

// The unit, and where the game keeps its format and label ids for it (set as the table's made).
struct Unit {
    int unit;
    uintptr_t format, label;
    int decimals;
};
constexpr Unit kPowerUnits[4]  = {{}, {25, 0x36CC0EC, 0x36CBFB0, 0}, {28, 0x36CBF94, 0x36CC070, 0}, {27, 0x36CC120, 0x36CBEE0, 0}};
constexpr Unit kSpringUnits[4] = {{}, {49, 0x36CBF3C, 0x36CBF98, 2}, {48, 0x36CBEDC, 0x36CBF0C, 1}, {50, 0x36CC140, 0x36CBF14, 2}};

Row row(int dimension, const Unit& u) {
    Row r{dimension, u.unit, 0, 0, u.decimals};
    std::memcpy(&r.format, g_game + u.format, 4);
    std::memcpy(&r.label, g_game + u.label, 4);
    return r;
}

Table* chosen() {
    const int p = g_power.load(), s = g_spring.load();
    return p || s ? &g_copies[p][s] : g_vanilla;
}

void capture(Table* table) {
    g_vanilla = table;
    for (int p = 0; p < 4; ++p)
        for (int s = 0; s < 4; ++s) {
            Table* copy = &g_copies[p][s];
            std::memcpy(copy, table, sizeof *copy);
            for (int system = 0; system < kSystems; ++system) {
                if (p) copy->rows[system][kPower] = row(kPower, kPowerUnits[p]);
                if (s) copy->rows[system][kSpring] = row(kSpring, kSpringUnits[s]);
            }
        }
}

void on_store(FH2Context* c, void*) {
    auto* table = reinterpret_cast<Table*>(c->rbx);
    if (!table) return;
    capture(table);
    c->rbx = reinterpret_cast<uint64_t>(chosen());   // the game publishes the chosen one (rbx isn't read again after)
}

void publish() {
    if (g_game && g_vanilla) InterlockedExchangePointer(reinterpret_cast<void* volatile*>(g_game + kTablePtr), chosen());
}

constexpr const char* kPowerNames[]  = {"The game's", "hp", "PS", "kW"};

void init() {
    g_power  = add_choice("Units", "Power", "Units: power", "Power in hp, PS or kW, whatever the units setting says.", kPowerNames, 4, 0,
                          [](int i) {
                             g_power = i;
                             publish();
                         });
}

bool start() {
    if (!code_is(kStore, kStoreBytes, sizeof kStoreBytes)) {
        logf("units: the units table's code isn't the 27 Jul 2015 exe's; units stay the game's");
        return false;
    }
    // Already made (a late start): take it as it is.
    if (auto* table = *reinterpret_cast<Table**>(g_game + kTablePtr)) {
        capture(table);
        publish();
    }
    FH2Hook* h = g_api->hook_instruction(g_mod, "the units table (published)", g_game + kStore, &on_store, nullptr);
    return h && g_api->enable_hooks(g_mod, h);
}

} // namespace

const Feature kDisplayUnits = {"units", init, start};

} // namespace ffeo
