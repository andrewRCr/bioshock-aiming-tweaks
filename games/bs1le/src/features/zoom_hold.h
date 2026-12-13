// SPDX-License-Identifier: MIT

// zoom_hold.h: a zoom held on a button where the game only toggles it: command runner and per-frame tick

#pragma once

#include <stddef.h>
#include <stdint.h>

/// what the zoom hold uses of the game's code, as install found it
struct ZoomCode {
    uintptr_t static_class;   ///< returns UClass::StaticClass() (cdecl, no arguments)
    uintptr_t find_object;    ///< finds an object by class, outer (-1 for any) and name (cdecl: cls, outer, name, exact)
    uintptr_t find_field;     ///< finds a class's property by name (fastcall: the class, the name)
    uintptr_t log_global;     ///< the global holding the engine's log, an output device
    uintptr_t flash_set_var;  ///< gameswf::movie_root::set_variable(const char*, const char*) (thiscall)
    uint32_t viewport;        ///< the input object's viewport
    uint32_t action;          ///< the input object's action being run: 1 press, 2 hold, 3 release
    uint32_t viewport_actor;      ///< the viewport's actor, the player controller
    uint32_t viewport_exec;       ///< the viewport's command interface
    uint32_t viewport_flash_gui;  ///< the viewport's UFlashGUIController pointer
    uint32_t flash_root_sprite;   ///< movie_root's root sprite_instance pointer offset
    uint32_t exec_slot;           ///< that interface's Exec, as a byte offset into its table
    uint32_t field_offset;    ///< a field's offset within its object, in the field
    uint32_t bool_bitmask;    ///< a UBoolProperty's BitMask offset within the field
    uint32_t state_frame;     ///< an object's StateFrame pointer, in the object
    uint32_t state_node;      ///< a StateFrame's active StateNode pointer, in the frame
    uint32_t object_class;    ///< an object's class, in the object
    uint32_t child_of_slot;   ///< a class's IsChildOf, as a byte offset into its table
};

/// the fields, classes and states the zoom hold reads, found by name
struct ZoomFields {
    uint32_t pawn;                         ///< Controller.Pawn
    uint32_t hands;                        ///< ShockPawn.Hands
    uint32_t holdable;                     ///< Hands.CurrentHoldable
    uint32_t desired_fov;                  ///< PlayerController.DesiredFOV, which a zoom fades
    uint32_t default_fov;                  ///< PlayerController.DefaultFOV, the field of view unzoomed
    uint32_t reticle_disabled;             ///< ShockPlayer.bReticleDisabled word offset
    uint32_t reticle_disabled_mask;        ///< ShockPlayer.bReticleDisabled bit mask
    uint32_t playing_movies;               ///< FlashGUIController.PlayingMovies TArray<UFlashMovie*>
    uint32_t flash_filename;               ///< FlashMovie.Filename FString
    uint32_t flash_pc_filename;            ///< FlashMovie.PCFilename FString
    uint32_t flash_movie_iface;            ///< FlashMovie.movie_interface pointer
    uint32_t object_name;                  ///< Object.Name FName offset
    uint32_t transition_seq;               ///< Hands.CurrentTransitionSequence struct offset
    uint32_t seq_state_names;              ///< StateTransitionSequence.StateNames TArray<FName> offset
    uint32_t seq_next_index;               ///< StateTransitionSequence.NextStateIndex int offset
    uint64_t name_zooming_in;              ///< FName of Hands.WeaponZoomingIn
    uint64_t name_zoomed_idling;           ///< FName of Hands.WeaponZoomedIdling
    uint64_t name_weapon_idling;           ///< FName of Hands.WeaponIdling
    bool has_transition_seq;               ///< whether CurrentTransitionSequence fields and state FNames resolved
    const void *controller;                ///< the class PlayerController
    const void *shock_pawn;                ///< the class ShockPawn
    const void *shock_player;              ///< the class ShockPlayer
    const void *hands_class;               ///< the class Hands
    const void *weapon;                    ///< the class PlayerWeapon
    const void *pistol;                    ///< the class Pistol
    const void *machine_gun;               ///< the class MachineGun
    const void *wrench;                    ///< the class Wrench
    const void *research_camera;           ///< the class ResearchCamera
    const void *flash_gui;                 ///< the class FlashGUIController
    const void *flash_movie;               ///< the class FlashMovie
    const void *state_zooming_in;          ///< Hands.WeaponZoomingIn
    const void *state_zoomed_idling;       ///< Hands.WeaponZoomedIdling
    const void *state_zoomed_firing;       ///< Hands.WeaponZoomedFiring
    const void *state_post_zoomed_firing;  ///< Hands.PostWeaponZoomedFiring
    const void *state_zooming_out;         ///< Hands.WeaponZoomingOut
    const void *meta;                      ///< the class of every class
};

