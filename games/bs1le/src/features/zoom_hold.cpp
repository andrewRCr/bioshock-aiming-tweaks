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
using FlashDisplay = void(__fastcall *)(void *movie, void *edx);
using FlashSetVar = void(__fastcall *)(void *movie, void *edx, const char *path, const char *val);

const void *const kAnyPackage = (const void *)(uintptr_t)-1;

void *g_runner_orig;
void *g_tick_orig;
void *g_flash_display_orig;
ZoomCode g_code;
ZoomFields g_fields;
HoldState g_state;
ReticleState g_reticle;
bool g_used, g_intercept_cycle, g_hide_reticle, g_looked_up, g_ready, g_in_exec;
int g_reticle_scale = 100;
const void *g_lookup_controller;
void *volatile g_hud_movie;
volatile LONG g_want_scale = 100;
const void *g_applied_movie;
LONG g_applied_scale = -1;
int g_apply_retries;
bool g_scale_logged;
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

bool bool_offset_of(const ZoomCode &c, const void *cls, const wchar_t *name, uint32_t *out, uint32_t *mask, char *why,
                    size_t n) {
    const void *field = ((FindField)c.find_field)(cls, name);
    uint32_t at = 0, bits = 0;
    if (!field || !modkit::read((const uint8_t *)field + c.field_offset, &at) || at < 4 || at >= 0x4000 || at % 4) {
        snprintf(why, n, "the field %ls %s (offset %#x)", name, field ? "has an unlikely offset" : "wasn't found",
                 (unsigned)at);
        return false;
    }
    if (!modkit::read((const uint8_t *)field + c.bool_bitmask, &bits) || !bits || (bits & (bits - 1)) != 0) {
        snprintf(why, n, "the bool field %ls has an unlikely bit mask (%#x)", name, (unsigned)bits);
        return false;
    }
    *out = at;
    *mask = bits;
    return true;
}

bool write_mem(void *addr, const void *src, size_t len) {
    if ((uintptr_t)addr < 0x10000) return false;
    SIZE_T wrote = 0;
    return WriteProcessMemory(GetCurrentProcess(), addr, src, len, &wrote) && wrote == len;
}

bool write_u32(void *addr, uint32_t v) { return write_mem(addr, &v, sizeof v); }

const void *active_hands(const ZoomCode &c, const ZoomFields &f, const void *controller) {
    if (!f.has_transition_seq || !is_a(c, f, controller, f.controller)) return nullptr;
    const void *pawn = follow(c, f, controller, f.pawn, f.shock_pawn);
    return pawn ? follow(c, f, pawn, f.hands, f.hands_class) : nullptr;
}

bool read_hands_phase(const ZoomCode &c, const ZoomFields &f, const void *hands, ZoomPhase *out) {
    const uint8_t *frame = nullptr;
    const void *node = nullptr;
    if (!modkit::read((const uint8_t *)hands + c.state_frame, &frame)) return false;
    if (frame && !modkit::read(frame + c.state_node, &node)) return false;
    if (node == f.state_zooming_in)
        *out = ZoomPhase::zooming_in;
    else if (node == f.state_zoomed_idling || node == f.state_zoomed_firing || node == f.state_post_zoomed_firing)
        *out = ZoomPhase::zoomed;
    else if (node == f.state_zooming_out)
        *out = ZoomPhase::zooming_out;
    else
        *out = ZoomPhase::unzoomed;
    return true;
}

