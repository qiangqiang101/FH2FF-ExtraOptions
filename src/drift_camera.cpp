// Drift camera: in a slide the camera looks where the car is going rather than where its nose points, as in Forza
// Horizon 4 and later; Extra Options' (fh2/drift_camera.c, docs/DRIFT_CAMERA_NOTES.md) for FH2, with Fast & Furious's
// addresses. The same code runs in both games:
//  - The chase cameras (CCamFollow 0x2EC0690, CCamFollowLow 0x2EC0900, CCamFollowHigh 0x2EC0B70) turn with a heading
//    spring, game+0x105C390(camera, dt, reset), called from their update at game+0x106243D. That call is hooked: in a
//    slide the spring runs on a copy of the camera's frame with its settings (CameraSettings.ini's, [camera+0x180]
//    [8..11]) retuned by how much the car slides, and its yaw (+0x1C0, +0x1C4) is written back.
//  - Inside the spring, its heading comes from atan2f(-axis.z, -axis.x) (the call at game+0x105C439): hooked to give
//    the car's heading turned towards its momentum, by how much it slides.
//  - The driver's view (CCamDriver's update, vtable slot +0x20, game+0x1062150) is hooked: after the game's update,
//    its look direction (+0x1C0) is turned by an offset that follows the slide through the same spring, and the view
//    marked to be made again (+0x21A).
// How much it slides: the car body's (target +0x4BE8; CCarDynamics, vtable 0x2EFCED8) lateral slip on the grounded
// wheels, its slot +0x1D8 (game+0x12ECD30) and wheel contact slot +0x4F8 (game+0x130F0E0; +0x4E0 in FH2, as F&F's
// CCarDynamics has 3 more virtual functions before it), and the car's velocity against its heading (the target's
// +0x10, game+0xF8AAD0, and +0x20, game+0xF88650).
//
// Extra Options has the camera reach its callback through stubs in padding between FH2's functions; Fast & Furious has
// none there, so the camera (or frame) the spring is given is kept per thread by the two hooks that call the spring,
// and the atan2f hook reads it.
//
// FFExtraOptions.ini [DriftCamera]: Mode=1 (0 on, 1 driver's view only, 2 off); ChaseSensitivity=35, ChaseSpeed=70,
// ChaseRange=80, DriverSensitivity=70, DriverSpeed=55, DriverRange=65 (0 to 100).
#include "features.h"

#include <atomic>
#include <cmath>

