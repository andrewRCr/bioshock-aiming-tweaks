// SPDX-License-Identifier: MIT

// zoom_hold.cpp: a zoom held on a button where the game only toggles it: command runner and per-frame tick

#include "features/zoom_hold.h"

#include <windows.h>

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include "arc-modkit/log.h"
#include "arc-modkit/mem.h"

namespace {

using StaticClass = const void *(__cdecl *)();
using FindObject = const void *(__cdecl *)(const void *cls, const void *outer, const wchar_t *name, int exact);
using FindField = const void *(__fastcall *)(const void *cls, const wchar_t *name);
using ChildOf = int(__fastcall *)(const void *cls, void *edx, const void *parent);
using Exec = int(__fastcall *)(void *self, void *edx, const wchar_t *cmd, void *ar);
using Runner = void(__fastcall *)(void *self, void *edx, const wchar_t *cmd, void *ar);
using Tick = uint32_t(__fastcall *)(void *self, void *edx, uint32_t a1, uint32_t a2);

const void *const kAnyPackage = (const void *)(uintptr_t)-1;

void *g_runner_orig;
void *g_tick_orig;
ZoomCode g_code;
ZoomFields g_fields;
HoldState g_state;
bool g_used, g_intercept_cycle, g_looked_up, g_ready, g_in_exec;
void *g_input;
bool g_held;
bool g_engaged;
bool g_gave_up_logged;
uint32_t g_pressed_at;
uint32_t g_hold_events;
uint32_t g_last_hold_at;
uint32_t g_hold_gap;
uint32_t g_frames_unheld;
uint32_t g_polls;
DWORD g_thread;
bool g_thread_logged;
unsigned g_logged_presses;

constexpr unsigned kLoggedPresses = 200;

const char *phase_name(ZoomPhase p) {
    switch (p) {
    case ZoomPhase::unzoomed: return "unzoomed";
    case ZoomPhase::zooming_in: return "zooming in";
    case ZoomPhase::zoomed: return "zoomed";
    case ZoomPhase::zooming_out: return "zooming out";
    }
    return "?";
}

const void *class_of(const ZoomCode &c, const ZoomFields &f, const void *obj) {
    const void *cls = nullptr, *meta = nullptr;
    if (!modkit::read((const uint8_t *)obj + c.object_class, &cls) || !cls) return nullptr;
    if (!modkit::read((const uint8_t *)cls + c.object_class, &meta) || meta != f.meta) return nullptr;
    return cls;
}

bool child_of(const ZoomCode &c, const void *cls, const void *parent) {
    const uint8_t *table = nullptr;
    ChildOf fn = nullptr;
    if (!modkit::read(cls, &table) || !modkit::read(table + c.child_of_slot, &fn) || !fn) return false;
    return fn(cls, nullptr, parent) != 0;
}

bool is_a(const ZoomCode &c, const ZoomFields &f, const void *obj, const void *parent) {
    const void *cls = class_of(c, f, obj);
    return cls && child_of(c, cls, parent);
}

const void *follow(const ZoomCode &c, const ZoomFields &f, const void *obj, uint32_t at, const void *cls) {
    const void *next = nullptr;
    if (!modkit::read((const uint8_t *)obj + at, &next) || !next || !is_a(c, f, next, cls)) return nullptr;
    return next;
}

bool offset_of(const ZoomCode &c, const void *cls, const wchar_t *name, uint32_t *out, char *why, size_t n) {
    const void *field = ((FindField)c.find_field)(cls, name);
    uint32_t at = 0;
    if (!field || !modkit::read((const uint8_t *)field + c.field_offset, &at) || at < 4 || at >= 0x4000 || at % 4) {
        snprintf(why, n, "the field %ls %s (offset %#x)", name, field ? "has an unlikely offset" : "wasn't found",
                 (unsigned)at);
        return false;
    }
    *out = at;
    return true;
}

bool state_of(const ZoomCode &c, const ZoomFields &f, const void *state_cls, const void *hands_cls, const wchar_t *name,
              const void **out, char *why, size_t n) {
    const void *st = ((FindObject)c.find_object)(state_cls, hands_cls, name, 0);
    if (!st || !is_a(c, f, st, state_cls)) {
        snprintf(why, n, "the state Hands.%ls wasn't found", name);
        return false;
    }
    *out = st;
    return true;
}

void press_zoom_cycle(const ZoomView &v) {
    const uint8_t *viewport = nullptr;
    const uint8_t *table = nullptr;
    Exec fn = nullptr;
    void *ar = nullptr;
    if (!modkit::read((const uint8_t *)g_input + g_code.viewport, &viewport) || !viewport) return;
    uint8_t *exec_obj = (uint8_t *)viewport + g_code.viewport_exec;
    if (!modkit::read(exec_obj, &table) || !modkit::read(table + g_code.exec_slot, &fn) || !fn ||
        !modkit::read((const void *)g_code.log_global, &ar) || !ar)
        return;
    if (g_logged_presses < kLoggedPresses) {
        g_logged_presses++;
        modkit::log::line(1, "ZoomCycle pressed: button %s, state %s, field of view %.2f", g_held ? "down" : "up",
                          phase_name(v.phase), v.fov);
    }
    g_in_exec = true;
    fn(exec_obj, nullptr, L"ZoomCycle", ar);
    g_in_exec = false;
}

void check(bool per_frame) {
    if (!g_ready || !g_engaged || !g_input) return;
    const uint8_t *viewport = nullptr;
    const void *controller = nullptr;
    ZoomView v;
    if (!modkit::read((const uint8_t *)g_input + g_code.viewport, &viewport) || !viewport ||
        !modkit::read(viewport + g_code.viewport_actor, &controller) || !controller ||
        !read_zoom(g_code, g_fields, controller, &v)) {
        if (zoom_done(g_state, g_held, GetTickCount())) g_engaged = false;
        return;
    }
    if (per_frame) zoom_watch(g_state, v.fov);
    const uint32_t now = GetTickCount();
    switch (zoom_step(g_state, g_held, v, now)) {
    case ZoomStep::press:
        press_zoom_cycle(v);
        break;
    case ZoomStep::settled:
        if (zoom_done(g_state, g_held, now)) g_engaged = false;
        break;
    case ZoomStep::gave_up:
        if (!g_gave_up_logged) {
            g_gave_up_logged = true;
            modkit::log::line(1, "zoom hold: %u presses haven't brought the zoom (%s) to the button (%s); "
                              "waiting for the button", (unsigned)kMaxPresses, phase_name(v.phase),
                              g_held ? "down" : "up");
        }
        if (!g_held) g_engaged = false;
        break;
    case ZoomStep::wait:
        break;
    }
}

void zoom_frame() {
    if (!g_used) return;
    if (g_thread && GetCurrentThreadId() != g_thread) {
        if (!g_thread_logged) {
            g_thread_logged = true;
            modkit::log::line(1, "zoom hold: the input poll ran on thread %lu, the bindings on %lu; nothing pressed "
                              "from it", GetCurrentThreadId(), g_thread);
        }
        return;
    }
    if (g_held) {
        g_polls++;
        if (g_hold_events && ++g_frames_unheld == kHoldLostFrames)
            modkit::log::line(1, "ZoomHold would be taken as up: no hold event for %u frames (%lu ms), after %lu",
                              (unsigned)kHoldLostFrames, (unsigned long)(GetTickCount() - g_last_hold_at),
                              (unsigned long)g_hold_events);
    }
    check(true);
}

}  // namespace