void log_fields() {
    modkit::log::line(1, "zoom hold: fields at Pawn +%#x, Hands +%#x, CurrentHoldable +%#x, DesiredFOV +%#x, "
                      "DefaultFOV +%#x, bReticleDisabled +%#x (%#x), PlayingMovies +%#x, movie_interface +%#x; "
                      "StateFrame +%#x, StateNode +%#x",
                      g_fields.pawn, g_fields.hands, g_fields.holdable, g_fields.desired_fov, g_fields.default_fov,
                      g_fields.reticle_disabled, g_fields.reticle_disabled_mask, g_fields.playing_movies,
                      g_fields.flash_movie_iface, g_code.state_frame, g_code.state_node);
    if (g_fields.has_transition_seq)
        modkit::log::line(1, "zoom hold: transition sequence at Hands.CurrentTransitionSequence +%#x "
                          "(StateNames +%#x, NextStateIndex +%#x)",
                          g_fields.transition_seq, g_fields.seq_state_names, g_fields.seq_next_index);
}

bool read_fstring(const void *obj, uint32_t at, wchar_t *out, size_t cap) {
    out[0] = 0;
    const wchar_t *data = nullptr;
    int32_t num = 0;
    if (!modkit::read((const uint8_t *)obj + at, &data) || !modkit::read((const uint8_t *)obj + at + 4, &num))
        return false;
    if (!data || num <= 1 || num > 256) return false;
    const size_t n = (size_t)num < cap ? (size_t)num : cap - 1;
    if (!modkit::read(data, out, n * sizeof(wchar_t))) {
        out[0] = 0;
        return false;
    }
    out[n] = 0;
    return out[0] != 0;
}

void *find_hud_movie(const void *viewport) {
    const void *gui = follow(g_code, g_fields, viewport, g_code.viewport_flash_gui, g_fields.flash_gui);
    if (gui) {
        const void *const *movies = nullptr;
        int32_t count = 0;
        if (modkit::read((const uint8_t *)gui + g_fields.playing_movies, &movies) &&
            modkit::read((const uint8_t *)gui + g_fields.playing_movies + 4, &count) && movies && count > 0 &&
            count <= 64) {
            for (int32_t i = 0; i < count; i++) {
                const void *movie = nullptr;
                if (!modkit::read(movies + i, &movie) || !movie || !is_a(g_code, g_fields, movie, g_fields.flash_movie))
                    continue;
                wchar_t pc[128] = L"", fn[128] = L"";
                const bool has_pc = read_fstring(movie, g_fields.flash_pc_filename, pc, 128);
                const bool has_fn = read_fstring(movie, g_fields.flash_filename, fn, 128);
                if ((has_pc && is_hud_movie_filename(pc)) || (has_fn && is_hud_movie_filename(fn))) {
                    void *iface = nullptr;
                    if (modkit::read((const uint8_t *)movie + g_fields.flash_movie_iface, &iface) && iface)
                        return iface;
                }
            }
        }
    }
    const void *hud_by_name = ((FindObject)g_code.find_object)(g_fields.flash_movie, kAnyPackage, L"HUD", 0);
    if (hud_by_name && is_a(g_code, g_fields, hud_by_name, g_fields.flash_movie)) {
        void *iface = nullptr;
        if (modkit::read((const uint8_t *)hud_by_name + g_fields.flash_movie_iface, &iface) && iface) return iface;
    }
    return nullptr;
}

bool ensure_lookup(bool from_runner, const void *controller) {
    if (g_ready) return true;
    if (g_looked_up) return false;
    if (!from_runner) {
        if (!controller || controller == g_lookup_controller) return false;
        g_lookup_controller = controller;
    } else {
        g_looked_up = true;
    }
    char why[200] = "";
    if (zoom_lookup(g_code, &g_fields, why, sizeof why)) {
        g_ready = true;
        g_looked_up = true;
        log_fields();
        return true;
    }
    if (from_runner) modkit::log::line(1, "zoom hold off: %s", why);
    return false;
}

