// Garage Photo Mode: View (the Back button) takes Photo Mode in the garage, as Extra Options' (fh2/showroom_photo.c,
// its stateflow edit in fh2/garage.c) does in FH2, at Fast & Furious's sites. The car stays in the garage and Photo
// Mode's camera looks round it; B goes back to the page. The pages: the garage's car once picked (Fast & Furious's
// garage, InWorldCarSelectConfirm), the car view (CarView, CarViewPauseMenu) and the paint screen (CarColorSelect).
//
//  - The flow: ui_screens.xml (the platform's own copy, so it's edited as the game reads it: CXML4Resource's parse,
//    its vtable slot game+0x2F0D330, game+0x1405900; the resource's name +0xB8, its text +0xE0 and length +0xE8) gets
//    Extra Options' edit: show_in_world_car_select_confirm, show_view_car, show_view_car_from_pause and car_color_select
//    become _fh2_<name>, each with a _fh2_photo transition on its page, and a show_<name> of ours around it goes from
//    that transition to free look on, ui_screens.show_photo_mode, free look off and back to the page. Its hook goes in
//    straight after skip_intro.cpp's (kGaragePhotoFlow): the game reads the file a few seconds after its code is up.
//  - The transition: a page takes the transitions registered for its class and the classes it's made from
//    (States::ShowUIScreen's constructor, game+0x2498C0, as the flow is read), so _fh2_photo is registered before the
//    parse, for CarViewBase (SceneTransition<CarViewBase>, game+0xCE2360: CarView, CarViewPauseMenu and
//    InWorldCarSelectConfirm are made from it) and CarColorSelect (game+0xCBA1A0). Not for InWorldCarSelectConfirm as
//    well: the name twice on its page, and it didn't take it. (The constructors were found by the vtables they install:
//    they're the same instructions, and the exes' function pairing gave ControllerOptions' for CarViewBase's.)
//  - The button: the pages' set-up and update (InWorldCarSelectConfirm game+0x2E3CC40 / 0x2E3CC80, CarView 0x2E1C088 /
//    0x2E1C0C8, CarViewPauseMenu 0x2DAD328 / 0x2DAD368, CarColorSelect 0x2E0F280 / 0x2E0F2C0) put "Take photo"
//    (HelpButtons 0x8A64) on the help bar's View slot (game+0xD44610 the help bar, game+0xB39A50 its label), and View
//    pressed queues the _fh2_photo event on the page's behaviour (game+0x1449ED0). The pad's read whether or not the
//    game's window has the focus (NoPause feeds it the pad in the background).
//  - Photo Mode: its start (PhotoModeScene's slot game+0x2E5DB58, shared with photo_mode.cpp) sets the page's
//    showroom flag (+0x11C9) when the camera is the garage's (CUICarTargetCamera); its source camera (the call at
//    game+0xDCD162) stays the garage's orbit camera. The camera (CUIPhotoModeCamera's update, slot game+0x2D99DE8)
//    takes the pad's sticks (UICamFree's integration, slot game+0x2D99860, game+0x1065240), keeps its pitch (slot
//    game+0x2D99AC0), and skips the world's collision and height pass (the call at game+0xADD3B0), which has no
//    world to work with in the garage. The renderer's world camera, dynamic and track effects (CRenderThread,
//    RenderThreadBase and RenderThread11, slots +0xD0, +0xD8, +0xE0) are skipped for the main view while it's on.
//
// Fast & Furious's camera effects free their by-value argument with game+0x2CDCC0, where FH2 frees two strings inline.
//
// FFExtraOptions.ini [GaragePhoto]: On=1.
#include "features.h"

#include <atomic>
#include <string>