bool is_zoom_command(const wchar_t *cmd, bool intercept_cycle) {
    if (!cmd) return false;
    while (*cmd == L' ') cmd++;
    size_t n = 0;
    while (cmd[n] && cmd[n] != L' ') n++;
    for (size_t i = n; cmd[i]; i++)
        if (cmd[i] != L' ') return false;
    if (n == 8 && _wcsnicmp(cmd, L"ZoomHold", 8) == 0) return true;
    if (intercept_cycle && n == 9 && _wcsnicmp(cmd, L"ZoomCycle", 9) == 0) return true;
    return false;
}

void zoom_watch_reset(HoldState &s) {
    s.last_fov = NAN;
    s.steady = 0;
    s.sent = false;
}

bool zoom_done(const HoldState &s, bool held, uint32_t now_ms) {
    return !held && (!s.sent || now_ms - s.last_press_ms >= kLingerMs);
}

void zoom_watch(HoldState &s, float fov) {
    s.steady = fov == s.last_fov ? s.steady + 1 : 0;
    s.last_fov = fov;
}

ZoomStep zoom_step(HoldState &s, bool held, const ZoomView &v, uint32_t now_ms) {
    if (held != s.last_held) {
        s.last_held = held;
        s.presses = 0;
    }
    const bool matched = held ? (v.phase == ZoomPhase::zoomed || v.phase == ZoomPhase::zooming_in)
                              : (v.phase == ZoomPhase::unzoomed);
    if (matched) {
        s.presses = 0;
        s.pressed = false;
        return ZoomStep::settled;
    }
    if (v.phase == ZoomPhase::zooming_in || v.phase == ZoomPhase::zooming_out) return ZoomStep::wait;
    if (s.presses >= kMaxPresses) return ZoomStep::gave_up;
    const bool at_rest = s.steady >= kSteadyFrames || (v.phase == ZoomPhase::unzoomed && v.fov == v.default_fov);
    if (!at_rest || (s.pressed && now_ms - s.last_press_ms < kRetryMs)) return ZoomStep::wait;
    s.pressed = s.sent = true;
    s.last_press_ms = now_ms;
    s.presses++;
    return ZoomStep::press;
}