namespace ffeo {
namespace {

enum View { kUnknown, kChase, kChaseNear, kChaseFar, kDriver, kHood, kBumper };
constexpr uintptr_t kVtables[] = {0x2EC0690, 0x2EC0900, 0x2EC0B70, 0x2EC0410, 0x2EC0198, 0x2EB8690};
constexpr uintptr_t kPredictedTarget = 0x2EC1830, kCarTarget = 0x2C9CCD8, kPlayerCarTarget = 0x2EB3618;
constexpr uintptr_t kCarVelocity = 0xF8AAD0, kCarAxis = 0xF88650;
constexpr uintptr_t kWheelSlip = 0x12ECD30, kWheelContact = 0x130F0E0;
constexpr uintptr_t kWheelSlipSlot = 0x1D8, kWheelContactSlot = 0x4F8;
constexpr uintptr_t kBody = 0x4BE8, kSpring = 0x180, kHeading = 0x1C0, kViewDirty = 0x21A;
constexpr uintptr_t kAtan2Call = 0x105C439, kAtan2 = 0xF3E062;    // call [MSVCR110!atan2f]'s thunk
constexpr uintptr_t kSpringCall = 0x106243D, kHeadingSpring = 0x105C390;
constexpr uintptr_t kMountedUpdate = 0x1062150, kSinCos = 0x1277ED0;
constexpr unsigned char kSpringStart[] = {0xC5, 0xFA, 0x11, 0x4C, 0x24, 0x10, 0x55, 0x56, 0x48, 0x81, 0xEC, 0xE8};

using Atan2Fn        = float (*)(float y, float x);
using CameraUpdateFn = void (*)(void* camera, float dt, unsigned char reset);
using VectorFn       = void* (*)(void* target, float* out);
using AxisFn         = void* (*)(void* target, float* out, int axis);
using SlipFn         = float (*)(void* body, int wheel);
using ContactFn      = void* (*)(void* body, int wheel);
using SinCosFn       = void (*)(float angle, float* sine, float* cosine);

Atan2Fn g_atan2             = nullptr;   // the hooked call's own target (or the next hook's)
CameraUpdateFn g_spring     = nullptr;   // the heading spring, as the chase update's call reaches it
CameraUpdateFn g_mounted    = nullptr;   // the driver view's update slot's own
thread_local void* t_frame  = nullptr;   // the camera (or our frame) the spring is running for

// The settings.
enum Mode { kOn, kDriverOnly, kOff };
std::atomic<int> g_mode{kDriverOnly};
enum Value { kChaseSensitivity, kChaseSpeed, kChaseRange, kDriverSensitivity, kDriverSpeed, kDriverRange, kValues };
std::atomic<int> g_values[kValues];
constexpr int kDefaults[kValues] = {35, 70, 80, 70, 55, 65};

bool view_on(View v) {
    const int m = g_mode.load();
    return (m == kOn && v >= kChase && v <= kDriver) || (m == kDriverOnly && v == kDriver);
}
float look_speed(View v) {
    const int s = g_values[v >= kDriver ? kDriverSpeed : kChaseSpeed].load();
    if (v >= kDriver) return 2 + s * 0.1f;
    return s <= 50 ? 0.25f + s * 0.015f : 1.0f + (s - 50) * 0.06f;
}
float sensitivity(View v) {
    const int s = g_values[v >= kDriver ? kDriverSensitivity : kChaseSensitivity].load();
    return v >= kDriver ? s * s / 10000.0f : s / 50.0f;
}
float clamp_angle(View v, float angle) {
    const float range = g_values[v >= kDriver ? kDriverRange : kChaseRange].load() * (v >= kDriver ? 0.7853981633974483f : 2.09439510239f) / 100;
    return angle < -range ? -range : angle > range ? range : angle;
}
float drift_angle(View v, float angle) {
    angle *= sensitivity(v);
    if (v >= kDriver) {
        const float range = clamp_angle(v, 1);
        float magnitude   = std::fabs(angle);
        const float start = range * 0.75f, shoulder = range * 0.25f;
        if (shoulder > 0 && magnitude > start) {
            const float excess = magnitude - start;
            magnitude          = start + shoulder * excess / (shoulder + excess);
            return angle < 0 ? -magnitude : magnitude;
        }
    }
    return clamp_angle(v, angle);
}

// A frame the spring can run on: the camera's vtable and target, the spring settings' pointer and its yaw.
struct HeadingFrame {
    void *vtable, *target;
    unsigned char unused[0x170];
    float* spring;
    unsigned char unused_after_spring[0x38];
    float yaw, yaw_speed;
};
static_assert(offsetof(HeadingFrame, spring) == kSpring, "the spring settings' place");
static_assert(offsetof(HeadingFrame, yaw) == kHeading, "the yaw's place");

struct DriftOffset {
    void *camera, *target;
    float angle, angular_speed, body_heading, slide;
};
DriftOffset g_mounted_offset{};
void* g_chase_cameras[3]  = {};
float g_chase_slide[3]    = {};
std::atomic<bool> g_reset{false};   // the settings changed: start over

template <class T> T at(const void* p, uintptr_t offset) { return *reinterpret_cast<const T*>(static_cast<const uint8_t*>(p) + offset); }

View view_of(const void* camera) {
    const auto vt = reinterpret_cast<uintptr_t>(at<void*>(camera, 0)) - reinterpret_cast<uintptr_t>(g_game);
    for (int i = 0; i < 6; ++i)
        if (vt == kVtables[i]) return static_cast<View>(i + 1);
    return kUnknown;
}

bool finite3(const float* v) { return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]); }

// The car body the camera follows, its velocity and (if asked) its heading axis; null if it isn't a car as known.
void* car_body(void* camera, float velocity[4], float axis[4]) {
    void* target = at<void*>(camera, 8);
    for (int depth = 0; depth < 3 && target; ++depth) {
        uint8_t* vt = at<uint8_t*>(target, 0);
        if (vt == g_game + kPredictedTarget) {
            target = at<void*>(target, 8);
            continue;
        }
        void* body = (vt == g_game + kCarTarget || vt == g_game + kPlayerCarTarget) ? at<void*>(target, kBody) : nullptr;
        if (!body || at<uint8_t*>(vt, 0x10) != g_game + kCarVelocity) return nullptr;
        reinterpret_cast<VectorFn>(g_game + kCarVelocity)(target, velocity);
        if (!finite3(velocity)) return nullptr;
        if (axis) {
            if (at<uint8_t*>(vt, 0x20) != g_game + kCarAxis) return nullptr;
            reinterpret_cast<AxisFn>(g_game + kCarAxis)(target, axis, 2);
            if (!finite3(axis)) return nullptr;
        }
        return body;
    }
    return nullptr;
}