namespace ffeo {
namespace {

// ---- Fast & Furious's sites ----
constexpr uintptr_t kXmlParseSlot = 0x2F0D330, kXmlParse = 0x1405900, kAllocate = 0x3286D0, kFree = 0x322A70;
// SceneTransition<T>'s constructors, each found by the vtable it installs (RTTI): they're all the same instructions,
// so the exes' function pairing can't tell them apart (it paired FH2's CarViewBase one with ControllerOptions').
// CarViewBase's covers CarView, CarViewPauseMenu and InWorldCarSelectConfirm (pages take their classes' transitions up the
// chain): one of InWorldCarSelectConfirm's own as well made the name twice on its page, and the page didn't take it.
constexpr uintptr_t kTransitions[] = {0xCE2360 /* CarViewBase */, 0xCBA1A0 /* CarColorSelect */};
constexpr int kNumTransitions     = sizeof kTransitions / sizeof kTransitions[0];
constexpr uintptr_t kFireEvent = 0x1449ED0;
constexpr uintptr_t kHelpBar = 0xD44610, kHelpButton = 0xB643E0, kProperty = 0x1608370, kAttachedProperty = 0x354ED60,
                    kKeyProperty = 0xB68300, kLabelProperty = 0x354ED38, kSetLabel = 0xB39A50, kLocalized = 0x1260550,
                    kMakeString = 0x1425A40, kRelease = 0x25ED30;
constexpr unsigned kTakePhoto = 0x8A64;   // HelpButtons IDS_TakePhoto, the same id in FH2
constexpr int kViewSlot       = 5;        // the help bar's View button

constexpr uintptr_t kSceneStartSlot = 0x2E5DB58, kSceneEndSlot = 0x2E5DBC8;
constexpr uintptr_t kCameras = 0x3550558, kCarTargetCamera = 0x2D99BE0, kPhotoCamera = 0x2D99DE0;
constexpr uintptr_t kSourceCall = 0xDCD162, kOrbitSource = 0x2BB0B0;
constexpr uintptr_t kCameraUpdateSlot = 0x2D99DE8, kCameraUpdate = 0xADD370;
constexpr uintptr_t kIntegrateSlot = 0x2D99860, kIntegrate = 0x1062960, kReadCameraInput = 0x1065240, kStickRate = 0x1E23B58;
constexpr uintptr_t kPitchSlot = 0x2D99AC0, kPitch = 0x39CCF0;
constexpr uintptr_t kRestrictCall = 0xADD3B0, kRestrict = 0xADACD0;
constexpr uintptr_t kInputs = 0x36C6FD8, kInputsVtable = 0x2EC25D8, kCurrentInput = 0xB8A8;
constexpr uint16_t kView = 0x0020;   // XInput's BACK

constexpr uintptr_t kCameraEffects = 0xFB6950, kDynamicEffects = 0xFB6B50, kTrackEffects = 0xFDA5F0;
constexpr uintptr_t kCameraEffectsFree = 0x2CDCC0, kDynamicEffectsFree = 0x2CC9F0;
constexpr uintptr_t kRenderVtables[] = {0x2CA4AE8, 0x2EB4A80, 0x2EB50D0};   // CRenderThread, RenderThreadBase, RenderThread11

struct Page {
    const char* name;
    uintptr_t init_slot, init, update_slot, update;
};
constexpr Page kPages[] = {
    {"the garage's car view", 0x2E1C088, 0xCEF3E0, 0x2E1C0C8, 0xCF2A50},
    {"the pause menu's car view", 0x2DAD328, 0xD4E360, 0x2DAD368, 0xCF2A50},
    {"the paint screen", 0x2E0F280, 0xCCD990, 0x2E0F2C0, 0xCCFFC0},
    {"the garage's car select", 0x2E3CC40, 0xD4F2C0, 0x2E3CC80, 0xCF2A50},   // InWorldCarSelectConfirm: Fast & Furious's garage
};
constexpr int kNumPages = sizeof kPages / sizeof kPages[0];

struct GameString {
    char text[16];
    std::size_t size, capacity;
};

template <class F> F fn(uintptr_t rva) { return reinterpret_cast<F>(g_game + rva); }

std::atomic<bool> g_on{true};
std::atomic<bool> g_flow_ready{false};
std::atomic<bool> g_active{false};   // Photo Mode from a garage page, with its camera
std::atomic<int> g_requested{0};
void* g_photo_page    = nullptr;
void* g_updating      = nullptr;   // the photo camera in its update (the UI thread)

// ---- ui_screens.xml ----
#define GARAGE_PHOTO_FLOW(name, exits, routes)                                                                       \
    "<state id=\"" name "\">"                                                                                        \
    "<entry target=\"_preview\" />" exits                                                                            \
    "<parameter id=\"free_look_on\" type=\"state\" value=\"global.dummy_state\" />"                                  \
    "<parameter id=\"free_look_off\" type=\"state\" value=\"global.dummy_state\" />"                                 \
    "<node id=\"_preview\" state=\"_fh2_" name "\" free_look_on=\"{free_look_on}\" free_look_off=\"{free_look_off}\">" \
    routes "<exit target=\".exit\" /><exit id=\"_fh2_photo\" target=\"_orbit\" /></node>"                            \
    "<node id=\"_orbit\" state=\"{free_look_on}\" />"                                                                \
    "<node state=\"global.wait_for_next_frame\" />"                                                                  \
    "<node id=\"_photo\" state=\"ui_screens.show_photo_mode\"><exit id=\"back\" target=\"_restore_camera\" /></node>" \
    "<node id=\"_restore_camera\" state=\"{free_look_off}\"><exit target=\"_preview\" /></node></state>"

constexpr char kFlows[] =
    GARAGE_PHOTO_FLOW("show_view_car", "<exit id=\"get_in_car\" /><exit id=\"back\" />",
                      "<exit id=\"get_in_car\" target=\".get_in_car\" /><exit id=\"back\" target=\".back\" />")
    GARAGE_PHOTO_FLOW("show_view_car_from_pause", "", "")
    GARAGE_PHOTO_FLOW("car_color_select", "<exit id=\"done\" /><exit id=\"done_but_browse\" /><exit id=\"back\" />",
                      "<exit id=\"done\" target=\".done\" /><exit id=\"done_but_browse\" target=\".done_but_browse\" />"
                      "<exit id=\"back\" target=\".back\" />")
    GARAGE_PHOTO_FLOW("show_in_world_car_select_confirm", "<exit id=\"select_car\" /><exit id=\"back\" />",
                      "<exit id=\"select_car\" target=\".select_car\" /><exit id=\"back\" target=\".back\" />");
#undef GARAGE_PHOTO_FLOW

struct FlowEdit {
    const char *state, *behavior;
};
constexpr FlowEdit kEdits[] = {
    {"show_view_car", "UIPageCarView"},
    {"show_view_car_from_pause", "UIPageCarViewPauseMenu"},
    {"car_color_select", "UIPageCarColorSelect"},
    {"show_in_world_car_select_confirm", "UIPageInWorldCarSelectConfirm"},
};

std::size_t find_unique(const std::string& s, const std::string& what, std::size_t from = 0, std::size_t to = std::string::npos) {
    const std::size_t at = s.find(what, from);
    if (at == std::string::npos || at + what.size() > to) return std::string::npos;
    const std::size_t again = s.find(what, at + 1);
    return again != std::string::npos && again + what.size() <= to ? std::string::npos : at;
}

// Extra Options' edit: each page's state renamed _fh2_<name> (its edits from its end back, so each one's place stays
// good), then the show_<name> states of ours, at the end. Empty: not as expected.
std::string edit_flow(std::string x) {
    if (x.find("_fh2_photo") != std::string::npos) return {};
    for (int i = 0; i < static_cast<int>(sizeof kEdits / sizeof kEdits[0]); ++i) {
        const std::string state = std::string("<state id=\"") + kEdits[i].state + "\">";
        const std::string open  = std::string("<behavior id=\"") + kEdits[i].behavior + "\">";
        const std::string entry = "<entry target=\".\" />";
        const std::size_t start = find_unique(x, state);
        if (start == std::string::npos) return {};
        const std::size_t end = x.find("</state>", start);
        if (end == std::string::npos) return {};
        const std::size_t behavior = find_unique(x, open, start, end);
        if (behavior == std::string::npos) return {};
        const std::size_t close = x.find("</behavior>", behavior);
        if (close == std::string::npos || close > end) return {};
        const std::size_t at = find_unique(x, entry, start, behavior);
        if (at == std::string::npos) return {};
        x.insert(close, "<transition id=\"_fh2_photo\" target=\"._fh2_photo\" />");
        x.replace(behavior, open.size(), std::string("<behavior id=\"") + kEdits[i].behavior + "\" force_reload=\"true\">");
        x.replace(start, at + entry.size() - start,
                  std::string("<state id=\"_fh2_") + kEdits[i].state + "\"><entry target=\".\" /><exit id=\"_fh2_photo\" />");
    }
    const std::size_t group = find_unique(x, "</stategroup>");
    if (group == std::string::npos) return {};
    x.insert(group, kFlows);
    return x;
}

bool is_ui_screens(const uint8_t* resource) {
    const auto* name = reinterpret_cast<const GameString*>(resource + 0xB8);
    if (!name->size || name->size > 4096 || name->capacity < name->size) return false;
    const char* text = name->capacity >= 16 ? *reinterpret_cast<const char* const*>(name->text) : name->text;
    if (!text) return false;
    std::size_t base = 0;
    for (std::size_t i = 0; i < name->size; ++i)
        if (text[i] == '/' || text[i] == '\\') base = i + 1;
    static const char kName[] = "ui_screens.xml";
    if (name->size - base != sizeof kName - 1) return false;
    for (std::size_t i = 0; i < sizeof kName - 1; ++i) {
        char c = text[base + i];
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if (c != kName[i]) return false;
    }
    return true;
}

// The SceneTransitions the pages look _fh2_photo up in, made once and kept: their constructors add them to the
// pages' lists. (vtable, flags, a std::string, the mode at +0x30.)
struct alignas(16) Transition {
    unsigned char bytes[0x40];
};
Transition g_transitions[kNumTransitions];
bool g_registered = false;

bool edit_resource(uint8_t* resource) {
    char** text          = reinterpret_cast<char**>(resource + 0xE0);
    uint32_t* length     = reinterpret_cast<uint32_t*>(resource + 0xE8);
    if (!*text || !*length || *length > (64u << 20)) return false;
    const std::string edited = edit_flow(std::string(*text, *length));
    if (edited.empty()) return false;
    char* copy = fn<char* (*)(std::size_t)>(kAllocate)(edited.size() + 1);
    if (!copy) return false;
    std::memcpy(copy, edited.data(), edited.size());
    copy[edited.size()] = 0;
    fn<void (*)(void*)>(kFree)(*text);
    *text   = copy;
    *length = static_cast<uint32_t>(edited.size());
    return true;
}

using ParseFn = unsigned char (*)(void* resource);
ParseFn g_parse = nullptr;
unsigned char on_parse(void* resource) {
    bool ours = false, edited = false;
    __try {
        ours = is_ui_screens(static_cast<uint8_t*>(resource));
        if (ours) edited = edit_resource(static_cast<uint8_t*>(resource));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        edited = false;
    }
    // The transition's registered before the parse: the pages' <transition>s are looked up as it reads them.
    if (edited && !g_registered) {
        for (int i = 0; i < kNumTransitions; ++i) fn<void* (*)(void*, const char*)>(kTransitions[i])(&g_transitions[i], "_fh2_photo");
        g_registered = true;
    }
    const unsigned char r = g_parse(resource);
    if (!ours) return r;
    g_flow_ready = r && edited;
    logf(g_flow_ready ? "garage photo: ui_screens.xml has the garage's Photo Mode"
                      : "garage photo: ui_screens.xml isn't as expected; View doesn't take photos in the garage");
    return r;
}

// ---- the pages ----
bool can_take_photo(uint8_t* page) {
    auto* behavior = *reinterpret_cast<uint8_t**>(page + 0x310);
    return g_on.load() && g_flow_ready.load() && behavior && !*reinterpret_cast<void**>(page + 0x2A0) && behavior[0x78];
}

void release_value(void* v) {
    if (v && InterlockedDecrement(reinterpret_cast<volatile LONG*>(static_cast<uint8_t*>(v) + 0x10)) == 0) fn<void (*)(void*)>(kRelease)(v);
}

void* property(void* object, void* which) {
    void* value = nullptr;
    if (which) fn<void** (*)(void*, void**, void*)>(kProperty)(object, &value, which);
    return value;
}

// The help bar keeps its XAML's buttons with their labels cleared, so a button there isn't one that shows.
bool prompt_shown(void* bar) {
    void* button = fn<void* (*)(void*, int)>(kHelpButton)(bar, kViewSlot);
    if (!button) return false;
    void* attached       = property(button, *reinterpret_cast<void**>(g_game + kAttachedProperty));
    const bool from_xaml = attached && static_cast<uint8_t*>(attached)[0x28];
    release_value(attached);
    void* which = from_xaml ? fn<void* (*)(int)>(kKeyProperty)(kViewSlot) : *reinterpret_cast<void**>(g_game + kLabelProperty);
    void* label = property(from_xaml ? bar : button, which);
    const wchar_t* text = label ? *reinterpret_cast<const wchar_t**>(static_cast<uint8_t*>(label) + 0x28) : nullptr;
    const bool shown    = text && *text;
    release_value(label);
    return shown;
}

void add_prompt(void* page) {
    void* bar = fn<void* (*)(void*)>(kHelpBar)(page);
    if (!bar || prompt_shown(bar)) return;
    void *localized = nullptr, *label = nullptr;
    fn<void** (*)(void**, const char*, unsigned)>(kLocalized)(&localized, "HelpButtons", kTakePhoto);
    if (!localized) return;
    auto** vt           = *reinterpret_cast<void***>(localized);
    const wchar_t* text = reinterpret_cast<const wchar_t* (*)(void*)>(vt[7])(localized);
    if (text && *text) fn<void** (*)(void**, const wchar_t*)>(kMakeString)(&label, text);
    reinterpret_cast<void (*)(void*)>(vt[3])(localized);
    if (label) fn<void (*)(void*, int, void**)>(kSetLabel)(bar, kViewSlot, &label);   // takes the label
}

// The current player's pad: its buttons, or false with none.
bool pad(void** controller, uint16_t* buttons) {
    *controller = nullptr;
    *buttons    = 0;
    uint8_t* all = *reinterpret_cast<uint8_t**>(g_game + kInputs);
    if (!all || *reinterpret_cast<void**>(all) != g_game + kInputsVtable) return false;
    uint8_t* input = *reinterpret_cast<uint8_t**>(all + kCurrentInput);
    if (!input || input[4] != 1) return false;
    *controller = input;
    *buttons    = *reinterpret_cast<uint16_t*>(input + 0xC0);
    return true;
}

struct Held {
    void *page, *controller;
    bool down;
};
Held g_held[kNumPages];

void enter_photo(void* page) {
    g_requested = 1;
    const GameString event{"_fh2_photo", 10, 15};
    fn<void (*)(void*, const GameString*)>(kFireEvent)(page, &event);
    logf("garage photo: Photo Mode");
}

// View pressed (not held from before) on the same page, with the same pad. (Not only in the game's window, as Extra
// Options': NoPause feeds the pad to the game while it's in the background.)
void read_view(int i, void* page, bool first) {
    void* controller = nullptr;
    uint16_t buttons = 0;
    const bool have  = pad(&controller, &buttons);
    const bool down  = !have || (buttons & kView);
    const Held was   = g_held[i];
    g_held[i]        = {page, controller, down};
    if (first || !down || was.down) return;
    if (!have || was.page != page || was.controller != controller) {
        logf("garage photo: View on %s, but the pad isn't readable (have %d, same page %d, same pad %d)", kPages[i].name, have, was.page == page,
             was.controller == controller);
        return;
    }
    if (can_take_photo(static_cast<uint8_t*>(page))) enter_photo(page);
    else logf("garage photo: View on %s, but the page can't take Photo Mode now", kPages[i].name);
}

using PageFn = void (*)(void* page);
PageFn g_init[kNumPages], g_update[kNumPages];

template <int I> void on_init(void* page) {
    g_requested = 0;
    g_init[I](page);
    __try {
        read_view(I, page, true);
        if (g_on.load() && g_flow_ready.load()) add_prompt(page);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}
template <int I> void on_update(void* page) {
    g_update[I](page);
    __try {
        if (can_take_photo(static_cast<uint8_t*>(page))) add_prompt(page);
        read_view(I, page, false);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}
constexpr PageFn kOnInit[]   = {&on_init<0>, &on_init<1>, &on_init<2>, &on_init<3>};
constexpr PageFn kOnUpdate[] = {&on_update<0>, &on_update<1>, &on_update<2>, &on_update<3>};
static_assert(sizeof kOnInit / sizeof kOnInit[0] == kNumPages);

// ---- Photo Mode ----
uint8_t* current_camera() {
    uint8_t* cameras = *reinterpret_cast<uint8_t**>(g_game + kCameras);
    return cameras ? *reinterpret_cast<uint8_t**>(cameras + 8) : nullptr;
}

using SceneFn = void* (*)(void* scene, void* a, void* b, void* c);
SceneFn g_scene_start = nullptr, g_scene_end = nullptr;
void* on_scene_start(void* scene, void* a, void* b, void* c) {
    const int requested = g_requested.exchange(0);
    if (g_photo_page == scene) {
        g_active     = false;
        g_photo_page = nullptr;
    }
    void* r = g_scene_start(scene, a, b, c);
    if (requested) {
        __try {
            uint8_t* camera = current_camera();
            if (camera && *reinterpret_cast<void**>(camera) == g_game + kCarTargetCamera) {
                static_cast<uint8_t*>(scene)[0x11C9] = 1;   // the showroom's Photo Mode
                g_photo_page = scene;
                g_active     = true;
            } else {
                logf("garage photo: the garage's camera isn't the one in use; Photo Mode as in free roam");
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
    return r;
}
void* on_scene_end(void* scene, void* a, void* b, void* c) {
    if (g_photo_page == scene) {
        g_active     = false;
        g_photo_page = nullptr;
    }
    return g_scene_end(scene, a, b, c);
}

// Photo Mode starts from the orbit camera in use, the garage's, not the world's.
using SourceFn = void* (*)(void* cameras, void** out);
SourceFn g_source = nullptr;
void* on_source(void* cameras, void** out) {
    uint8_t* camera = current_camera();
    if (camera && *reinterpret_cast<void**>(camera) == g_game + kCarTargetCamera)
        return fn<SourceFn>(kOrbitSource)(cameras, out);
    return g_source(cameras, out);
}

using CameraUpdateFn = void (*)(void* camera, float elapsed);
CameraUpdateFn g_camera_update = nullptr;
void on_camera_update(void* camera, float elapsed) {
    void* previous = g_updating;
    if (current_camera() == camera) {
        auto* c  = static_cast<uint8_t*>(camera);
        c[0x89]  = c[0x88];
        g_updating = camera;
    }
    g_camera_update(camera, elapsed);
    g_updating = previous;
}

// The sticks, read as the menu's input allows: a copy of the pad with the camera's own input permission.
void read_camera_input(uint8_t* inner) {
    void* controller = nullptr;
    uint16_t buttons = 0;
    if (!pad(&controller, &buttons) || *reinterpret_cast<void**>(inner + 0x10) != controller) return;
    alignas(16) unsigned char snapshot[0xD0];
    struct Contexts {
        void *proxy, **blocks;
        std::size_t capacity, start, count;
    };
    auto* contexts        = reinterpret_cast<Contexts*>(snapshot + 0x38);
    unsigned permissions[2] = {0, 1u << (inner[0x22D] ? 2 : 1)};
    void* block = permissions;
    void* owner = contexts;
    std::memcpy(snapshot, controller, sizeof snapshot);
    contexts->proxy    = &owner;
    contexts->blocks   = &block;
    contexts->capacity = 1;
    contexts->start    = 0;
    contexts->count    = 1;
    *reinterpret_cast<void**>(inner + 0x10) = snapshot;
    fn<void (*)(void*)>(kReadCameraInput)(inner);
    *reinterpret_cast<void**>(inner + 0x10) = controller;
    inner[0x112] = 1;
}

using IntegrateFn = void (*)(void* inner, float elapsed, unsigned char mode, unsigned char flags);
IntegrateFn g_integrate = nullptr;
void on_integrate(void* inner, float elapsed, unsigned char mode, unsigned char flags) {
    uint8_t* camera = current_camera();
    if (g_active.load() && camera && *reinterpret_cast<void**>(camera) == g_game + kPhotoCamera &&
        *reinterpret_cast<void**>(camera + 0x60) == inner) {
        // the preview camera is also updated outside Photo Mode's tick: only there
        if (g_updating != camera || !camera[0x88]) return;
        auto* in = static_cast<uint8_t*>(inner);
        *reinterpret_cast<float*>(in + 0x230) = *reinterpret_cast<float*>(g_game + kStickRate);
        __try {
            read_camera_input(in);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
    g_integrate(inner, elapsed, mode, flags);
}

// Photo Mode's integration already keeps the pitch within +/-85 degrees; the orbit's clamp after it mustn't undo it.
using PitchFn = void (*)(void* inner, float pitch);
PitchFn g_pitch = nullptr;
void on_pitch(void* inner, float pitch) {
    auto* camera = static_cast<uint8_t*>(g_updating);
    if (camera && g_active.load() && *reinterpret_cast<void**>(camera + 0x78) == inner) return;
    g_pitch(inner, pitch);
}

// The world's collision and height pass: the garage has no world for it (it reads the camera's +0xA0, unset there).
using RestrictFn = void (*)(void* camera);
RestrictFn g_restrict = nullptr;
void on_restrict(void* camera) {
    if (camera == g_updating && g_active.load()) return;
    g_restrict(camera);
}

// ---- the renderer's world effects, skipped for the main view ----
using EffectsFn = void (*)(void* renderer, void* effects, unsigned view);
EffectsFn g_effects[9];
template <int I> void on_effects(void* renderer, void* effects, unsigned view) {
    if (view == 0 && g_active.load()) {
        if (I < 3) fn<void (*)(void*)>(kCameraEffectsFree)(effects);          // the by-value argument's own
        else if (I < 6) fn<void (*)(void*)>(kDynamicEffectsFree)(effects);
        else if (void* p = *static_cast<void**>(effects)) reinterpret_cast<void (*)(void*)>((*static_cast<void***>(p))[3])(p);
        return;
    }
    g_effects[I](renderer, effects, view);
}
constexpr EffectsFn kOnEffects[] = {&on_effects<0>, &on_effects<1>, &on_effects<2>, &on_effects<3>, &on_effects<4>,
                                    &on_effects<5>, &on_effects<6>, &on_effects<7>, &on_effects<8>};

void init() {
    g_on = add_switch("GaragePhoto", "On", "Photo Mode in the garage (View)",
                      "In the garage (a car you've picked, its car view) and the paint screen, View takes Photo Mode with the car where it is. B comes back.",
                      true, [](bool on) { g_on = on; });
}

bool slot_is(uintptr_t slot, uintptr_t expect) {
    if (*reinterpret_cast<void**>(g_game + slot) == g_game + expect) return true;
    logf("garage photo: the game's code at game+0x%llX isn't the 27 Jul 2015 exe's; it's off", static_cast<unsigned long long>(slot));
    return false;
}

bool call_is(uintptr_t at, uintptr_t target) {
    if (calls(at, target)) return true;
    logf("garage photo: the call at game+0x%llX isn't the 27 Jul 2015 exe's; it's off", static_cast<unsigned long long>(at));
    return false;
}

bool start() {
    // (PhotoModeScene's start and end aren't checked: photo_mode.cpp hooks them too; the platform checks them.)
    bool ok = slot_is(kCameraUpdateSlot, kCameraUpdate) && slot_is(kIntegrateSlot, kIntegrate) &&
              slot_is(kPitchSlot, kPitch) && call_is(kSourceCall, 0xDC4440) && call_is(kRestrictCall, kRestrict);
    for (const Page& p : kPages) ok = ok && slot_is(p.init_slot, p.init) && slot_is(p.update_slot, p.update);
    const uintptr_t effects[] = {kCameraEffects, kDynamicEffects, kTrackEffects};
    for (int i = 0; i < 9 && ok; ++i) ok = slot_is(kRenderVtables[i % 3] + 0xD0 + 8 * (i / 3), effects[i / 3]);
    if (!ok) return false;

    FH2Hook* hooks[64];
    int n    = 0;
    auto add = [&](FH2Hook* h) { hooks[n++] = h; return h != nullptr; };
    auto ptr = [&](const char* name, uintptr_t slot, void* detour, void* original) {
        return add(g_api->hook_pointer(g_mod, name, reinterpret_cast<void**>(g_game + slot), detour, static_cast<void**>(original)));
    };
    ok = ptr("Photo Mode's start (the garage's camera)", kSceneStartSlot, reinterpret_cast<void*>(&on_scene_start), &g_scene_start) &&
         ptr("Photo Mode's end (the garage's camera)", kSceneEndSlot, reinterpret_cast<void*>(&on_scene_end), &g_scene_end) &&
         ptr("the garage's photo camera update", kCameraUpdateSlot, reinterpret_cast<void*>(&on_camera_update), &g_camera_update) &&
         ptr("the garage's photo camera sticks", kIntegrateSlot, reinterpret_cast<void*>(&on_integrate), &g_integrate) &&
         ptr("the garage's photo camera pitch", kPitchSlot, reinterpret_cast<void*>(&on_pitch), &g_pitch) &&
         add(g_api->hook_call(g_mod, "Photo Mode's source camera (the garage's)", g_game + kSourceCall, reinterpret_cast<void*>(&on_source),
                              reinterpret_cast<void**>(&g_source))) &&
         add(g_api->hook_call(g_mod, "the garage's photo camera bounds", g_game + kRestrictCall, reinterpret_cast<void*>(&on_restrict),
                              reinterpret_cast<void**>(&g_restrict)));
    for (int i = 0; i < kNumPages && ok; ++i) {
        const std::string init = std::string(kPages[i].name) + "'s set-up (Photo Mode on View)";
        const std::string upd  = std::string(kPages[i].name) + "'s update (Photo Mode on View)";
        ok = ptr(init.c_str(), kPages[i].init_slot, reinterpret_cast<void*>(kOnInit[i]), &g_init[i]) &&
             ptr(upd.c_str(), kPages[i].update_slot, reinterpret_cast<void*>(kOnUpdate[i]), &g_update[i]);
    }
    for (int i = 0; i < 9 && ok; ++i)
        ok = ptr("the renderer's world effects (the garage's Photo Mode)", kRenderVtables[i % 3] + 0xD0 + 8 * (i / 3),
                 reinterpret_cast<void*>(kOnEffects[i]), &g_effects[i]);
    if (!ok) return false;
    for (int i = 0; i < n; ++i)   // each its own: null would switch on the other features' hooks that are off
        if (!g_api->enable_hooks(g_mod, hooks[i])) return false;
    return true;
}

// ui_screens.xml is read a few seconds after the game's code is up: its hook goes in first, before the other
// features' hundreds, or the game has read it already.
bool start_flow() {
    if (!slot_is(kXmlParseSlot, kXmlParse)) return false;
    FH2Hook* h = g_api->hook_pointer(g_mod, "ui_screens.xml's parse (the garage's Photo Mode)", reinterpret_cast<void**>(g_game + kXmlParseSlot),
                                     reinterpret_cast<void*>(&on_parse), reinterpret_cast<void**>(&g_parse));
    return h && g_api->enable_hooks(g_mod, h);
}

} // namespace

const Feature kGaragePhotoFlow = {"garage photo's flow", nullptr, start_flow};
const Feature kGaragePhoto     = {"garage photo", init, start};

} // namespace ffeo