/// frames the field of view must hold still before a press, so none lands while a zoom fades
inline constexpr uint32_t kSteadyFrames = 3;
/// milliseconds before a press that changed nothing is sent again
inline constexpr uint32_t kRetryMs = 400;
/// presses sent while held without the zoom following before the check gives up, until the button changes
inline constexpr uint32_t kMaxPresses = 8;
/// frames without a hold event, once they have come, after which the log notes the button would count as up
inline constexpr uint32_t kHoldLostFrames = 10;
/// milliseconds the check lingers with the button up when ZoomCycle is not intercepted, to cover reloads and late zooms
inline constexpr uint32_t kLingerMs = 6000;

/// which phase of Hands's zoom state machine the weapon is in
enum class ZoomPhase : uint8_t {
    unzoomed,     ///< any non-zoom state
    zooming_in,   ///< Hands.WeaponZoomingIn
    zoomed,       ///< Hands.WeaponZoomedIdling, WeaponZoomedFiring or PostWeaponZoomedFiring
    zooming_out,  ///< Hands.WeaponZoomingOut
};

/// the weapon's zoom as the check reads it
struct ZoomView {
    ZoomPhase phase;    ///< Hands's active zoom phase
    float fov;          ///< the field of view now
    float default_fov;  ///< the field of view unzoomed
};

/// the frame's check, kept from frame to frame
struct HoldState {
    float last_fov;           ///< the field of view last frame
    uint32_t steady;          ///< frames it has held still
    uint32_t last_press_ms;   ///< when the last press was sent
    uint32_t released_at_ms;  ///< when the button was released from a hold
    uint32_t presses;         ///< presses since the zoom last matched the button or the button changed
    bool pressed;             ///< a press was sent and the zoom hasn't matched since
    bool last_held;           ///< the button as the last check saw it
    bool sent;                ///< a press was sent since the button went down from rest
    bool released;            ///< the button was released since the hold started
};

/// what the frame's check decides
enum class ZoomStep : uint8_t {
    settled,  ///< the zoom matches the button
    wait,     ///< it doesn't, but a zoom is fading or a press was just sent
    press,    ///< send ZoomCycle now
    gave_up,  ///< it doesn't, and kMaxPresses presses haven't changed that
};

/// what the reticle fix does to ShockPlayer.bReticleDisabled this frame
enum class ReticleAction : uint8_t {
    none,   ///< leave bReticleDisabled alone
    set,    ///< set the bit (hide the reticle)
    clear,  ///< clear the bit the mod set (restore the reticle)
};

/// the reticle fix's ownership of ShockPlayer.bReticleDisabled, kept from frame to frame
struct ReticleState {
    bool hid;          ///< the mod set bReticleDisabled and owes clearing it
    const void *pawn;  ///< the ShockPlayer pawn on which the mod set the bit
};

/// whether cmd is a plain zoom command handled by the mod (ZoomHold, or ZoomCycle when intercept_cycle is set)
bool is_zoom_command(const wchar_t *cmd, bool intercept_cycle);

