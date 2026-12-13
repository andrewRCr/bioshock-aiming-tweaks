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
using FindObject = const void *(__cdecl *)(const void *cls, const void *outer, const wchar_t *name, int exact);
using FindField = const void *(__cdecl *)(const void *cls, const wchar_t *name);
using ChildOf = int(__fastcall *)(const void *cls, void *edx, const void *parent);
using Exec = int(__fastcall *)(void *self, void *edx, const wchar_t *cmd, void *ar);
using Runner = void(__fastcall *)(void *self, void *edx, const wchar_t *cmd, void *ar);
using Tick = uint32_t(__fastcall *)(void *self, void *edx, uint32_t a1, uint32_t a2);
using FlashDisplay = void(__fastcall *)(void *movie, void *edx);
using FlashSetVar = void(__fastcall *)(void *sprite, void *edx, const char *path, const char *val);

void *g_runner_orig;
void *g_tick_orig;
void *g_flash_display_orig;
ZoomCode g_code;
ZoomFields g_fields;
HoldState g_state;
bool g_used, g_intercept_cycle, g_looked_up, g_ready, g_in_exec;
int g_reticle_scale = 100;
const void *g_lookup_controller;
void *volatile g_hud_movie;
volatile LONG g_want_scale = 100;
const void *g_applied_movie;
LONG g_applied_scale = -1;
int g_apply_retries;
bool g_scale_logged;
bool g_held;                // the zoom button is down
bool g_engaged;             // from a press until the zoom has followed its release (stays set when intercepting)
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

bool write_mem(void *addr, const void *src, size_t len) {
    if ((uintptr_t)addr < 0x10000) return false;
    SIZE_T wrote = 0;
    return WriteProcessMemory(GetCurrentProcess(), addr, src, len, &wrote) && wrote == len;
}

const void *active_right_hand(const ZoomCode &c, const ZoomFields &f, const void *controller) {
    if (!f.has_transition_seq || !is_a(c, f, controller, f.controller)) return nullptr;
    const void *pawn = follow(c, f, controller, f.pawn, f.shock_pawn);
    const void *hands = pawn ? follow(c, f, pawn, f.hands, f.hands_class) : nullptr;
    return hands ? follow(c, f, hands, f.right_hand, f.hand_state_machine) : nullptr;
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
        modkit::log::line(1, "ZoomCycle pressed: button %s, zoom level %d, field of view %.2f", g_held ? "down" : "up",
                          v.level, v.fov);
    }
    g_in_exec = true;
    fn(exec_obj, nullptr, L"ZoomCycle", ar);
    g_in_exec = false;
}

// read the zoom and act on it; per_frame: from UpdateInput, which watches the field of view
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
    // handle a post-reload re-zoom queued in RightHand.CurrentTransitionSequence before WeaponZoomingIn ever starts
    if (const void *sm = active_right_hand(g_code, g_fields, controller)) {
        if (!g_held) {
            if (check_queued_rezoom(g_fields, sm, true) && g_logged_presses < kLoggedPresses) {
                g_logged_presses++;
                modkit::log::line(1, "zoom hold: cancelled queued post-reload re-zoom");
            }
        } else if (v.level < 0 && check_queued_rezoom(g_fields, sm, false)) {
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
            modkit::log::line(1, "zoom hold: %u presses haven't brought the zoom (level %d) to the button (%s); "
                              "waiting for the button", (unsigned)kMaxPresses, v.level, g_held ? "down" : "up");
        }
        if (!g_held && !g_intercept_cycle) g_engaged = false;
        break;
    case ZoomStep::wait:
        break;
    }
}

