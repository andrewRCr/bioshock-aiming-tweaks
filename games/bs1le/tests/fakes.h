// SPDX-License-Identifier: MIT

// fakes.h: a made-up BioShock 1 game for the zoom hold's tests

#pragma once

#include <windows.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include "features/zoom_hold.h"

namespace fakes {

constexpr uint32_t kClassAt = 0x30;
constexpr uint32_t kParentAt = 0x40;
constexpr uint32_t kChildOfSlot = 0x120;
constexpr uint32_t kFieldOffsetAt = 0x74;
constexpr uint32_t kStateFrameAt = 0x10;
constexpr uint32_t kStateNodeAt = 0x50;

struct alignas(16) Obj {
    uint8_t b[0x200];
};

template <class T>
void put(Obj &o, uint32_t at, T v) {
    memcpy(o.b + at, &v, sizeof v);
}
template <class T>
T get(const Obj &o, uint32_t at) {
    T v;
    memcpy(&v, o.b + at, sizeof v);
    return v;
}

inline int __fastcall fake_child_of(const void *cls, void *, const void *parent) {
    for (const Obj *c = (const Obj *)cls; c; c = get<const Obj *>(*c, kParentAt))
        if (c == parent) return 1;
    return 0;
}

inline void *g_class_table[0x200 / 4];
inline Obj g_meta, g_object, g_field_class, g_struct_class, g_state_class, g_actor_class, g_controller_class,
    g_player_controller_class, g_pawn_class, g_shock_pawn_class, g_hands_class, g_holdable_class, g_weapon_class,
    g_other_class;

inline Obj g_state_idling, g_state_zooming_in, g_state_zoomed_idling, g_state_zoomed_firing,
    g_state_post_zoomed_firing, g_state_zooming_out;

struct Field {
    const Obj *cls;
    const wchar_t *name;
    Obj field;
};
inline Field g_fields[] = {{&g_controller_class, L"Pawn", {}},
                           {&g_shock_pawn_class, L"Hands", {}},
                           {&g_hands_class, L"CurrentHoldable", {}},
                           {&g_player_controller_class, L"DesiredFOV", {}},
                           {&g_player_controller_class, L"DefaultFOV", {}}};
constexpr uint32_t kPawn = 0x50, kHands = 0x54, kHoldable = 0x58, kDesiredFov = 0x60, kDefaultFov = 0x64;
constexpr uint32_t kFieldAts[] = {kPawn, kHands, kHoldable, kDesiredFov, kDefaultFov};

struct Named {
    const Obj *cls;
    const Obj *outer;
    const wchar_t *name;
    const Obj *obj;
};
inline Named g_objects[] = {
    {&g_meta, nullptr, L"Controller", &g_controller_class},
    {&g_meta, nullptr, L"PlayerController", &g_player_controller_class},
    {&g_meta, nullptr, L"ShockPawn", &g_shock_pawn_class},
    {&g_meta, nullptr, L"Hands", &g_hands_class},
    {&g_meta, nullptr, L"PlayerWeapon", &g_weapon_class},
    {&g_meta, nullptr, L"State", &g_state_class},
    {&g_state_class, &g_hands_class, L"WeaponZoomingIn", &g_state_zooming_in},
    {&g_state_class, &g_hands_class, L"WeaponZoomedIdling", &g_state_zoomed_idling},
    {&g_state_class, &g_hands_class, L"WeaponZoomedFiring", &g_state_zoomed_firing},
    {&g_state_class, &g_hands_class, L"PostWeaponZoomedFiring", &g_state_post_zoomed_firing},
    {&g_state_class, &g_hands_class, L"WeaponZoomingOut", &g_state_zooming_out},
};

inline const void *__cdecl fake_static_class() { return &g_meta; }

inline const void *__cdecl fake_find_object(const void *cls, const void *outer, const wchar_t *name, int) {
    const bool any = outer == (const void *)(uintptr_t)-1;
    for (const Named &n : g_objects) {
        if (wcscmp(n.name, name)) continue;
        if (!any && n.outer != outer) continue;
        if (cls && !fake_child_of(n.cls, nullptr, cls)) continue;
        return n.obj;
    }
    return nullptr;
}

inline const void *__fastcall fake_find_field(const void *cls, const wchar_t *name) {
    for (Field &f : g_fields)
        if (f.cls == cls && !wcscmp(f.name, name)) return &f.field;
    return nullptr;
}

inline Obj g_controller, g_pawn, g_hands, g_weapon, g_state_frame;

constexpr uint32_t kViewport = 0x10, kAction = 0x14, kViewportActor = 0x48, kViewportExec = 0x44, kExecSlot = 0;
inline Obj g_input, g_viewport;
inline void *g_exec_table[4];
inline void *g_log_device = &g_log_device;
inline wchar_t g_execs[32][32];
inline unsigned g_exec_count;
inline bool g_execed;
inline DWORD g_last_exec_at;
inline wchar_t g_passed[32][32];
inline unsigned g_passed_count;
inline unsigned g_tick_calls;
inline uint32_t g_tick_a1, g_tick_a2, g_tick_ret = 0x12345678;

inline int __fastcall fake_exec(void *self, void *, const wchar_t *cmd, void *ar) {
    if (self == g_viewport.b + kViewportExec && ar == g_log_device && g_exec_count < 32)
        wcsncpy(g_execs[g_exec_count++], cmd, 31);
    g_execed = true;
    g_last_exec_at = GetTickCount();
    return 1;
}

inline void __fastcall fake_runner(void *input, void *, const wchar_t *cmd, void *) {
    if (input == &g_input && g_passed_count < 32) wcsncpy(g_passed[g_passed_count++], cmd, 31);
}

inline uint32_t __fastcall fake_tick(void *, void *, uint32_t a1, uint32_t a2) {
    g_tick_calls++;
    g_tick_a1 = a1;
    g_tick_a2 = a2;
    return g_tick_ret;
}

inline ZoomCode code() {
    ZoomCode c{};
    c.static_class = (uintptr_t)fake_static_class;
    c.find_object = (uintptr_t)fake_find_object;
    c.find_field = (uintptr_t)fake_find_field;
    c.log_global = (uintptr_t)&g_log_device;
    c.viewport = kViewport;
    c.action = kAction;
    c.viewport_actor = kViewportActor;
    c.viewport_exec = kViewportExec;
    c.exec_slot = kExecSlot;
    c.field_offset = kFieldOffsetAt;
    c.state_frame = kStateFrameAt;
    c.state_node = kStateNodeAt;
    c.object_class = kClassAt;
    c.child_of_slot = kChildOfSlot;
    return c;
}

inline void make_class(Obj &cls, const Obj *parent) {
    cls = {};
    put(cls, 0, (void *)g_class_table);
    put(cls, kClassAt, (const void *)&g_meta);
    put(cls, kParentAt, parent);
}

inline void make_state(Obj &st) {
    st = {};
    put(st, kClassAt, (const void *)&g_state_class);
}

inline void set_hands_state(const Obj *st) { put(g_state_frame, kStateNodeAt, (const void *)st); }

inline void reset_game() {
    g_class_table[kChildOfSlot / 4] = (void *)fake_child_of;
    make_class(g_meta, nullptr);
    make_class(g_object, nullptr);
    make_class(g_field_class, &g_object);
    make_class(g_struct_class, &g_field_class);
    make_class(g_state_class, &g_struct_class);
    make_class(g_actor_class, &g_object);
    make_class(g_controller_class, &g_actor_class);
    make_class(g_player_controller_class, &g_controller_class);
    make_class(g_pawn_class, &g_actor_class);
    make_class(g_shock_pawn_class, &g_pawn_class);
    make_class(g_hands_class, &g_actor_class);
    make_class(g_holdable_class, &g_actor_class);
    make_class(g_weapon_class, &g_holdable_class);
    make_class(g_other_class, &g_holdable_class);
    make_state(g_state_idling);
    make_state(g_state_zooming_in);
    make_state(g_state_zoomed_idling);
    make_state(g_state_zoomed_firing);
    make_state(g_state_post_zoomed_firing);
    make_state(g_state_zooming_out);
    for (size_t i = 0; i < sizeof g_fields / sizeof *g_fields; i++) {
        g_fields[i].field = {};
        put(g_fields[i].field, kFieldOffsetAt, kFieldAts[i]);
    }
    g_controller = g_pawn = g_hands = g_weapon = g_state_frame = {};
    put(g_controller, kClassAt, (const void *)&g_player_controller_class);
    put(g_controller, kPawn, (const void *)&g_pawn);
    put(g_controller, kDesiredFov, 75.0f);
    put(g_controller, kDefaultFov, 75.0f);
    put(g_pawn, kClassAt, (const void *)&g_shock_pawn_class);
    put(g_pawn, kHands, (const void *)&g_hands);
    put(g_hands, kClassAt, (const void *)&g_hands_class);
    put(g_hands, kHoldable, (const void *)&g_weapon);
    put(g_hands, kStateFrameAt, (const void *)&g_state_frame);
    set_hands_state(&g_state_idling);
    put(g_weapon, kClassAt, (const void *)&g_weapon_class);
    g_input = g_viewport = {};
    put(g_input, kViewport, (const void *)&g_viewport);
    put(g_viewport, kViewportActor, (const void *)&g_controller);
    g_exec_table[kExecSlot / 4] = (void *)fake_exec;
    put(g_viewport, kViewportExec, (const void *)g_exec_table);
    g_exec_count = g_passed_count = g_tick_calls = 0;
}

inline ZoomFields fields() {
    ZoomFields f;
    char why[200] = "";
    if (!zoom_lookup(code(), &f, why, sizeof why)) printf("      lookup failed: %s\n", why);
    return f;
}

inline const void *unmapped() {
    void *p = VirtualAlloc(nullptr, 0x10000, MEM_RESERVE, PAGE_NOACCESS);
    VirtualFree(p, 0, MEM_RELEASE);
    return p;
}

}  // namespace fakes
