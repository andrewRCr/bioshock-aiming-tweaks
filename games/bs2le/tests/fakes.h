// SPDX-License-Identifier: MIT

// fakes.h: a made-up game for the zoom hold's tests: classes, engine lookups, player, input object and UpdateInput

#pragma once

#include <windows.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include "features/zoom_hold.h"

namespace fakes {

constexpr uint32_t kNameAt = 0x28;
constexpr uint32_t kClassAt = 0x30;
constexpr uint32_t kParentAt = 0x40;
constexpr uint32_t kChildOfSlot = 0x12c;
constexpr uint32_t kFieldOffsetAt = 0x74;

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
inline Obj g_meta, g_object, g_struct_class, g_state_class, g_actor_class, g_controller_class, g_player_controller_class, g_pawn_class,
    g_shock_pawn_class, g_hands_class, g_hand_state_machine_class, g_right_hand_class, g_holdable_class,
    g_weapon_class, g_melee_weapon_class, g_drill_class, g_research_video_camera_class, g_research_camera_class,
    g_other_class, g_flash_gui_class, g_flash_movie_class, g_seq_struct, g_state_zooming_in, g_state_zoomed_idling,
    g_state_weapon_idling;
inline Obj g_flash_gui, g_hud_movie_obj, g_radial_movie_obj, g_right_hand;
inline uint64_t g_seq_names[8];
constexpr uint64_t kNameZoomingOut = 0x1001, kNameReloading = 0x1002, kNameZoomingIn = 0x1003,
                   kNameZoomedIdling = 0x1004, kNameWeaponIdling = 0x1005;

struct Field {
    const Obj *cls;
    const wchar_t *name;
    Obj field;
};
inline Field g_fields[] = {{&g_controller_class, L"Pawn", {}},
                           {&g_shock_pawn_class, L"Hands", {}},
                           {&g_hands_class, L"CurrentHoldable", {}},
                           {&g_weapon_class, L"CurrentZoomLevel", {}},
                           {&g_player_controller_class, L"DesiredFOV", {}},
                           {&g_player_controller_class, L"DefaultFOV", {}},
                           {&g_flash_gui_class, L"PlayingMovies", {}},
                           {&g_flash_movie_class, L"Filename", {}},
                           {&g_flash_movie_class, L"PCFilename", {}},
                           {&g_flash_movie_class, L"movie_interface", {}},
                           {&g_object, L"Name", {}},
                           {&g_hands_class, L"RightHand", {}},
                           {&g_hand_state_machine_class, L"CurrentTransitionSequence", {}},
                           {&g_seq_struct, L"StateNames", {}},
                           {&g_seq_struct, L"NextStateIndex", {}}};
constexpr uint32_t kPawn = 0x50, kHands = 0x54, kHoldable = 0x58, kZoomLevel = 0x5c, kDesiredFov = 0x60,
                   kDefaultFov = 0x64, kPlayingMovies = 0x80, kFlashFilename = 0x90, kFlashPcFilename = 0xa0,
                   kFlashMovieIface = 0xb0, kRightHand = 0xc0, kTransitionSeq = 0xd0, kSeqStateNames = 0x08,
                   kSeqNextIndex = 0x14;
constexpr uint32_t kFieldAts[] = {kPawn,          kHands,          kHoldable,       kZoomLevel,       kDesiredFov,
                                  kDefaultFov,    kPlayingMovies,  kFlashFilename,  kFlashPcFilename, kFlashMovieIface,
                                  kNameAt,        kRightHand,      kTransitionSeq,  kSeqStateNames,   kSeqNextIndex};

struct Named {
    const wchar_t *name;
    const Obj *cls;
};
inline const Named kClasses[] = {{L"Object", &g_object},
                                 {L"Struct", &g_struct_class},
                                 {L"State", &g_state_class},
                                 {L"Controller", &g_controller_class},
                                 {L"PlayerController", &g_player_controller_class},
                                 {L"ShockPawn", &g_shock_pawn_class},
                                 {L"Hands", &g_hands_class},
                                 {L"HandStateMachine", &g_hand_state_machine_class},
                                 {L"RightHand", &g_right_hand_class},
                                 {L"PlayerWeapon", &g_weapon_class},
                                 {L"PlayerMeleeWeapon", &g_melee_weapon_class},
                                 {L"ResearchVideoCamera", &g_research_video_camera_class},
                                 {L"ResearchCamera", &g_research_camera_class},
                                 {L"FlashGUIController", &g_flash_gui_class},
                                 {L"FlashMovie", &g_flash_movie_class}};

inline const void *__cdecl fake_find_class(int package, const wchar_t *name, int) {
    if (package != -1) return nullptr;
    for (const Named &n : kClasses)
        if (!wcscmp(n.name, name)) return n.cls;
    return nullptr;
}

inline const void *__cdecl fake_find_object(const void *cls, const void *outer, const wchar_t *name, int) {
    if (cls == &g_struct_class && outer == &g_hand_state_machine_class && !wcscmp(name, L"StateTransitionSequence"))
        return &g_seq_struct;
    if (cls == &g_state_class && outer == &g_right_hand_class) {
        if (!wcscmp(name, L"WeaponZoomingIn")) return &g_state_zooming_in;
        if (!wcscmp(name, L"WeaponZoomedIdling")) return &g_state_zoomed_idling;
        if (!wcscmp(name, L"WeaponIdling")) return &g_state_weapon_idling;
    }
    return nullptr;
}

inline const void *__cdecl fake_find_field(const void *cls, const wchar_t *name) {
    for (Field &f : g_fields)
        if (f.cls == cls && !wcscmp(f.name, name)) return &f.field;
    return nullptr;
}

inline Obj g_controller, g_pawn, g_hands, g_weapon;
inline const void *g_playing_movies[2];
inline Obj g_hud_movie_iface, g_radial_movie_iface;
inline int g_hud_root_sprite, g_radial_root_sprite;
inline const wchar_t kHudPcName[] = L"..\\FlashMovies\\HUDPC.swf";
inline const wchar_t kRadialName[] = L"..\\FlashMovies\\HUDRadial.swf";

constexpr uint32_t kViewport = 0x10, kAction = 0x14, kViewportActor = 0x48, kViewportExec = 0x44,
                   kViewportFlashGui = 0x7c, kFlashRootSprite = 0x0c, kExecSlot = 4;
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
inline unsigned g_display_calls;
struct FlashVarCall {
    void *sprite;
    char path[64];
    char val[16];
};
inline FlashVarCall g_flash_vars[64];
inline unsigned g_flash_var_count;

inline void __fastcall fake_flash_display(void *, void *) { g_display_calls++; }

inline void __fastcall fake_flash_set_var(void *sprite, void *, const char *path, const char *val) {
    if (g_flash_var_count < 64) {
        g_flash_vars[g_flash_var_count].sprite = sprite;
        strncpy(g_flash_vars[g_flash_var_count].path, path, 63);
        strncpy(g_flash_vars[g_flash_var_count].val, val, 15);
        g_flash_var_count++;
    }
}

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
    c.find_class = (uintptr_t)fake_find_class;
    c.find_object = (uintptr_t)fake_find_object;
    c.find_field = (uintptr_t)fake_find_field;
    c.log_global = (uintptr_t)&g_log_device;
    c.flash_set_var = (uintptr_t)fake_flash_set_var;
    c.viewport = kViewport;
    c.action = kAction;
    c.viewport_actor = kViewportActor;
    c.viewport_exec = kViewportExec;
    c.viewport_flash_gui = kViewportFlashGui;
    c.flash_root_sprite = kFlashRootSprite;
    c.exec_slot = kExecSlot;
    c.field_offset = kFieldOffsetAt;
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

inline void reset_game() {
    g_class_table[kChildOfSlot / 4] = (void *)fake_child_of;
    make_class(g_meta, nullptr);
    make_class(g_object, nullptr);
    make_class(g_struct_class, &g_object);
    make_class(g_state_class, &g_struct_class);
    make_class(g_actor_class, &g_object);
    make_class(g_controller_class, &g_actor_class);
    make_class(g_player_controller_class, &g_controller_class);
    make_class(g_pawn_class, &g_actor_class);
    make_class(g_shock_pawn_class, &g_pawn_class);
    make_class(g_hands_class, &g_actor_class);
    make_class(g_hand_state_machine_class, &g_actor_class);
    make_class(g_right_hand_class, &g_hand_state_machine_class);
    make_class(g_holdable_class, &g_actor_class);
    make_class(g_weapon_class, &g_holdable_class);
    make_class(g_melee_weapon_class, &g_weapon_class);
    make_class(g_drill_class, &g_melee_weapon_class);
    make_class(g_research_video_camera_class, &g_weapon_class);
    make_class(g_research_camera_class, &g_weapon_class);
    make_class(g_other_class, &g_holdable_class);
    make_class(g_flash_gui_class, &g_object);
    make_class(g_flash_movie_class, &g_object);
    g_seq_struct = g_state_zooming_in = g_state_zoomed_idling = g_state_weapon_idling = {};
    put(g_state_zooming_in, kNameAt, kNameZoomingIn);
    put(g_state_zoomed_idling, kNameAt, kNameZoomedIdling);
    put(g_state_weapon_idling, kNameAt, kNameWeaponIdling);
    for (size_t i = 0; i < sizeof g_fields / sizeof *g_fields; i++) {
        g_fields[i].field = {};
        put(g_fields[i].field, kFieldOffsetAt, kFieldAts[i]);
    }
    g_controller = g_pawn = g_hands = g_right_hand = g_weapon = {};
    memset(g_seq_names, 0, sizeof g_seq_names);
    put(g_controller, kClassAt, (const void *)&g_player_controller_class);
    put(g_controller, kPawn, (const void *)&g_pawn);
    put(g_controller, kDesiredFov, 75.0f);
    put(g_controller, kDefaultFov, 75.0f);
    put(g_pawn, kClassAt, (const void *)&g_shock_pawn_class);
    put(g_pawn, kHands, (const void *)&g_hands);
    put(g_hands, kClassAt, (const void *)&g_hands_class);
    put(g_hands, kHoldable, (const void *)&g_weapon);
    put(g_hands, kRightHand, (const void *)&g_right_hand);
    put(g_right_hand, kClassAt, (const void *)&g_right_hand_class);
    put(g_right_hand, kTransitionSeq + kSeqNextIndex, (int32_t)-1);
    put(g_weapon, kClassAt, (const void *)&g_weapon_class);
    put(g_weapon, kZoomLevel, -1);
    g_input = g_viewport = {};
    put(g_input, kViewport, (const void *)&g_viewport);
    put(g_viewport, kViewportActor, (const void *)&g_controller);
    put(g_viewport, kViewportFlashGui, (const void *)&g_flash_gui);
    g_exec_table[kExecSlot / 4] = (void *)fake_exec;
    put(g_viewport, kViewportExec, (const void *)g_exec_table);
    g_flash_gui = g_hud_movie_obj = g_radial_movie_obj = {};
    put(g_flash_gui, kClassAt, (const void *)&g_flash_gui_class);
    g_playing_movies[0] = &g_radial_movie_obj;
    g_playing_movies[1] = &g_hud_movie_obj;
    put(g_flash_gui, kPlayingMovies, (const void *)g_playing_movies);
    put(g_flash_gui, kPlayingMovies + 4, (int32_t)2);
    g_hud_movie_iface = g_radial_movie_iface = {};
    put(g_hud_movie_iface, kFlashRootSprite, (void *)&g_hud_root_sprite);
    put(g_radial_movie_iface, kFlashRootSprite, (void *)&g_radial_root_sprite);
    put(g_radial_movie_obj, kClassAt, (const void *)&g_flash_movie_class);
    put(g_radial_movie_obj, kFlashPcFilename, (const void *)kRadialName);
    put(g_radial_movie_obj, kFlashPcFilename + 4, (int32_t)(sizeof kRadialName / sizeof *kRadialName));
    put(g_radial_movie_obj, kFlashMovieIface, (void *)&g_radial_movie_iface);
    put(g_hud_movie_obj, kClassAt, (const void *)&g_flash_movie_class);
    put(g_hud_movie_obj, kFlashPcFilename, (const void *)kHudPcName);
    put(g_hud_movie_obj, kFlashPcFilename + 4, (int32_t)(sizeof kHudPcName / sizeof *kHudPcName));
    put(g_hud_movie_obj, kFlashMovieIface, (void *)&g_hud_movie_iface);
    g_exec_count = g_passed_count = g_tick_calls = g_display_calls = g_flash_var_count = 0;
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
