// Return to garage: the pause menu's X becomes "Return to garage" in free roam (it's Help on PC, which does nothing
// useful), as Extra Options' (fh2/return_garage.c) in FH2: X asks Yes / No with the game's own dialog, and Yes closes
// the pause menu and takes you and your car to your garage. Fast & Furious has its own fast travel to the garage (the
// state machine fast_travel_to_garage_state_machine, TargetFlow garage.fast_travel_to_garage_flow, on the
// mission_notifications entity), with its loading screen: that's what's started, so no game file is changed.
//
//  - The prompt: PauseMenuTiled's set-up (its vtable slot game+0x2E5B960, game+0xDE1D00) is hooked; after it, in free
//    roam, the footer's third button (game+0xD44610 the footer, game+0xB39A50 its label) reads "Return to garage".
//  - X: the footer's Help action (a std::function's call, its vtable slot game+0x2E626D8, game+0xDF7900) is hooked;
//    in free roam it shows the game's Yes / No dialog (game+0xD3A850; its title +0x460 and text +0x468; its buttons,
//    game+0xC93240 / 0xC93850 with the game's own HelpButtons Yes / No; game+0xE37030, 0xDEF300, 0xDEEE40) instead of
//    the help, and anywhere else it's the help as before.
//  - Yes: once the dialog has gone (the page's +0x2A0 clear), the pause menu is closed as B closes it (PauseMenuTiled's
//    Back, game+0xDD1E60), from its update (slot game+0x2E5B9A0, game+0xDE68B0).
//  - The trip: GameStateMachineComponent's activation (its vtable slot game+0x2CE1370, game+0x5A1040) is hooked; the
//    component whose TargetFlow (+0xB0) is garage.fast_travel_to_garage_flow is kept by a weak reference (+0x30, to
//    +0x28). Once you're driving in free roam again (the simulation running; the event context free roam; not a car
//    meet; the game taking driving input; its location activation not blocked, game+0x9E2D90; the flow not running,
//    game+0x5A1830), the flow is started with game+0x5ABC10(component), from the car's update (slot game+0x2C9CAB0).
//
// FFExtraOptions.ini [ReturnGarage]: On=1.
#include "features.h"

#include <atomic>