// How much the car slides, 0 to 1, from its grounded wheels' lateral slip.
float slide_weight(void* body) {
    if (!body) return 0;
    uint8_t* vt = at<uint8_t*>(body, 0);
    if (at<uint8_t*>(vt, kWheelSlipSlot) != g_game + kWheelSlip || at<uint8_t*>(vt, kWheelContactSlot) != g_game + kWheelContact) return 0;
    const auto slip_of = reinterpret_cast<SlipFn>(g_game + kWheelSlip);
    const auto contact = reinterpret_cast<ContactFn>(g_game + kWheelContact);
    float slip        = 0;
    unsigned contacts = 0;
    for (int axle = 0; axle < 2; ++axle) {
        float total       = 0;
        unsigned grounded = 0;
        for (int wheel = axle * 2; wheel < axle * 2 + 2; ++wheel) {
            if (!contact(body, wheel)) continue;
            const float lateral = slip_of(body, wheel);
            if (!std::isfinite(lateral)) return 0;
            total += std::fabs(lateral);
            ++grounded, ++contacts;
        }
        if (grounded && total / grounded > slip) slip = total / grounded;
    }
    if (!contacts) return 1;   // in the air: keep following its momentum
    if (slip <= 1) return 0;   // within the tyres' grip
    if (slip >= 1.35f) return 1;
    const float blend = (slip - 1) / 0.35f;
    return blend * blend * (3 - 2 * blend);
}

float heading_difference(float heading, float reference) {
    float d = heading - reference;
    if (d > 3.141592653589793f) d -= 6.283185307179586f;
    else if (d < -3.141592653589793f) d += 6.283185307179586f;
    return d;
}

float momentum_weight(float body_z, float body_x, const float velocity[4], float direction[2]) {
    const float speed2 = velocity[0] * velocity[0] + velocity[2] * velocity[2];
    const float body2  = body_x * body_x + body_z * body_z;
    if (!(speed2 > 4 && speed2 < 1000000 && body2 > 0.5f && body2 < 1.5f)) return 0;
    const float inverse = 1 / std::sqrt(speed2);
    const float x = -velocity[0] * inverse, z = -velocity[2] * inverse;
    const float alignment = x * body_x + z * body_z;
    if (alignment <= -0.5f) return 0;
    float blend = speed2 >= 16 ? 1 : (speed2 - 4) / 12;
    blend       = blend * blend * (3 - 2 * blend);
    if (alignment < 0) blend *= (alignment + 0.5f) * 2;
    direction[0] = x, direction[1] = z;
    return blend;
}

// The spring's heading for `frame`: the car's, turned towards its momentum in a slide (chase); for the driver's
// frame, the offset alone.
float momentum_heading(float body_z, float body_x, void* frame) {
    alignas(16) float velocity[4] = {};
    const View v               = view_of(frame);
    const float body_heading   = g_atan2(body_z, body_x);
    const float fallback       = v >= kDriver ? 0 : body_heading;
    void* body                 = nullptr;
    if (!std::isfinite(body_x) || !std::isfinite(body_z) || !v || !view_on(v) || !(body = car_body(frame, velocity, nullptr))) return fallback;
    float direction[2];
    const float blend = slide_weight(body) * momentum_weight(body_z, body_x, velocity, direction);
    if (!blend) return fallback;
    const float heading = g_atan2(body_z + (direction[1] - body_z) * blend, body_x + (direction[0] - body_x) * blend);
    const float offset  = drift_angle(v, heading_difference(heading, body_heading));
    return v >= kDriver ? offset : body_heading + offset;
}

float on_atan2(float y, float x) {
    void* frame = t_frame;
    if (!frame) return g_atan2(y, x);
    __try {
        return momentum_heading(y, x, frame);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return g_atan2(y, x);
    }
}

struct Tuning {
    float stiffness, damping;
};
Tuning spring_tuning(View v) {
    const float speed = look_speed(v);
    if (v >= kDriver) return {speed * speed / 4.5f, 2 * speed / 4.4f};
    return {0.55f * speed, 0.5f * std::sqrt(speed)};
}
void tune(float spring[12], float slide, const Tuning& t) {
    spring[8] *= 1 + (t.stiffness - 1) * slide;
    spring[9] *= 1 + (t.damping - 1) * slide;
    spring[10] *= 1 - slide;
}
float recover_slide(float previous, float slide, float dt) {
    if (slide < previous && dt > 0 && dt < 0.25f) {
        const float decay = dt * 4 / (1 + dt * 4);
        slide             = previous + (slide - previous) * decay;
        if (slide < 0.0001f) slide = 0;
    }
    return slide;
}