bool read_zoom(const ZoomCode &c, const ZoomFields &f, const void *controller, ZoomView *out) {
    if (!is_a(c, f, controller, f.controller) ||
        !modkit::read((const uint8_t *)controller + f.desired_fov, &out->fov) ||
        !modkit::read((const uint8_t *)controller + f.default_fov, &out->default_fov))
        return false;
    const void *pawn = follow(c, f, controller, f.pawn, f.shock_pawn);
    const void *hands = pawn ? follow(c, f, pawn, f.hands, f.hands_class) : nullptr;
    const void *weapon = hands ? follow(c, f, hands, f.holdable, f.weapon) : nullptr;
    if (!weapon) return false;
    const uint8_t *frame = nullptr;
    const void *node = nullptr;
    if (!modkit::read((const uint8_t *)hands + c.state_frame, &frame)) return false;
    if (frame && !modkit::read(frame + c.state_node, &node)) return false;
    if (node == f.state_zooming_in)
        out->phase = ZoomPhase::zooming_in;
    else if (node == f.state_zoomed_idling || node == f.state_zoomed_firing || node == f.state_post_zoomed_firing)
        out->phase = ZoomPhase::zoomed;
    else if (node == f.state_zooming_out)
        out->phase = ZoomPhase::zooming_out;
    else
        out->phase = ZoomPhase::unzoomed;
    return true;
}

bool zoom_lookup(const ZoomCode &c, ZoomFields *out, char *why, size_t n) {
    *out = {};
    const void *class_cls = ((StaticClass)c.static_class)();
    if (!class_cls) {
        snprintf(why, n, "UClass::StaticClass returned nothing");
        return false;
    }
    const FindObject find = (FindObject)c.find_object;
    const void *controller = find(class_cls, kAnyPackage, L"Controller", 0);
    const void *state_cls = find(class_cls, kAnyPackage, L"State", 0);
    out->controller = find(class_cls, kAnyPackage, L"PlayerController", 0);
    out->shock_pawn = find(class_cls, kAnyPackage, L"ShockPawn", 0);
    out->hands_class = find(class_cls, kAnyPackage, L"Hands", 0);
    out->weapon = find(class_cls, kAnyPackage, L"PlayerWeapon", 0);
    if (!controller || !state_cls || !out->controller || !out->shock_pawn || !out->hands_class || !out->weapon) {
        snprintf(why, n,
                 "a class wasn't found (Controller %p, PlayerController %p, ShockPawn %p, Hands %p, PlayerWeapon %p, "
                 "State %p)",
                 controller, out->controller, out->shock_pawn, out->hands_class, out->weapon, state_cls);
        return false;
    }
    const void *meta = nullptr, *meta2 = nullptr;
    if (!modkit::read((const uint8_t *)out->weapon + c.object_class, &meta) || !meta ||
        !modkit::read((const uint8_t *)out->controller + c.object_class, &meta2) || meta != meta2) {
        snprintf(why, n, "two classes' classes differ (%p, %p): an object's class isn't at +%#x", meta, meta2,
                 (unsigned)c.object_class);
        return false;
    }
    out->meta = meta;
    if (!child_of(c, out->weapon, out->weapon) || !child_of(c, out->controller, controller) ||
        child_of(c, out->controller, out->weapon)) {
        snprintf(why, n, "IsChildOf, at +%#x of a class's table, doesn't answer as it should",
                 (unsigned)c.child_of_slot);
        return false;
    }
    if (!state_of(c, *out, state_cls, out->hands_class, L"WeaponZoomingIn", &out->state_zooming_in, why, n) ||
        !state_of(c, *out, state_cls, out->hands_class, L"WeaponZoomedIdling", &out->state_zoomed_idling, why, n) ||
        !state_of(c, *out, state_cls, out->hands_class, L"WeaponZoomedFiring", &out->state_zoomed_firing, why, n) ||
        !state_of(c, *out, state_cls, out->hands_class, L"PostWeaponZoomedFiring", &out->state_post_zoomed_firing, why,
                  n) ||
        !state_of(c, *out, state_cls, out->hands_class, L"WeaponZoomingOut", &out->state_zooming_out, why, n))
        return false;
    const void *const states[] = {out->state_zooming_in, out->state_zoomed_idling, out->state_zoomed_firing,
                                  out->state_post_zoomed_firing, out->state_zooming_out};
    for (size_t i = 0; i < sizeof states / sizeof *states; i++)
        for (size_t j = i + 1; j < sizeof states / sizeof *states; j++)
            if (states[i] == states[j]) {
                snprintf(why, n, "two zoom states resolved to the same object (%p)", states[i]);
                return false;
            }
    return offset_of(c, controller, L"Pawn", &out->pawn, why, n) &&
           offset_of(c, out->shock_pawn, L"Hands", &out->hands, why, n) &&
           offset_of(c, out->hands_class, L"CurrentHoldable", &out->holdable, why, n) &&
           offset_of(c, out->controller, L"DesiredFOV", &out->desired_fov, why, n) &&
           offset_of(c, out->controller, L"DefaultFOV", &out->default_fov, why, n);
}