void log_fields() {
    modkit::log::line(1, "zoom hold: fields at Pawn +%#x, Hands +%#x, CurrentHoldable +%#x, CurrentZoomLevel +%#x, "
                      "DesiredFOV +%#x, DefaultFOV +%#x, PlayingMovies +%#x, movie_interface +%#x",
                      g_fields.pawn, g_fields.hands, g_fields.holdable, g_fields.zoom_level, g_fields.desired_fov,
                      g_fields.default_fov, g_fields.playing_movies, g_fields.flash_movie_iface);
    if (g_fields.has_transition_seq)
        modkit::log::line(1, "zoom hold: transition sequence at RightHand +%#x, CurrentTransitionSequence +%#x "
                          "(StateNames +%#x, NextStateIndex +%#x)",
                          g_fields.right_hand, g_fields.transition_seq, g_fields.seq_state_names,
                          g_fields.seq_next_index);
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
    if (!gui) return nullptr;
    const void *const *movies = nullptr;
    int32_t count = 0;
    if (!modkit::read((const uint8_t *)gui + g_fields.playing_movies, &movies) ||
        !modkit::read((const uint8_t *)gui + g_fields.playing_movies + 4, &count) || !movies || count <= 0 ||
        count > 64)
        return nullptr;
    for (int32_t i = 0; i < count; i++) {
        const void *movie = nullptr;
        if (!modkit::read(movies + i, &movie) || !movie || !is_a(g_code, g_fields, movie, g_fields.flash_movie))
            continue;
        wchar_t pc[128] = L"", fn[128] = L"";
        const bool has_pc = read_fstring(movie, g_fields.flash_pc_filename, pc, 128);
        const bool has_fn = read_fstring(movie, g_fields.flash_filename, fn, 128);
        if ((has_pc && is_hud_movie_filename(pc)) || (has_fn && is_hud_movie_filename(fn))) {
            void *iface = nullptr;
            if (modkit::read((const uint8_t *)movie + g_fields.flash_movie_iface, &iface) && iface) return iface;
        }
    }
    return nullptr;
}

void reticle_frame(const void *viewport) {
    if (g_reticle_scale == 100 || !viewport) return;
    const void *controller = nullptr;
    if (!modkit::read((const uint8_t *)viewport + g_code.viewport_actor, &controller)) {
        InterlockedExchangePointer(&g_hud_movie, nullptr);
        return;
    }
    if (!ensure_lookup(false, controller)) return;
    if (!controller || !is_a(g_code, g_fields, controller, g_fields.controller)) {
        InterlockedExchangePointer(&g_hud_movie, nullptr);
        return;
    }
    const void *pawn = follow(g_code, g_fields, controller, g_fields.pawn, g_fields.shock_pawn);
    const void *hands = pawn ? follow(g_code, g_fields, pawn, g_fields.hands, g_fields.hands_class) : nullptr;
    const void *weapon = hands ? follow(g_code, g_fields, hands, g_fields.holdable, g_fields.weapon) : nullptr;
    // scale ranged weapons only; keep Drill/Wrench, Plasmids and the Research Camera viewfinder at 100%
    const bool scale_weapon = weapon && !is_a(g_code, g_fields, weapon, g_fields.melee_weapon) &&
                              !is_a(g_code, g_fields, weapon, g_fields.research_video_camera) &&
                              (!g_fields.research_camera || !is_a(g_code, g_fields, weapon, g_fields.research_camera));
    InterlockedExchange(&g_want_scale, scale_weapon ? (LONG)g_reticle_scale : 100L);
    InterlockedExchangePointer(&g_hud_movie, find_hud_movie(viewport));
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
    if ((v.level >= 0) == held) {
        s.presses = 0;
        s.pressed = false;
        return ZoomStep::settled;
    }
    // only give up while held (for non-zoomable weapons); a zoomed weapon with the button up must keep trying past reloads
    if (held && s.presses >= kMaxPresses) return ZoomStep::gave_up;
    const bool at_rest = s.steady >= kSteadyFrames || (v.level < 0 && v.fov == v.default_fov);
    if (!at_rest || (s.pressed && now_ms - s.last_press_ms < kRetryMs)) return ZoomStep::wait;
    s.pressed = s.sent = true;
    s.last_press_ms = now_ms;
    s.presses++;
    return ZoomStep::press;
}