namespace ffeo {
namespace {

constexpr uintptr_t kActivateSlot = 0x2CE1370, kActivate = 0x5A1040;
constexpr uintptr_t kCarUpdateSlot = 0x2C9CAB0, kCarUpdate = 0x2AF960;
constexpr uintptr_t kPauseInitSlot = 0x2E5B960, kPauseInit = 0xDE1D00;
constexpr uintptr_t kPauseUpdateSlot = 0x2E5B9A0, kPauseUpdate = 0xDE68B0;
constexpr uintptr_t kHelpSlot = 0x2E626D8, kHelp = 0xDF7900;
constexpr uintptr_t kStartFlow = 0x5ABC10, kFlowRunning = 0x5A1830, kActivationBlocked = 0x9E2D90;
constexpr uintptr_t kPlayerManager = 0x3515E60, kContextHolder = 0x352B3B0, kEventContext = 0x219530;
constexpr uintptr_t kPresentations = 0x35B8D08, kPresentation = 0xFC09C0;
constexpr uintptr_t kInputs = 0x36C6FD8, kCurrentInput = 0xB8A8;
constexpr uintptr_t kFooter = 0xD44610, kFooterLabel = 0xB39A50, kMakeString = 0x1425A40, kRelease = 0x25ED30;
constexpr uintptr_t kButtons = 0xC93240, kButton = 0xC93850, kLocalized = 0x1260550, kYesKey = 0x35B3D98, kNoKey = 0x35B33A4;
constexpr uintptr_t kDialog = 0xD3A850, kDialogButtons = 0xE37030, kDialogKind = 0xDEF300, kDialogCallback = 0xDEEE40,
                    kDialogChosen = 0xE18610, kBack = 0xDD1E60, kAllocate = 0x3286D0, kFree = 0x322A70;
constexpr char kTarget[] = "garage.fast_travel_to_garage_flow";
const wchar_t kLabel[]    = L"Return to garage";
const wchar_t kQuestion[] = L"Take your car back to your garage?";

struct Shared {
    void* object;
    uint8_t* counter;   // std::shared_ptr's control block: uses at +8, weak at +0xC; vtable [0] destroy, [1] delete
};
struct GameString {
    union {
        char text[16];
        const char* pointer;
    };
    std::size_t size, capacity;
};

std::atomic<bool> g_on{true};
SRWLOCK g_lock      = SRWLOCK_INIT;
Shared g_location{};   // weak
std::atomic<bool> g_pending{false};   // the trip, once driving
std::atomic<ULONGLONG> g_deadline{0};
const char* g_waiting = "";
// The dialog and the pause menu's closing (the UI thread)
void* g_asking       = nullptr;   // the page whose dialog is up
void* g_closing      = nullptr;   // the page to close once the dialog's gone
ULONGLONG g_close_at = 0;

using OneFn       = void (*)(void* self);
using HelpFn      = unsigned char (*)(void* delegate, void* args);
using CarUpdateFn = uintptr_t (*)(void* car, float dt, float frame_dt, unsigned frame);
OneFn g_activate         = nullptr;
OneFn g_pause_init       = nullptr;
OneFn g_pause_update     = nullptr;
HelpFn g_help            = nullptr;
CarUpdateFn g_car_update = nullptr;

template <class F> F fn(uintptr_t rva) { return reinterpret_cast<F>(g_game + rva); }

void release_weak(Shared s) {
    if (s.counter && InterlockedDecrement(reinterpret_cast<volatile LONG*>(s.counter + 0xC)) == 0)
        reinterpret_cast<void (*)(void*)>((*reinterpret_cast<void***>(s.counter))[1])(s.counter);
}
void release_strong(Shared s) {
    if (!s.counter) return;
    if (InterlockedDecrement(reinterpret_cast<volatile LONG*>(s.counter + 8)) == 0) {
        reinterpret_cast<void (*)(void*)>((*reinterpret_cast<void***>(s.counter))[0])(s.counter);
        release_weak(s);
    }
}
void release_object(void* o) {   // an AVUI object: its count at +0x10
    if (o && InterlockedDecrement(reinterpret_cast<volatile LONG*>(static_cast<uint8_t*>(o) + 0x10)) == 0) fn<OneFn>(kRelease)(o);
}
void* make_string(const wchar_t* text) {
    void* s = nullptr;
    fn<void** (*)(void**, const wchar_t*)>(kMakeString)(&s, text);
    return s;
}

// ---- the state machine and the trip ----
bool is_target(const uint8_t* component) {
    const auto* flow = reinterpret_cast<const GameString*>(component + 0xB0);
    if (flow->size != sizeof kTarget - 1) return false;
    const char* text = flow->capacity >= 16 ? flow->pointer : flow->text;
    return !std::memcmp(text, kTarget, flow->size);
}

void keep(uint8_t* component) {
    Shared ref;
    std::memcpy(&ref, component + 0x30, sizeof ref);
    if (ref.object != component + 0x28 || !ref.counter) return;
    InterlockedIncrement(reinterpret_cast<volatile LONG*>(ref.counter + 0xC));
    AcquireSRWLockExclusive(&g_lock);
    const Shared previous = g_location;
    g_location            = ref;
    ReleaseSRWLockExclusive(&g_lock);
    release_weak(previous);
}

void on_activate(void* component) {
    g_activate(component);
    __try {
        if (is_target(static_cast<uint8_t*>(component))) keep(static_cast<uint8_t*>(component));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool have_location() {
    AcquireSRWLockShared(&g_lock);
    const bool have = g_location.counter && *reinterpret_cast<volatile LONG*>(g_location.counter + 8) > 0;
    ReleaseSRWLockShared(&g_lock);
    return have;
}

bool lock_location(Shared* out) {
    *out = {};
    AcquireSRWLockShared(&g_lock);
    const Shared ref = g_location;
    if (ref.counter) {
        auto* uses = reinterpret_cast<volatile LONG*>(ref.counter + 8);
        for (LONG n = InterlockedCompareExchange(uses, 0, 0); n > 0 && n < 0x7FFFFFFF;) {
            const LONG seen = InterlockedCompareExchange(uses, n + 1, n);
            if (seen == n) {
                *out = {static_cast<uint8_t*>(ref.object) - 0x28, ref.counter};
                break;
            }
            n = seen;
        }
    }
    ReleaseSRWLockShared(&g_lock);
    return out->object != nullptr;
}

// Free roam (the event context's type 2), not a car meet (presentation 11); `running`: and the simulation not paused.
bool free_roam(bool running) {
    if (running) {
        uint8_t* manager = *reinterpret_cast<uint8_t**>(g_game + kPlayerManager);
        uint8_t* sim     = manager ? *reinterpret_cast<uint8_t**>(manager + 0x48) : nullptr;
        if (!sim || sim[0x28]) return false;
    }
    void* holder = *reinterpret_cast<void**>(g_game + kContextHolder);
    if (!holder) return false;
    Shared sh{};
    fn<void* (*)(void*, Shared*)>(kEventContext)(holder, &sh);
    const int type = sh.object ? *reinterpret_cast<int*>(static_cast<uint8_t*>(sh.object) + 0x60) : -1;
    release_strong(sh);
    if (type != 2) return false;
    uint8_t* services = *reinterpret_cast<uint8_t**>(g_game + kPresentations);
    uint8_t* presents = services ? *reinterpret_cast<uint8_t**>(services + 0x50) : nullptr;
    if (presents && *reinterpret_cast<void**>(presents + 8)) {
        Shared p{};
        fn<void* (*)(void*, Shared*)>(kPresentation)(presents, &p);
        const int mode = p.object ? *reinterpret_cast<int*>(static_cast<uint8_t*>(p.object) + 0x3CC) : -1;
        release_strong(p);
        if (mode == 11) return false;   // a car meet
    }
    return true;
}

bool driving_input() {
    uint8_t* all   = *reinterpret_cast<uint8_t**>(g_game + kInputs);
    uint8_t* input = all ? *reinterpret_cast<uint8_t**>(all + kCurrentInput) : nullptr;
    if (!input) return false;
    struct {
        void* proxy;
        uint8_t** blocks;
        std::size_t capacity, start, count;
    } q;
    std::memcpy(&q, input + 0x38, sizeof q);
    if (!q.count || !q.blocks || !q.capacity || q.capacity > 4096 || (q.capacity & (q.capacity - 1))) return false;
    uint8_t* block = q.blocks[(q.start / 2) & (q.capacity - 1)];
    return block && (*reinterpret_cast<uint32_t*>(block + (q.start % 2) * 8 + 4) & 1);
}

void travel_tick() {
    if (GetTickCount64() > g_deadline.load()) {
        g_pending = false;
        logf("return to garage: not done in time (%s)", g_waiting);
        return;
    }
    if (!free_roam(true)) return void(g_waiting = "not driving in free roam");
    if (!driving_input()) return void(g_waiting = "the game isn't taking driving input");
    if (fn<unsigned char (*)()>(kActivationBlocked)()) return void(g_waiting = "the game's travel is blocked");
    Shared location;
    if (!lock_location(&location)) return void(g_waiting = "the garage's travel isn't loaded");
    g_pending = false;
    if (fn<unsigned char (*)(void*)>(kFlowRunning)(location.object)) logf("return to garage: already on its way");
    else logf(fn<unsigned char (*)(void*)>(kStartFlow)(location.object) ? "return to garage: on the way" : "return to garage: the game declined");
    release_strong(location);
}

uintptr_t on_car_update(void* car, float dt, float frame_dt, unsigned frame) {
    const uintptr_t r = g_car_update(car, dt, frame_dt, frame);
    if (g_pending.load()) {
        __try {
            travel_tick();
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            g_pending = false;
        }
    }
    return r;
}

// ---- the pause menu ----
bool available(void* page) {
    return g_on.load() && page && *reinterpret_cast<void**>(static_cast<uint8_t*>(page) + 0x310) && have_location() && free_roam(false);
}

bool available_guarded(void* page) {
    __try {
        return available(page);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void label_footer(void* page) {
    void* footer = fn<void* (*)(void*)>(kFooter)(page);
    void* label  = make_string(kLabel);
    if (footer && label) {
        fn<void (*)(void*, int, void**)>(kFooterLabel)(footer, 2, &label);   // takes the label
        label = nullptr;
    }
    release_object(label);
}

void on_pause_init(void* page) {
    if (g_asking != page) g_asking = nullptr;
    if (g_closing != page) g_closing = nullptr;
    g_pause_init(page);
    if (!available_guarded(page)) return;
    __try {
        label_footer(page);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void on_pause_update(void* page) {
    g_pause_update(page);
    if (g_closing != page) return;
    if (GetTickCount64() > g_close_at + 5000) {
        g_closing = nullptr;
        logf("return to garage: the pause menu didn't close; cancelled");
        return;
    }
    // the dialog gone, and a moment for the page to settle
    if (*reinterpret_cast<void**>(static_cast<uint8_t*>(page) + 0x2A0) || GetTickCount64() < g_close_at) return;
    g_closing = nullptr;
    if (!available_guarded(page)) return;
    g_deadline = GetTickCount64() + 15000;
    g_waiting  = "the pause menu is closing";
    g_pending  = true;
    fn<OneFn>(kBack)(page);
}

// The dialog's answer: a std::function the dialog keeps, called with no arguments when a button's chosen.
struct Confirmation {
    void** vtable;
    void *page, *dialog;
};
void* clone(Confirmation* self, void* to) {
    if (!to) to = fn<void* (*)(std::size_t)>(kAllocate)(sizeof *self);
    if (to) std::memcpy(to, self, sizeof *self);
    return to;
}
void answered(Confirmation* self) {
    if (g_asking != self->page) return;
    g_asking     = nullptr;
    void* button = fn<void* (*)(void*)>(kDialogChosen)(self->dialog);
    if (!button || *reinterpret_cast<int*>(static_cast<uint8_t*>(button) + 0x68) != 0) return;   // 0: Yes
    g_closing  = self->page;
    g_close_at = GetTickCount64() + 300;
    logf("return to garage: yes");
}
void* type_of(void*) { return nullptr; }
void destroy(Confirmation* self, unsigned char free) {
    if (free) fn<OneFn>(kFree)(self);
}
void* g_confirmation_vtable[] = {reinterpret_cast<void*>(&clone), reinterpret_cast<void*>(&clone), reinterpret_cast<void*>(&answered),
                                 reinterpret_cast<void*>(&type_of), reinterpret_cast<void*>(&destroy)};
struct Function {
    Confirmation storage;
    Confirmation* target;
};

bool add_button(void* buttons, int value, uintptr_t key) {
    void *label = nullptr, *button = nullptr;
    fn<void** (*)(void**, const char*, unsigned)>(kLocalized)(&label, "HelpButtons", *reinterpret_cast<unsigned*>(g_game + key));
    if (!label) return false;
    fn<void** (*)(void**, const int*, void**)>(kButton)(&button, &value, &label);
    reinterpret_cast<void (*)(void*)>((*reinterpret_cast<void***>(label))[3])(label);
    if (!button) return false;
    void* items     = *reinterpret_cast<void**>(static_cast<uint8_t*>(buttons) + 0x50);
    const int count = *reinterpret_cast<int*>(static_cast<uint8_t*>(items) + 0x30);
    reinterpret_cast<void (*)(void*, int, void*)>((*reinterpret_cast<void***>(buttons))[8])(buttons, count, button);
    release_object(button);
    return true;
}

void ask(void* page) {
    if (g_asking || g_closing || g_pending.load()) return;
    void* buttons = nullptr;
    fn<void** (*)(void**)>(kButtons)(&buttons);
    if (!buttons) return;
    void* dialog = add_button(buttons, 0, kYesKey) && add_button(buttons, 1, kNoKey) ? fn<void* (*)(void*)>(kDialog)(page) : nullptr;
    if (dialog) {
        auto** title = reinterpret_cast<void**>(static_cast<uint8_t*>(dialog) + 0x460);
        auto** body  = reinterpret_cast<void**>(static_cast<uint8_t*>(dialog) + 0x468);
        release_object(*title);
        release_object(*body);
        *title = make_string(kLabel);
        *body  = make_string(kQuestion);
        fn<void (*)(void*, void*)>(kDialogButtons)(dialog, static_cast<uint8_t*>(buttons) + 0x38);
        fn<void (*)(void*, int)>(kDialogKind)(dialog, 5);
        Function f{{g_confirmation_vtable, page, dialog}, nullptr};
        f.target = &f.storage;
        g_asking = page;
        fn<void (*)(void*, int, Function*, unsigned char)>(kDialogCallback)(dialog, 0, &f, 1);
    }
    release_object(buttons);
}

unsigned char on_help(void* delegate, void* args) {
    void* page = *reinterpret_cast<void**>(static_cast<uint8_t*>(delegate) + 8);
    if (!available_guarded(page)) return g_help(delegate, args);
    __try {
        ask(page);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_asking = nullptr;
        logf("return to garage: the dialog crashed");
    }
    return 1;
}

void init() {
    g_on = add_switch("ReturnGarage", "On", "Return to garage (X in the pause menu)",
                      "In free roam, the pause menu's X takes you and your car back to your garage, after a Yes / No.", true,
                      [](bool on) { g_on = on; });
}

bool start() {
    struct {
        uintptr_t slot, expect;
    } const slots[] = {{kActivateSlot, kActivate}, {kCarUpdateSlot, kCarUpdate}, {kPauseInitSlot, kPauseInit}, {kPauseUpdateSlot, kPauseUpdate}, {kHelpSlot, kHelp}};
    for (const auto& s : slots)
        if (*reinterpret_cast<void**>(g_game + s.slot) != g_game + s.expect) {
            logf("return to garage: the game's code at game+0x%llX isn't the 27 Jul 2015 exe's; it's off", static_cast<unsigned long long>(s.slot));
            return false;
        }
    FH2Hook* hooks[] = {
        g_api->hook_pointer(g_mod, "the state machines' activation (the garage's travel)", reinterpret_cast<void**>(g_game + kActivateSlot),
                            reinterpret_cast<void*>(&on_activate), reinterpret_cast<void**>(&g_activate)),
        g_api->hook_pointer(g_mod, "the car's update (return to garage)", reinterpret_cast<void**>(g_game + kCarUpdateSlot),
                            reinterpret_cast<void*>(&on_car_update), reinterpret_cast<void**>(&g_car_update)),
        g_api->hook_pointer(g_mod, "the pause menu's set-up (Return to garage on X)", reinterpret_cast<void**>(g_game + kPauseInitSlot),
                            reinterpret_cast<void*>(&on_pause_init), reinterpret_cast<void**>(&g_pause_init)),
        g_api->hook_pointer(g_mod, "the pause menu's update (Return to garage)", reinterpret_cast<void**>(g_game + kPauseUpdateSlot),
                            reinterpret_cast<void*>(&on_pause_update), reinterpret_cast<void**>(&g_pause_update)),
        g_api->hook_pointer(g_mod, "the pause menu's X (Help)", reinterpret_cast<void**>(g_game + kHelpSlot), reinterpret_cast<void*>(&on_help),
                            reinterpret_cast<void**>(&g_help)),
    };
    for (FH2Hook* h : hooks)
        if (!h) return false;
    for (FH2Hook* h : hooks)
        if (!g_api->enable_hooks(g_mod, h)) return false;
    return true;
}

} // namespace

const Feature kReturnGarage = {"return to garage", init, start};

} // namespace ffeo