void reticle_frame(const void *viewport) {
    const bool scale_on = g_reticle_scale != 100;
    if ((!g_hide_reticle && !scale_on) || !viewport) return;
    const void *controller = nullptr;
    if (!modkit::read((const uint8_t *)viewport + g_code.viewport_actor, &controller)) {
        if (g_hide_reticle) reticle_step(g_reticle, nullptr, false, false);
        if (scale_on) InterlockedExchangePointer(&g_hud_movie, nullptr);
        return;
    }
    if (!ensure_lookup(false, controller)) return;
    if (!controller || !is_a(g_code, g_fields, controller, g_fields.controller)) {
        if (g_hide_reticle) reticle_step(g_reticle, nullptr, false, false);
        if (scale_on) InterlockedExchangePointer(&g_hud_movie, nullptr);
        return;
    }
    const void *pawn = follow(g_code, g_fields, controller, g_fields.pawn, g_fields.shock_player);
    const void *hands = pawn ? follow(g_code, g_fields, pawn, g_fields.hands, g_fields.hands_class) : nullptr;
    const void *weapon = hands ? follow(g_code, g_fields, hands, g_fields.holdable, g_fields.weapon) : nullptr;

    if (scale_on) {
        // scale ranged weapons only; keep Wrench, Plasmids and the Research Camera viewfinder at 100%
        const bool scale_weapon = weapon && !is_a(g_code, g_fields, weapon, g_fields.wrench) &&
                                  !is_a(g_code, g_fields, weapon, g_fields.research_camera);
        InterlockedExchange(&g_want_scale, scale_weapon ? (LONG)g_reticle_scale : 100L);
        InterlockedExchangePointer(&g_hud_movie, find_hud_movie(viewport));
    }

    if (!g_hide_reticle) return;
    if (!pawn) {
        reticle_step(g_reticle, nullptr, false, false);
        return;
    }
    uint32_t bits = 0;
    if (!modkit::read((const uint8_t *)pawn + g_fields.reticle_disabled, &bits)) {
        reticle_step(g_reticle, nullptr, false, false);
        return;
    }
    // HUDPC.swf hides the reticle on zoom only for Pistol and MachineGun; Crossbow and ResearchCamera keep theirs
    bool want_hidden = false;
    ZoomPhase phase = ZoomPhase::unzoomed;
    if (weapon &&
        (is_a(g_code, g_fields, weapon, g_fields.pistol) || is_a(g_code, g_fields, weapon, g_fields.machine_gun)) &&
        read_hands_phase(g_code, g_fields, hands, &phase))
        want_hidden = phase != ZoomPhase::unzoomed;
    ReticleState next = g_reticle;
    const ReticleAction action =
        reticle_step(next, pawn, want_hidden, (bits & g_fields.reticle_disabled_mask) != 0);
    if (action == ReticleAction::set) {
        if (write_u32((uint8_t *)pawn + g_fields.reticle_disabled, bits | g_fields.reticle_disabled_mask))
            g_reticle = next;
    } else if (action == ReticleAction::clear) {
        if (write_u32((uint8_t *)pawn + g_fields.reticle_disabled, bits & ~g_fields.reticle_disabled_mask))
            g_reticle = next;
    } else {
        g_reticle = next;
    }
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

void press_zoom_cycle(const void *viewport, const ZoomView &v) {
    const uint8_t *table = nullptr;
    Exec fn = nullptr;
    void *ar = nullptr;
    if (!viewport) return;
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

void check(const void *viewport, bool per_frame) {
    if (!g_ready || !g_engaged || !viewport) return;
    const void *controller = nullptr;
    ZoomView v;
    if (!modkit::read((const uint8_t *)viewport + g_code.viewport_actor, &controller) || !controller ||
        !read_zoom(g_code, g_fields, controller, &v)) {
        if (!g_intercept_cycle && zoom_done(g_state, g_held, GetTickCount())) g_engaged = false;
        return;
    }
    if (per_frame) zoom_watch(g_state, v.fov);
    // handle a post-reload re-zoom queued in Hands.CurrentTransitionSequence before WeaponZoomingIn ever starts
    if (const void *hands = active_hands(g_code, g_fields, controller)) {
        if (!g_held) {
            if (check_queued_rezoom(g_fields, hands, true) && g_logged_presses < kLoggedPresses) {
                g_logged_presses++;
                modkit::log::line(1, "zoom hold: cancelled queued post-reload re-zoom");
            }
        } else if (v.phase == ZoomPhase::unzoomed && check_queued_rezoom(g_fields, hands, false)) {
            return;
        }
    }
    const uint32_t now = GetTickCount();
    switch (zoom_step(g_state, g_held, v, now)) {
    case ZoomStep::press:
        press_zoom_cycle(viewport, v);
        break;
    case ZoomStep::settled:
        if (!g_intercept_cycle && zoom_done(g_state, g_held, now)) g_engaged = false;
        break;
    case ZoomStep::gave_up:
        if (!g_gave_up_logged) {
            g_gave_up_logged = true;
            modkit::log::line(1, "zoom hold: %u presses haven't brought the zoom (%s) to the button (%s); "
                              "waiting for the button", (unsigned)kMaxPresses, phase_name(v.phase),
                              g_held ? "down" : "up");
        }
        if (!g_held && !g_intercept_cycle) g_engaged = false;
        break;
    case ZoomStep::wait:
        break;
    }
}

void zoom_frame(const void *viewport) {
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
    check(viewport, true);
    reticle_frame(viewport);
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

int clamp_reticle_scale(int percent) {
    if (percent <= 0 || percent == 100) return 100;
    if (percent < 25) return 25;
    if (percent > 200) return 200;
    return percent;
}

bool is_hud_movie_filename(const wchar_t *filename) {
    if (!filename || !*filename) return false;
    const wchar_t *base = filename;
    for (const wchar_t *p = filename; *p; p++)
        if (*p == L'\\' || *p == L'/') base = p + 1;
    return _wcsicmp(base, L"HUDPC.swf") == 0 || _wcsicmp(base, L"HUD.swf") == 0 || _wcsicmp(base, L"HUDPC") == 0 ||
           _wcsicmp(base, L"HUD") == 0;
}

ReticleAction reticle_step(ReticleState &s, const void *pawn, bool want_hidden, bool currently_disabled) {
    if (!pawn) {
        s.hid = false;
        s.pawn = nullptr;
        return ReticleAction::none;
    }
    if (s.hid && s.pawn != pawn) {
        s.hid = false;
        s.pawn = nullptr;
    }
    if (want_hidden) {
        if (!currently_disabled) {
            s.hid = true;
            s.pawn = pawn;
            return ReticleAction::set;
        }
        return ReticleAction::none;
    }
    if (s.hid && s.pawn == pawn) {
        s.hid = false;
        s.pawn = nullptr;
        return currently_disabled ? ReticleAction::clear : ReticleAction::none;
    }
    return ReticleAction::none;
}

void zoom_watch_reset(HoldState &s) {
    s.last_fov = NAN;
    s.steady = 0;
    s.sent = false;
    s.released = false;
}

void zoom_mark_released(HoldState &s, uint32_t now_ms) {
    s.released = true;
    s.released_at_ms = now_ms;
}

bool zoom_done(const HoldState &s, bool held, uint32_t now_ms) {
    if (held) return false;
    if (s.sent && now_ms - s.last_press_ms < kLingerMs) return false;
    if (s.released && now_ms - s.released_at_ms < kLingerMs) return false;
    return true;
}

void zoom_watch(HoldState &s, float fov) {
    s.steady = fov == s.last_fov ? s.steady + 1 : 0;
    s.last_fov = fov;
}

ZoomStep zoom_step(HoldState &s, bool held, const ZoomView &v, uint32_t now_ms) {
    if (held != s.last_held) {
        s.last_held = held;
        s.presses = 0;
        if (held) {
            s.released = false;
        } else {
            s.released = true;
            s.released_at_ms = now_ms;
        }
    }
    const bool matched = held ? (v.phase == ZoomPhase::zoomed || v.phase == ZoomPhase::zooming_in)
                              : (v.phase == ZoomPhase::unzoomed);
    if (matched) {
        s.presses = 0;
        s.pressed = false;
        return ZoomStep::settled;
    }
    if (v.phase == ZoomPhase::zooming_in || v.phase == ZoomPhase::zooming_out) return ZoomStep::wait;
    // only give up while held (for non-zoomable weapons); a zoomed weapon with the button up must keep trying past reloads
    if (held && s.presses >= kMaxPresses) return ZoomStep::gave_up;
    const bool at_rest = s.steady >= kSteadyFrames || (v.phase == ZoomPhase::unzoomed && v.fov == v.default_fov);
    if (!at_rest || (s.pressed && now_ms - s.last_press_ms < kRetryMs)) return ZoomStep::wait;
    s.pressed = s.sent = true;
    s.last_press_ms = now_ms;
    s.presses++;
    return ZoomStep::press;
}

bool check_queued_rezoom(const ZoomFields &f, const void *hands, bool cancel) {
    if (!f.has_transition_seq || !hands) return false;
    uint8_t *seq = (uint8_t *)hands + f.transition_seq;
    uint64_t *data = nullptr;
    int32_t num = 0, max = 0, next = -1;
    if (!modkit::read(seq + f.seq_state_names, &data) || !modkit::read(seq + f.seq_state_names + 4, &num) ||
        !modkit::read(seq + f.seq_state_names + 8, &max) || !modkit::read(seq + f.seq_next_index, &next))
        return false;
    if (!data || num <= 0 || num > 16 || num > max || next < 0 || next >= num) return false;
    for (int32_t i = next; i < num; i++) {
        uint64_t name = 0;
        if (!modkit::read(data + i, &name)) return false;
        if (name != f.name_zooming_in) continue;
        // only rewrite a post-reload re-zoom tail: WeaponZoomingIn at the end or followed by WeaponZoomedIdling
        if (i + 1 < num) {
            uint64_t after = 0;
            if (!modkit::read(data + i + 1, &after) || after != f.name_zoomed_idling) return false;
        }
        if (cancel) {
            const int32_t new_num = i + 1;
            if (!write_mem(data + i, &f.name_weapon_idling, sizeof f.name_weapon_idling) ||
                !write_mem(seq + f.seq_state_names + 4, &new_num, sizeof new_num))
                return false;
        }
        return true;
    }
    return false;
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
    return read_hands_phase(c, f, hands, &out->phase);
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
    out->shock_player = find(class_cls, kAnyPackage, L"ShockPlayer", 0);
    out->hands_class = find(class_cls, kAnyPackage, L"Hands", 0);
    out->weapon = find(class_cls, kAnyPackage, L"PlayerWeapon", 0);
    out->pistol = find(class_cls, kAnyPackage, L"Pistol", 0);
    out->machine_gun = find(class_cls, kAnyPackage, L"MachineGun", 0);
    out->wrench = find(class_cls, kAnyPackage, L"Wrench", 0);
    out->research_camera = find(class_cls, kAnyPackage, L"ResearchCamera", 0);
    out->flash_gui = find(class_cls, kAnyPackage, L"FlashGUIController", 0);
    out->flash_movie = find(class_cls, kAnyPackage, L"FlashMovie", 0);
    if (!controller || !state_cls || !out->controller || !out->shock_pawn || !out->shock_player || !out->hands_class ||
        !out->weapon || !out->pistol || !out->machine_gun || !out->wrench || !out->research_camera || !out->flash_gui ||
        !out->flash_movie) {
        snprintf(why, n,
                 "a class wasn't found (Controller %p, PlayerController %p, ShockPawn %p, ShockPlayer %p, Hands %p, "
                 "PlayerWeapon %p, Pistol %p, MachineGun %p, Wrench %p, ResearchCamera %p, FlashGUI %p, FlashMovie %p)",
                 controller, out->controller, out->shock_pawn, out->shock_player, out->hands_class, out->weapon,
                 out->pistol, out->machine_gun, out->wrench, out->research_camera, out->flash_gui, out->flash_movie);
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
        !child_of(c, out->shock_player, out->shock_pawn) || !child_of(c, out->pistol, out->weapon) ||
        !child_of(c, out->machine_gun, out->weapon) || !child_of(c, out->wrench, out->weapon) ||
        !child_of(c, out->research_camera, out->weapon) || child_of(c, out->controller, out->weapon)) {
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
    if (!offset_of(c, controller, L"Pawn", &out->pawn, why, n) ||
        !offset_of(c, out->shock_pawn, L"Hands", &out->hands, why, n) ||
        !offset_of(c, out->hands_class, L"CurrentHoldable", &out->holdable, why, n) ||
        !offset_of(c, out->controller, L"DesiredFOV", &out->desired_fov, why, n) ||
        !offset_of(c, out->controller, L"DefaultFOV", &out->default_fov, why, n) ||
        !bool_offset_of(c, out->shock_player, L"bReticleDisabled", &out->reticle_disabled,
                        &out->reticle_disabled_mask, why, n) ||
        !offset_of(c, out->flash_gui, L"PlayingMovies", &out->playing_movies, why, n) ||
        !offset_of(c, out->flash_movie, L"Filename", &out->flash_filename, why, n) ||
        !offset_of(c, out->flash_movie, L"PCFilename", &out->flash_pc_filename, why, n) ||
        !offset_of(c, out->flash_movie, L"movie_interface", &out->flash_movie_iface, why, n))
        return false;

    // optional: resolve Hands.CurrentTransitionSequence so post-reload re-zooms can be cancelled cleanly
    char ignored[64];
    const void *object_cls = find(class_cls, kAnyPackage, L"Object", 0);
    const void *struct_cls = find(class_cls, kAnyPackage, L"Struct", 0);
    const void *st_idle = nullptr;
    if (object_cls && struct_cls && offset_of(c, object_cls, L"Name", &out->object_name, ignored, sizeof ignored) &&
        offset_of(c, out->hands_class, L"CurrentTransitionSequence", &out->transition_seq, ignored, sizeof ignored) &&
        state_of(c, *out, state_cls, out->hands_class, L"WeaponIdling", &st_idle, ignored, sizeof ignored)) {
        const void *seq_struct = find(struct_cls, out->hands_class, L"StateTransitionSequence", 0);
        if (seq_struct &&
            offset_of(c, seq_struct, L"StateNames", &out->seq_state_names, ignored, sizeof ignored) &&
            offset_of(c, seq_struct, L"NextStateIndex", &out->seq_next_index, ignored, sizeof ignored) &&
            out->seq_state_names == 8 && out->seq_next_index == out->seq_state_names + 12 &&
            modkit::read((const uint8_t *)out->state_zooming_in + out->object_name, &out->name_zooming_in) &&
            modkit::read((const uint8_t *)out->state_zoomed_idling + out->object_name, &out->name_zoomed_idling) &&
            modkit::read((const uint8_t *)st_idle + out->object_name, &out->name_weapon_idling) &&
            out->name_zooming_in && out->name_zoomed_idling && out->name_weapon_idling &&
            out->name_zooming_in != out->name_zoomed_idling && out->name_zooming_in != out->name_weapon_idling &&
            out->name_zoomed_idling != out->name_weapon_idling) {
            out->has_transition_seq = true;
        }
    }
    return true;
}

void **zoom_runner_orig() { return &g_runner_orig; }

void **zoom_tick_orig() { return &g_tick_orig; }

void **flash_display_orig() { return &g_flash_display_orig; }

void zoom_use(const ZoomCode &code, bool intercept_cycle, bool hide_reticle, int reticle_scale) {
    g_code = code;
    g_intercept_cycle = intercept_cycle;
    g_hide_reticle = hide_reticle;
    g_reticle_scale = clamp_reticle_scale(reticle_scale);
    g_state = {};
    g_looked_up = false;
    g_ready = false;
    g_held = false;
    g_engaged = false;
    g_gave_up_logged = false;
    g_logged_presses = 0;
    g_lookup_controller = nullptr;
    g_reticle = {};
    InterlockedExchangePointer(&g_hud_movie, nullptr);
    InterlockedExchange(&g_want_scale, 100L);
    g_applied_movie = nullptr;
    g_applied_scale = -1;
    g_apply_retries = 0;
    g_scale_logged = false;
    g_used = true;
}

void __fastcall zoom_runner(void *input, void *edx, const wchar_t *cmd, void *ar) {
    if (!g_used || g_in_exec || !is_zoom_command(cmd, g_intercept_cycle)) {
        // when ZoomCycle stays a separate toggle, pressing it hands zoom ownership back to the toggle immediately
        if (g_used && !g_in_exec && !g_intercept_cycle && is_zoom_command(cmd, true)) {
            int act = 0;
            if (modkit::read((const uint8_t *)input + g_code.action, &act) && act == 1) g_engaged = false;
        }
        return ((Runner)g_runner_orig)(input, edx, cmd, ar);
    }
    g_thread = GetCurrentThreadId();
    ensure_lookup(true, nullptr);
    int action = 0;
    modkit::read((const uint8_t *)input + g_code.action, &action);
    const uint32_t now = GetTickCount();
    if (action == 1) {
        if (!g_engaged) zoom_watch_reset(g_state);
        g_state.released = false;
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
        if (g_engaged) zoom_mark_released(g_state, now);
        modkit::log::line(1, "ZoomHold up after %lu ms, %lu frames, %lu hold events, the longest gap %lu ms",
                          (unsigned long)(now - g_pressed_at), (unsigned long)g_polls, (unsigned long)g_hold_events,
                          (unsigned long)g_hold_gap);
    } else {
        return;
    }
    const void *viewport = nullptr;
    if (modkit::read((const uint8_t *)input + g_code.viewport, &viewport) && viewport) check(viewport, false);
}

uint32_t __fastcall zoom_tick(void *viewport, void *edx, uint32_t a1, uint32_t a2) {
    const uint32_t ret = ((Tick)g_tick_orig)(viewport, edx, a1, a2);
    zoom_frame(viewport);
    return ret;
}

void __fastcall flash_display(void *movie, void *edx) {
    if (g_used && g_code.flash_set_var && movie &&
        movie == InterlockedCompareExchangePointer(&g_hud_movie, nullptr, nullptr)) {
        const LONG want = InterlockedCompareExchange(&g_want_scale, 0L, 0L);
        if (movie != g_applied_movie) {
            g_applied_movie = movie;
            g_applied_scale = -1;
            // reapply on the first few frames of a newly loaded HUDPC movie so centerBox.ReticleHolder exists
            g_apply_retries = 5;
        }
        if (want != g_applied_scale || g_apply_retries > 0) {
            void *root_sprite = nullptr;
            if (modkit::read((const uint8_t *)movie + g_code.flash_root_sprite, &root_sprite) && root_sprite) {
                char buf[16];
                snprintf(buf, sizeof buf, "%ld", (long)want);
                const FlashSetVar set_var = (FlashSetVar)g_code.flash_set_var;
                set_var(root_sprite, nullptr, "centerBox.ReticleHolder._xscale", buf);
                set_var(root_sprite, nullptr, "centerBox.ReticleHolder._yscale", buf);
                if (!g_scale_logged) {
                    g_scale_logged = true;
                    modkit::log::line(1, "reticle scale: applied %ld%% to HUDPC ReticleHolder", (long)want);
                }
                g_applied_scale = want;
                if (g_apply_retries > 0) g_apply_retries--;
            }
        }
    }
    ((FlashDisplay)g_flash_display_orig)(movie, edx);
}