/// clamp ReticleScale from the ini into a safe range (25..200; <=0 or 100 means vanilla 100%)
int clamp_reticle_scale(int percent);

/// whether a FlashMovie's filename refers to the main PC HUD movie (HUDPC.swf or HUD.swf, not HUDRadial.swf)
bool is_hud_movie_filename(const wchar_t *filename);

/// decide whether to set or clear ShockPlayer.bReticleDisabled this frame
/// @param s ownership state updated in place
/// @param pawn the active ShockPlayer pawn, or null when none is active
/// @param want_hidden true when the player is zoomed with a weapon whose reticle should stay hidden
/// @param currently_disabled the current value of pawn->bReticleDisabled
ReticleAction reticle_step(ReticleState &s, const void *pawn, bool want_hidden, bool currently_disabled);

/// start watching the field of view afresh, as the button goes down from rest
void zoom_watch_reset(HoldState &s);

/// note that the button was released at now_ms, starting the release linger window
void zoom_mark_released(HoldState &s, uint32_t now_ms);

/// whether the check can stop: the button up, and no press or release recent enough for a reload or late zoom
/// @param now_ms a millisecond clock
bool zoom_done(const HoldState &s, bool held, uint32_t now_ms);

/// note this frame's field of view
void zoom_watch(HoldState &s, float fov);

/// whether to press ZoomCycle now: while the zoom differs from the button, once Hands isn't mid-transition
/// @param held the zoom button is down
/// @param now_ms a millisecond clock
ZoomStep zoom_step(HoldState &s, bool held, const ZoomView &v, uint32_t now_ms);

/// the weapon's zoom phase and the field of view, from the player controller through its pawn and hands
/// @return false if the chain isn't a player holding a weapon (dead, loading, no weapon equipped)
bool read_zoom(const ZoomCode &c, const ZoomFields &f, const void *controller, ZoomView *out);

/// check Hands.CurrentTransitionSequence for a pending WeaponZoomingIn (e.g. queued after a zoomed reload); when
/// cancel is true, replace it with WeaponIdling and trim the trailing WeaponZoomedIdling so the reload ends cleanly
/// in hip-fire without blending back into zoom
bool check_queued_rezoom(const ZoomFields &f, const void *hands, bool cancel);

/// look up the zoom hold's fields and Hands states by name with the game's own functions
/// @param why on failure, what didn't check out, for the log
bool zoom_lookup(const ZoomCode &c, ZoomFields *out, char *why, size_t n);

/// where zoom_runner finds the game's runner trampoline
void **zoom_runner_orig();

/// where zoom_tick finds the game's UpdateInput trampoline
void **zoom_tick_orig();

/// where flash_display finds gameswf::movie_root::display's trampoline
void **flash_display_orig();

/// start using the game's code as install found it; until then the detours only pass calls on
/// @param code the game's functions and offsets as find_zoom found them
/// @param intercept_cycle also handle plain ZoomCycle bindings as holds
/// @param hide_reticle keep the hip-fire reticle hidden while zoomed on Pistol and MachineGun
/// @param reticle_scale weapon crosshair scale in percent (100 leaves reticles untouched)
void zoom_use(const ZoomCode &code, bool intercept_cycle, bool hide_reticle = true, int reticle_scale = 100);

/// the command runner's replacement: handles ZoomHold (and ZoomCycle when enabled), passing every other binding on
void __fastcall zoom_runner(void *input, void *edx, const wchar_t *cmd, void *ar);

/// the per-frame UpdateInput replacement: calls the original poll, then runs the frame zoom check
uint32_t __fastcall zoom_tick(void *viewport, void *edx, uint32_t a1, uint32_t a2);

/// gameswf::movie_root::display's replacement: updates HUDPC ReticleHolder scale on the Flash thread before drawing
void __fastcall flash_display(void *movie, void *edx);