void run_spring(void* frame, float dt, unsigned char reset) {
    void* was = t_frame;
    t_frame   = frame;
    g_spring(frame, dt, reset);
    t_frame = was;
}

void forget() {
    g_mounted_offset = {};
    for (int i = 0; i < 3; ++i) g_chase_cameras[i] = nullptr, g_chase_slide[i] = 0;
}

// The chase cameras' heading spring, with its settings retuned in a slide. False: run the game's as it is.
bool chase_spring(void* camera, float dt, unsigned char reset) {
    if (g_reset.exchange(false)) forget();
    const View v = view_of(camera);
    alignas(16) float velocity[4];
    float slide = view_on(v) ? slide_weight(car_body(camera, velocity, nullptr)) : 0;
    if (v && v <= kChaseFar && std::isfinite(dt) && dt > 0 && dt < 0.25f) {
        const int i = v - kChase;
        if (g_chase_cameras[i] != camera || reset) g_chase_cameras[i] = camera, g_chase_slide[i] = slide;
        slide            = recover_slide(g_chase_slide[i], slide, dt);
        g_chase_slide[i] = slide;
    }
    const float* settings = v && v <= kChaseFar ? at<float*>(camera, kSpring) : nullptr;
    if (!slide || !settings || !std::isfinite(dt)) return false;
    float spring[12];
    std::memcpy(spring, settings, sizeof spring);
    if (!std::isfinite(spring[8]) || !std::isfinite(spring[9]) || !std::isfinite(spring[11])) return false;
    HeadingFrame frame;
    frame.vtable    = at<void*>(camera, 0);
    frame.target    = at<void*>(camera, 8);
    frame.yaw       = at<float>(camera, kHeading);
    frame.yaw_speed = at<float>(camera, kHeading + 4);
    tune(spring, slide, spring_tuning(v));
    frame.spring = spring;
    run_spring(&frame, dt, reset);
    auto* out = reinterpret_cast<float*>(static_cast<uint8_t*>(camera) + kHeading);
    out[0] = frame.yaw, out[1] = frame.yaw_speed;
    return true;
}