void **zoom_runner_orig() { return &g_runner_orig; }

void **zoom_tick_orig() { return &g_tick_orig; }

void zoom_use(const ZoomCode &code, bool intercept_cycle) {
    g_code = code;
    g_intercept_cycle = intercept_cycle;
    g_used = true;
}

void __fastcall zoom_runner(void *input, void *edx, const wchar_t *cmd, void *ar) {
    if (!g_used || g_in_exec || !is_zoom_command(cmd, g_intercept_cycle))
        return ((Runner)g_runner_orig)(input, edx, cmd, ar);
    g_input = input;
    g_thread = GetCurrentThreadId();
    if (!g_looked_up) {
        g_looked_up = true;
        char why[200] = "";
        g_ready = zoom_lookup(g_code, &g_fields, why, sizeof why);
        if (g_ready)
            modkit::log::line(1, "zoom hold: fields at Pawn +%#x, Hands +%#x, CurrentHoldable +%#x, DesiredFOV +%#x, "
                              "DefaultFOV +%#x; StateFrame +%#x, StateNode +%#x",
                              g_fields.pawn, g_fields.hands, g_fields.holdable, g_fields.desired_fov,
                              g_fields.default_fov, g_code.state_frame, g_code.state_node);
        else
            modkit::log::line(1, "zoom hold off: %s", why);
    }
    int action = 0;
    modkit::read((const uint8_t *)input + g_code.action, &action);
    const uint32_t now = GetTickCount();
    if (action == 1) {
        if (!g_engaged) zoom_watch_reset(g_state);
        g_held = g_engaged = true;
        g_gave_up_logged = false;
        g_pressed_at = g_last_hold_at = now;
        g_hold_events = g_hold_gap = g_frames_unheld = g_polls = 0;
        modkit::log::line(1, "ZoomHold down");
    } else if (action == 2) {
        g_hold_events++;
        g_frames_unheld = 0;
        if (now - g_last_hold_at > g_hold_gap) g_hold_gap = now - g_last_hold_at;
        g_last_hold_at = now;
        return;
    } else if (action == 3) {
        g_held = false;
        g_gave_up_logged = false;
        modkit::log::line(1, "ZoomHold up after %lu ms, %lu frames, %lu hold events, the longest gap %lu ms",
                          (unsigned long)(now - g_pressed_at), (unsigned long)g_polls, (unsigned long)g_hold_events,
                          (unsigned long)g_hold_gap);
    } else {
        return;
    }
    check(false);
}

uint32_t __fastcall zoom_tick(void *viewport, void *edx, uint32_t a1, uint32_t a2) {
    const uint32_t ret = ((Tick)g_tick_orig)(viewport, edx, a1, a2);
    zoom_frame();
    return ret;
}
