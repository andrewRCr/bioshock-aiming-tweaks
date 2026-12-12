// SPDX-License-Identifier: MIT

// zoom_hold.cpp: a zoom held on a button where the game only steps it: command runner and per-frame tick
//
// the command runner notes when the zoom button goes down or up and checks the zoom at once; the per-frame
// UWindowsViewport::UpdateInput detour then checks it once every frame in both keyboard-and-mouse and controller modes
// until the zoom has followed the button. the check reads the weapon in the player's hands and, while its zoom differs
// from the button, presses the game's own ZoomCycle through the viewport's Exec interface.

#include "features/zoom_hold.h"

#include <windows.h>

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include "arc-modkit/log.h"
#include "arc-modkit/mem.h"

namespace {

using FindClass = const void *(__cdecl *)(int package, const wchar_t *name, int exact);
using FindField = const void *(__cdecl *)(const void *cls, const wchar_t *name);
using ChildOf = int(__fastcall *)(const void *cls, void *edx, const void *parent);
using Exec = int(__fastcall *)(void *self, void *edx, const wchar_t *cmd, void *ar);
using Runner = void(__fastcall *)(void *self, void *edx, const wchar_t *cmd, void *ar);
using Tick = uint32_t(__fastcall *)(void *self, void *edx, uint32_t a1, uint32_t a2);

void *g_runner_orig;
void *g_tick_orig;
ZoomCode g_code;
ZoomFields g_fields;
HoldState g_state;
bool g_used, g_intercept_cycle, g_looked_up, g_ready, g_in_exec;
void *g_input;              // the input object, from the last handled zoom command
bool g_held;                // the zoom button is down
bool g_engaged;             // from a press until the zoom has followed its release
bool g_gave_up_logged;      // the check's giving up is logged once per button change
uint32_t g_pressed_at;      // when the button went down
uint32_t g_hold_events;     // hold events since then
uint32_t g_last_hold_at;    // when the last one came
uint32_t g_hold_gap;        // the longest wait between them, from the press
uint32_t g_frames_unheld;   // frames since the last hold event or the press
uint32_t g_polls;           // frames since the press
DWORD g_thread;             // the thread that runs the bindings
bool g_thread_logged;       // a frame on another thread is logged once
unsigned g_logged_presses;  // ZoomCycle presses logged, up to kLoggedPresses

constexpr unsigned kLoggedPresses = 200;

// the class of obj, if obj reads as an object whose class is a class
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

// the object held in obj's field at `at`, if it is of class cls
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
        modkit::log::line(1, "ZoomCycle pressed: button %s, zoom level %d, field of view %.2f", g_held ? "down" : "up",
                          v.level, v.fov);
    }
    g_in_exec = true;
    fn(exec_obj, nullptr, L"ZoomCycle", ar);
    g_in_exec = false;
}

// read the zoom and act on it; per_frame: from UpdateInput, which watches the field of view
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
            modkit::log::line(1, "zoom hold: %u presses haven't brought the zoom (level %d) to the button (%s); "
                              "waiting for the button", (unsigned)kMaxPresses, v.level, g_held ? "down" : "up");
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
    if ((v.level >= 0) == held) {
        s.presses = 0;
        s.pressed = false;
        return ZoomStep::settled;
    }
    if (s.presses >= kMaxPresses) return ZoomStep::gave_up;
    const bool at_rest = s.steady >= kSteadyFrames || (v.level < 0 && v.fov == v.default_fov);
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
    return weapon && modkit::read((const uint8_t *)weapon + f.zoom_level, &out->level);
}

bool zoom_lookup(const ZoomCode &c, ZoomFields *out, char *why, size_t n) {
    *out = {};
    const FindClass find = (FindClass)c.find_class;
    const void *controller = find(-1, L"Controller", 0);
    out->controller = find(-1, L"PlayerController", 0);
    out->shock_pawn = find(-1, L"ShockPawn", 0);
    out->hands_class = find(-1, L"Hands", 0);
    out->weapon = find(-1, L"PlayerWeapon", 0);
    if (!controller || !out->controller || !out->shock_pawn || !out->hands_class || !out->weapon) {
        snprintf(why, n,
                 "a class wasn't found (Controller %p, PlayerController %p, ShockPawn %p, Hands %p, PlayerWeapon %p)",
                 controller, out->controller, out->shock_pawn, out->hands_class, out->weapon);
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
    return offset_of(c, controller, L"Pawn", &out->pawn, why, n) &&
           offset_of(c, out->shock_pawn, L"Hands", &out->hands, why, n) &&
           offset_of(c, out->hands_class, L"CurrentHoldable", &out->holdable, why, n) &&
           offset_of(c, out->weapon, L"CurrentZoomLevel", &out->zoom_level, why, n) &&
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
            modkit::log::line(1, "zoom hold: fields at Pawn +%#x, Hands +%#x, CurrentHoldable +%#x, CurrentZoomLevel "
                              "+%#x, DesiredFOV +%#x, DefaultFOV +%#x", g_fields.pawn, g_fields.hands,
                              g_fields.holdable, g_fields.zoom_level, g_fields.desired_fov, g_fields.default_fov);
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