bool chase_spring_guarded(void* camera, float dt, unsigned char reset) {
    __try {
        return chase_spring(camera, dt, reset);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void on_chase_spring(void* camera, float dt, unsigned char reset) {
    if (!chase_spring_guarded(camera, dt, reset)) run_spring(camera, dt, reset);
}

// The driver's view: its look direction turned by the slide's offset, after the game's update.
void driver_offset(void* camera, float dt) {
    if (view_of(camera) != kDriver) return;
    DriftOffset* state = &g_mounted_offset;
    alignas(16) float forward[4], velocity[4], axis[4];
    void* body = car_body(camera, velocity, axis);
    float direction[2];
    const float slide = body && view_on(kDriver) ? slide_weight(body) * momentum_weight(-axis[2], -axis[0], velocity, direction) : 0;
    void* target      = at<void*>(camera, 8);
    if (!std::isfinite(dt) || dt < 0 || dt >= 0.25f || !body) {
        *state = {};
        return;
    }
    std::memcpy(forward, static_cast<uint8_t*>(camera) + kHeading, sizeof forward);
    if (!finite3(forward)) return;
    if (!slide && (!state->camera || (std::fabs(state->angle) < 0.00001f && std::fabs(state->angular_speed) < 0.0001f))) {
        *state = {};
        return;
    }
    const float body_heading = g_atan2(-axis[2], -axis[0]);
    if (state->camera != camera || state->target != target) {
        *state = {camera, target, 0, 0, body_heading, slide};
        return;
    }
    state->slide = recover_slide(state->slide, slide, dt);
    if (view_on(kDriver) && clamp_angle(kDriver, 1) > 0) {
        const float correction = heading_difference(body_heading, state->body_heading) * state->slide * sensitivity(kDriver);
        state->angle           = heading_difference(state->angle - correction, 0);
    }
    state->body_heading = body_heading;
    float spring[12]    = {0, 0, 0, 0, 0, 0, 0, 0, 4.5f, 4.4f, 0.67f, 2};
    tune(spring, 1, spring_tuning(kDriver));
    HeadingFrame frame;
    frame.vtable    = g_game + kVtables[kDriver - 1];
    frame.target    = target;
    frame.spring    = spring;
    frame.yaw       = state->angle;
    frame.yaw_speed = state->angular_speed;
    run_spring(&frame, dt, 0);   // the offset smoothed as the body turns
    if (!std::isfinite(frame.yaw) || !std::isfinite(frame.yaw_speed)) {
        *state = {};
        return;
    }
    state->angle = clamp_angle(kDriver, frame.yaw);
    if ((frame.yaw - state->angle) * frame.yaw_speed > 0) frame.yaw_speed = 0;
    state->angular_speed = frame.yaw_speed;
    float sine, cosine;
    reinterpret_cast<SinCosFn>(g_game + kSinCos)(-state->angle, &sine, &cosine);
    const float x = forward[0], z = forward[2];
    forward[0]    = cosine * x + sine * z;
    forward[2]    = cosine * z - sine * x;
    std::memcpy(static_cast<uint8_t*>(camera) + kHeading, forward, sizeof forward);
    static_cast<uint8_t*>(camera)[kViewDirty] = 1;
}

void on_mounted_update(void* camera, float dt, unsigned char reset) {
    g_mounted(camera, dt, reset);
    if (g_mode.load() == kOff) return;
    __try {
        driver_offset(camera, dt);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_mounted_offset = {};
    }
}

constexpr const char* kModes[] = {"On", "Driver's view only", "Off"};
constexpr const char* kKeys[kValues]   = {"ChaseSensitivity", "ChaseSpeed", "ChaseRange", "DriverSensitivity", "DriverSpeed", "DriverRange"};
constexpr const char* kLabels[kValues] = {"Drift camera: chase sensitivity", "Drift camera: chase look speed", "Drift camera: chase range",
                                          "Drift camera: driver sensitivity", "Drift camera: driver look speed", "Drift camera: driver range"};
constexpr const char* kDescriptions[kValues] = {
    "How far the chase cameras turn towards where the car's going, for how much it slides.",
    "How quickly the chase cameras turn.",
    "How far the chase cameras can turn: up to 120 degrees.",
    "How far the driver's view turns towards where the car's going, for how much it slides.",
    "How quickly the driver's view turns.",
    "How far the driver's view can turn: up to 45 degrees."};
template <int I> void value_changed(float v) {
    g_values[I] = static_cast<int>(v + 0.5f);
    g_reset     = true;
}
constexpr SliderFn kChanged[kValues] = {value_changed<0>, value_changed<1>, value_changed<2>, value_changed<3>, value_changed<4>, value_changed<5>};

void init() {
    g_mode = add_choice("DriftCamera", "Mode", "Drift camera",
                        "In a slide the camera looks where the car is going. On: the chase cameras and the driver's view.",
                        kModes, 3, kDriverOnly, [](int i) {
                            g_mode  = i;
                            g_reset = true;
                        });
    for (int i = 0; i < kValues; ++i)
        g_values[i] = static_cast<int>(add_slider("DriftCamera", kKeys[i], kLabels[i], kDescriptions[i], 0, 100, 1, 0, static_cast<float>(kDefaults[i]), kChanged[i]) + 0.5f);
}

bool start() {
    void** driver_slot = reinterpret_cast<void**>(g_game + kVtables[kDriver - 1] + 0x20);
    if (!calls(kAtan2Call, kAtan2) || !calls(kSpringCall, kHeadingSpring) || !code_is(kHeadingSpring, kSpringStart, sizeof kSpringStart) ||
        *driver_slot != g_game + kMountedUpdate) {
        logf("drift camera: the cameras' code isn't the 27 Jul 2015 exe's; the cameras stay the game's");
        return false;
    }
    FH2Hook* a = g_api->hook_call(g_mod, "the chase cameras' heading (atan2f)", g_game + kAtan2Call, reinterpret_cast<void*>(&on_atan2),
                                  reinterpret_cast<void**>(&g_atan2));
    FH2Hook* b = a ? g_api->hook_call(g_mod, "the chase cameras' heading spring", g_game + kSpringCall, reinterpret_cast<void*>(&on_chase_spring),
                                      reinterpret_cast<void**>(&g_spring))
                   : nullptr;
    FH2Hook* c = b ? g_api->hook_pointer(g_mod, "the driver's view's update", driver_slot, reinterpret_cast<void*>(&on_mounted_update),
                                         reinterpret_cast<void**>(&g_mounted))
                   : nullptr;
    if (!c) return false;
    // the spring and the atan2f first, so the driver's view never runs ours without them
    return g_api->enable_hooks(g_mod, a) && g_api->enable_hooks(g_mod, b) && g_api->enable_hooks(g_mod, c);
}

} // namespace

const Feature kDriftCamera = {"drift camera", init, start};

} // namespace ffeo