bool check_queued_rezoom(const ZoomFields &f, const void *state_machine, bool cancel) {
    if (!f.has_transition_seq || !state_machine) return false;
    uint8_t *seq = (uint8_t *)state_machine + f.transition_seq;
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
    out->melee_weapon = find(-1, L"PlayerMeleeWeapon", 0);
    out->research_video_camera = find(-1, L"ResearchVideoCamera", 0);
    out->research_camera = find(-1, L"ResearchCamera", 0);
    out->flash_gui = find(-1, L"FlashGUIController", 0);
    out->flash_movie = find(-1, L"FlashMovie", 0);
    if (!controller || !out->controller || !out->shock_pawn || !out->hands_class || !out->weapon ||
        !out->melee_weapon || !out->research_video_camera || !out->flash_gui || !out->flash_movie) {
        snprintf(why, n,
                 "a class wasn't found (Controller %p, PlayerController %p, ShockPawn %p, Hands %p, PlayerWeapon %p, "
                 "PlayerMeleeWeapon %p, ResearchVideoCamera %p, FlashGUI %p, FlashMovie %p)",
                 controller, out->controller, out->shock_pawn, out->hands_class, out->weapon, out->melee_weapon,
                 out->research_video_camera, out->flash_gui, out->flash_movie);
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
        !child_of(c, out->melee_weapon, out->weapon) || !child_of(c, out->research_video_camera, out->weapon) ||
        child_of(c, out->controller, out->weapon)) {
        snprintf(why, n, "IsChildOf, at +%#x of a class's table, doesn't answer as it should",
                 (unsigned)c.child_of_slot);
        return false;
    }
    if (!offset_of(c, controller, L"Pawn", &out->pawn, why, n) ||
        !offset_of(c, out->shock_pawn, L"Hands", &out->hands, why, n) ||
        !offset_of(c, out->hands_class, L"CurrentHoldable", &out->holdable, why, n) ||
        !offset_of(c, out->weapon, L"CurrentZoomLevel", &out->zoom_level, why, n) ||
        !offset_of(c, out->controller, L"DesiredFOV", &out->desired_fov, why, n) ||
        !offset_of(c, out->controller, L"DefaultFOV", &out->default_fov, why, n) ||
        !offset_of(c, out->flash_gui, L"PlayingMovies", &out->playing_movies, why, n) ||
        !offset_of(c, out->flash_movie, L"Filename", &out->flash_filename, why, n) ||
        !offset_of(c, out->flash_movie, L"PCFilename", &out->flash_pc_filename, why, n) ||
        !offset_of(c, out->flash_movie, L"movie_interface", &out->flash_movie_iface, why, n))
        return false;

    // optional: resolve RightHand.CurrentTransitionSequence so post-reload re-zooms can be cancelled cleanly
    char ignored[64];
    const void *object_cls = find(-1, L"Object", 0);
    const void *struct_cls = find(-1, L"Struct", 0);
    const void *state_cls = find(-1, L"State", 0);
    out->hand_state_machine = find(-1, L"HandStateMachine", 0);
    out->right_hand_class = find(-1, L"RightHand", 0);
    const FindObject find_object = (FindObject)c.find_object;
    if (find_object && object_cls && struct_cls && state_cls && out->hand_state_machine && out->right_hand_class &&
        child_of(c, out->right_hand_class, out->hand_state_machine) &&
        offset_of(c, object_cls, L"Name", &out->object_name, ignored, sizeof ignored) &&
        offset_of(c, out->hands_class, L"RightHand", &out->right_hand, ignored, sizeof ignored) &&
        offset_of(c, out->hand_state_machine, L"CurrentTransitionSequence", &out->transition_seq, ignored,
                  sizeof ignored)) {
        const void *seq_struct = find_object(struct_cls, out->hand_state_machine, L"StateTransitionSequence", 0);
        const void *st_in = find_object(state_cls, out->right_hand_class, L"WeaponZoomingIn", 0);
        const void *st_zoomed = find_object(state_cls, out->right_hand_class, L"WeaponZoomedIdling", 0);
        const void *st_idle = find_object(state_cls, out->right_hand_class, L"WeaponIdling", 0);
        if (seq_struct && st_in && st_zoomed && st_idle &&
            offset_of(c, seq_struct, L"StateNames", &out->seq_state_names, ignored, sizeof ignored) &&
            offset_of(c, seq_struct, L"NextStateIndex", &out->seq_next_index, ignored, sizeof ignored) &&
            out->seq_state_names == 8 && out->seq_next_index == out->seq_state_names + 12 &&
            modkit::read((const uint8_t *)st_in + out->object_name, &out->name_zooming_in) &&
            modkit::read((const uint8_t *)st_zoomed + out->object_name, &out->name_zoomed_idling) &&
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

void zoom_use(const ZoomCode &code, bool intercept_cycle, int reticle_scale) {
    g_code = code;
    g_intercept_cycle = intercept_cycle;
    g_reticle_scale = clamp_reticle_scale(reticle_scale);
    g_state = {};
    g_looked_up = false;
    g_ready = false;
    g_held = false;
    g_engaged = false;
    g_gave_up_logged = false;
    g_logged_presses = 0;
    g_lookup_controller = nullptr;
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
