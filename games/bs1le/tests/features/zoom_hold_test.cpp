// SPDX-License-Identifier: MIT

// zoom_hold_test.cpp: BS1LE zoom hold rules, state machine, command matching and UpdateInput tick

#include <windows.h>

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include "../fakes.h"
#include "arc-modkit/test.h"
#include "features/zoom_hold.h"

namespace {

using namespace fakes;

constexpr ZoomView kUnzoomed = {ZoomPhase::unzoomed, 75.0f, 75.0f};
constexpr ZoomView kZoomingIn = {ZoomPhase::zooming_in, 55.0f, 75.0f};
constexpr ZoomView kZoomed = {ZoomPhase::zoomed, 40.0f, 75.0f};
constexpr ZoomView kZoomingOut = {ZoomPhase::zooming_out, 55.0f, 75.0f};

HoldState at_rest(float fov) {
    HoldState s{};
    zoom_watch_reset(s);
    for (int i = 0; i <= (int)kSteadyFrames; i++) zoom_watch(s, fov);
    return s;
}

void command_matching_respects_intercept_setting() {
    CHECK(is_zoom_command(L"ZoomHold", false));
    CHECK(is_zoom_command(L"  zoomhold  ", false));
    CHECK(!is_zoom_command(L"ZoomHolder", true));
    CHECK(!is_zoom_command(L"ZoomCycle", false));
    CHECK(is_zoom_command(L"ZoomCycle", true));
    CHECK(is_zoom_command(L"  zoomcycle ", true));
    CHECK(!is_zoom_command(L"ZoomCycle | onRelease ZoomCycle", true));
    CHECK(!is_zoom_command(L"Fire", true));
    CHECK(!is_zoom_command(nullptr, true));
}

void the_button_down_unzoomed_presses_at_once() {
    HoldState s{};
    zoom_watch_reset(s);
    CHECK(zoom_step(s, true, kUnzoomed, 1000) == ZoomStep::press);
}

void transitions_wait_before_pressing() {
    HoldState s = at_rest(55.0f);
    CHECK(zoom_step(s, true, kZoomingIn, 1000) == ZoomStep::settled);
    CHECK(zoom_step(s, false, kZoomingIn, 1000) == ZoomStep::wait);
    CHECK(zoom_step(s, true, kZoomingOut, 1000) == ZoomStep::wait);
    CHECK(zoom_step(s, false, kZoomingOut, 1000) == ZoomStep::wait);
}

void a_release_waits_for_the_view_to_hold_still() {
    HoldState s{};
    zoom_watch_reset(s);
    zoom_watch(s, 40.0f);
    for (uint32_t i = 0; i < kSteadyFrames; i++) {
        CHECK(zoom_step(s, false, kZoomed, 1000) == ZoomStep::wait);
        zoom_watch(s, 40.0f);
    }
    CHECK(zoom_step(s, false, kZoomed, 1000) == ZoomStep::press);
}

void unzoom_retries_past_max_presses_and_linger_counts_from_release() {
    HoldState s = at_rest(75.0f);
    uint32_t t = 1000;
    for (uint32_t i = 0; i < kMaxPresses; i++, t += kRetryMs)
        CHECK(zoom_step(s, true, kUnzoomed, t) == ZoomStep::press);
    CHECK(zoom_step(s, true, kUnzoomed, t) == ZoomStep::gave_up);
    // releasing while zoomed keeps retrying past kMaxPresses (e.g., long reload)
    t += 11 * kRetryMs;
    for (uint32_t i = 0; i < kMaxPresses + 4; i++, t += kRetryMs)
        CHECK(zoom_step(s, false, kZoomed, t) == ZoomStep::press);
    // releasing after a long hold lingers kLingerMs from the release timestamp
    HoldState s2 = at_rest(75.0f);
    CHECK(zoom_step(s2, true, kUnzoomed, 1000) == ZoomStep::press);
    CHECK(zoom_step(s2, false, kUnzoomed, 10000) == ZoomStep::settled);
    CHECK(!zoom_done(s2, false, 10000));
    CHECK(!zoom_done(s2, false, 10000 + kLingerMs - 1));
    CHECK(zoom_done(s2, false, 10000 + kLingerMs));
}

void read_zoom_maps_all_five_hands_states() {
    reset_game();
    const ZoomFields f = fields();
    ZoomView v{};
    set_hands_state(&g_state_idling);
    CHECK(read_zoom(code(), f, &g_controller, &v) && v.phase == ZoomPhase::unzoomed);
    set_hands_state(&g_state_zooming_in);
    CHECK(read_zoom(code(), f, &g_controller, &v) && v.phase == ZoomPhase::zooming_in);
    set_hands_state(&g_state_zoomed_idling);
    CHECK(read_zoom(code(), f, &g_controller, &v) && v.phase == ZoomPhase::zoomed);
    set_hands_state(&g_state_zoomed_firing);
    CHECK(read_zoom(code(), f, &g_controller, &v) && v.phase == ZoomPhase::zoomed);
    set_hands_state(&g_state_post_zoomed_firing);
    CHECK(read_zoom(code(), f, &g_controller, &v) && v.phase == ZoomPhase::zoomed);
    set_hands_state(&g_state_zooming_out);
    CHECK(read_zoom(code(), f, &g_controller, &v) && v.phase == ZoomPhase::zooming_out);
}

void the_lookups_find_fields_and_states() {
    reset_game();
    ZoomFields f;
    char why[200] = "";
    CHECK(zoom_lookup(code(), &f, why, sizeof why));
    CHECK(f.pawn == kPawn && f.hands == kHands && f.holdable == kHoldable && f.desired_fov == kDesiredFov &&
          f.default_fov == kDefaultFov && f.reticle_disabled == kReticleDisabled &&
          f.reticle_disabled_mask == kReticleDisabledMask);
    CHECK(f.shock_player == &g_shock_player_class && f.pistol == &g_pistol_class &&
          f.machine_gun == &g_machine_gun_class && f.wrench == &g_wrench_class &&
          f.research_camera == &g_research_camera_class && f.flash_gui == &g_flash_gui_class &&
          f.flash_movie == &g_flash_movie_class);
    CHECK(f.playing_movies == kPlayingMovies && f.flash_filename == kFlashFilename &&
          f.flash_pc_filename == kFlashPcFilename && f.flash_movie_iface == kFlashMovieIface);
    CHECK(f.state_zooming_in == &g_state_zooming_in && f.state_zoomed_idling == &g_state_zoomed_idling &&
          f.state_zoomed_firing == &g_state_zoomed_firing &&
          f.state_post_zoomed_firing == &g_state_post_zoomed_firing &&
          f.state_zooming_out == &g_state_zooming_out);
    CHECK(f.has_transition_seq && f.transition_seq == kTransitionSeq && f.seq_state_names == kSeqStateNames &&
          f.seq_next_index == kSeqNextIndex && f.name_zooming_in == kNameZoomingIn &&
          f.name_zoomed_idling == kNameZoomedIdling && f.name_weapon_idling == kNameWeaponIdling);
}

void run(const wchar_t *cmd, int action) {
    put(g_input, kAction, action);
    zoom_runner(&g_input, nullptr, cmd, g_log_device);
}

void tick() {
    const uint32_t ret = zoom_tick(&g_viewport, nullptr, 1, 2);
    CHECK(ret == g_tick_ret && g_tick_a1 == 1 && g_tick_a2 == 2);
}

void use(bool intercept_cycle, bool hide_reticle = true, int reticle_scale = 100) {
    *zoom_runner_orig() = (void *)fake_runner;
    *zoom_tick_orig() = (void *)fake_tick;
    *flash_display_orig() = (void *)fake_flash_display;
    zoom_use(code(), intercept_cycle, hide_reticle, reticle_scale);
    reset_game();
    run(L"ZoomHold", 3);
    for (int i = 0; i <= (int)kSteadyFrames; i++) tick();
    g_exec_count = g_passed_count = g_tick_calls = g_display_calls = g_flash_var_count = 0;
}

void tick_forwards_args_and_return_value() {
    use(true);
    g_tick_ret = 0xdeadbeef;
    const uint32_t ret = zoom_tick(&g_viewport, nullptr, 0x11, 0x22);
    CHECK(ret == 0xdeadbeef && g_tick_calls == 1 && g_tick_a1 == 0x11 && g_tick_a2 == 0x22);
    g_tick_ret = 0x12345678;
}

void other_bindings_pass_through() {
    use(false);
    run(L"ZoomCycle", 1);
    run(L"ZoomCycle | OnRelease ZoomCycle", 1);
    run(L"ZoomHolder", 1);
    CHECK(g_passed_count == 3 && g_exec_count == 0);
}

void intercept_zoom_cycle_handles_plain_zoom_cycle_as_hold() {
    use(true);
    run(L"ZoomCycle", 1);
    CHECK(g_passed_count == 0 && g_exec_count == 1 && !wcscmp(g_execs[0], L"ZoomCycle"));
    set_hands_state(&g_state_zoomed_idling);
    put(g_controller, kDesiredFov, 40.0f);
    for (uint32_t i = 0; i <= kSteadyFrames; i++) tick();
    run(L"ZoomCycle", 3);
    CHECK(g_exec_count == 2 && !wcscmp(g_execs[1], L"ZoomCycle"));
}

void release_during_zoom_in_waits_for_zoomed_and_steady() {
    use(true);
    run(L"ZoomHold", 1);
    set_hands_state(&g_state_zooming_in);
    put(g_controller, kDesiredFov, 55.0f);
    tick();
    run(L"ZoomHold", 3);
    CHECK(g_exec_count == 1);
    for (int i = 0; i < 5; i++) tick();
    CHECK(g_exec_count == 1);
    set_hands_state(&g_state_zoomed_idling);
    put(g_controller, kDesiredFov, 40.0f);
    for (uint32_t i = 0; i < kSteadyFrames; i++) tick();
    CHECK(g_exec_count == 1);
    tick();
    CHECK(g_exec_count == 2 && !wcscmp(g_execs[1], L"ZoomCycle"));
}

void separate_zoom_cycle_toggle_yields_ownership_when_not_intercepting() {
    use(false);
    run(L"ZoomHold", 1);
    run(L"ZoomHold", 3);
    CHECK(g_exec_count == 1);
    run(L"ZoomCycle", 1);
    CHECK(g_passed_count == 1);
    set_hands_state(&g_state_zoomed_idling);
    put(g_controller, kDesiredFov, 40.0f);
    for (uint32_t i = 0; i <= kSteadyFrames + 2; i++) tick();
    CHECK(g_exec_count == 1);
}

void queued_post_reload_rezoom_is_cancelled_on_release_and_kept_while_held() {
    use(true);
    g_seq_names[0] = kNameZoomingOut;
    g_seq_names[1] = kNameReloading;
    g_seq_names[2] = kNameZoomingIn;
    g_seq_names[3] = kNameZoomedIdling;
    put(g_hands, kTransitionSeq + kSeqStateNames, (void *)g_seq_names);
    put(g_hands, kTransitionSeq + kSeqStateNames + 4, (int32_t)4);
    put(g_hands, kTransitionSeq + kSeqStateNames + 8, (int32_t)8);
    put(g_hands, kTransitionSeq + kSeqNextIndex, (int32_t)2);

    run(L"ZoomHold", 1);
    CHECK(g_exec_count == 0);
    for (int i = 0; i < 4; i++) tick();
    CHECK(g_exec_count == 0 && g_seq_names[2] == kNameZoomingIn &&
          get<int32_t>(g_hands, kTransitionSeq + kSeqStateNames + 4) == 4);

    run(L"ZoomHold", 3);
    CHECK(g_exec_count == 0 && g_seq_names[2] == kNameWeaponIdling &&
          get<int32_t>(g_hands, kTransitionSeq + kSeqStateNames + 4) == 3);

    g_seq_names[0] = kNameZoomingIn;
    g_seq_names[1] = kNameZoomedIdling;
    put(g_hands, kTransitionSeq + kSeqStateNames + 4, (int32_t)2);
    put(g_hands, kTransitionSeq + kSeqNextIndex, (int32_t)1);
    CHECK(!check_queued_rezoom(fields(), &g_hands, true));
    CHECK(g_seq_names[0] == kNameZoomingIn && get<int32_t>(g_hands, kTransitionSeq + kSeqStateNames + 4) == 2);
}

void reticle_step_tracks_ownership_and_preserves_external_hide() {
    ReticleState s{};
    const int p1 = 1, p2 = 2;
    CHECK(reticle_step(s, &p1, false, false) == ReticleAction::none);
    CHECK(reticle_step(s, &p1, true, false) == ReticleAction::set && s.hid && s.pawn == &p1);
    CHECK(reticle_step(s, &p1, true, true) == ReticleAction::none && s.hid);
    // game script cleared the bit mid-zoom: re-set it
    CHECK(reticle_step(s, &p1, true, false) == ReticleAction::set && s.hid);
    CHECK(reticle_step(s, &p1, false, true) == ReticleAction::clear && !s.hid && !s.pawn);
    CHECK(reticle_step(s, &p1, false, false) == ReticleAction::none);

    // cutscene already hid the reticle: never take ownership or clear it on unzoom
    CHECK(reticle_step(s, &p1, true, true) == ReticleAction::none && !s.hid);
    CHECK(reticle_step(s, &p1, false, true) == ReticleAction::none && !s.hid);

    // pawn change or null pawn drops ownership without clearing a stale pawn
    CHECK(reticle_step(s, &p1, true, false) == ReticleAction::set && s.hid);
    CHECK(reticle_step(s, &p2, false, true) == ReticleAction::none && !s.hid && !s.pawn);
    CHECK(reticle_step(s, &p1, true, false) == ReticleAction::set && s.hid);
    CHECK(reticle_step(s, nullptr, false, true) == ReticleAction::none && !s.hid && !s.pawn);
}

void tick_hides_reticle_for_pistol_and_machine_gun_without_runner() {
    *zoom_runner_orig() = (void *)fake_runner;
    *zoom_tick_orig() = (void *)fake_tick;
    zoom_use(code(), false, true);
    reset_game();
    // neighboring bits in the same word must survive untouched
    const uint32_t neighbors = 0x15u;
    put(g_pawn, kReticleDisabled, neighbors);

    tick();
    CHECK(get<uint32_t>(g_pawn, kReticleDisabled) == neighbors);

    set_hands_state(&g_state_zooming_in);
    tick();
    CHECK(get<uint32_t>(g_pawn, kReticleDisabled) == (neighbors | kReticleDisabledMask));

    set_hands_state(&g_state_zoomed_idling);
    tick();
    CHECK(get<uint32_t>(g_pawn, kReticleDisabled) == (neighbors | kReticleDisabledMask));

    set_hands_state(&g_state_idling);
    tick();
    CHECK(get<uint32_t>(g_pawn, kReticleDisabled) == neighbors);

    // MachineGun hides too, and switching to a non-weapon mid-zoom restores immediately
    put(g_weapon, kClassAt, (const void *)&g_machine_gun_class);
    set_hands_state(&g_state_zoomed_firing);
    tick();
    CHECK(get<uint32_t>(g_pawn, kReticleDisabled) == (neighbors | kReticleDisabledMask));

    put(g_weapon, kClassAt, (const void *)&g_other_class);
    tick();
    CHECK(get<uint32_t>(g_pawn, kReticleDisabled) == neighbors);
}

void crossbow_cutscene_pawn_swap_and_setting_off_leave_reticle_alone() {
    use(true, true);
    // Crossbow keeps its reticle while zoomed
    put(g_weapon, kClassAt, (const void *)&g_crossbow_class);
    set_hands_state(&g_state_zoomed_idling);
    tick();
    CHECK((get<uint32_t>(g_pawn, kReticleDisabled) & kReticleDisabledMask) == 0);

    // pre-existing cutscene bReticleDisabled stays set after zooming with Pistol
    put(g_weapon, kClassAt, (const void *)&g_pistol_class);
    put(g_pawn, kReticleDisabled, kReticleDisabledMask);
    set_hands_state(&g_state_zoomed_idling);
    tick();
    CHECK((get<uint32_t>(g_pawn, kReticleDisabled) & kReticleDisabledMask) != 0);
    set_hands_state(&g_state_idling);
    tick();
    CHECK((get<uint32_t>(g_pawn, kReticleDisabled) & kReticleDisabledMask) != 0);

    // pawn swap while zoomed never writes back to the old pawn
    put(g_pawn, kReticleDisabled, 0u);
    set_hands_state(&g_state_zoomed_idling);
    tick();
    CHECK((get<uint32_t>(g_pawn, kReticleDisabled) & kReticleDisabledMask) != 0);
    put(g_controller, kPawn, (const void *)&g_pawn2);
    set_hands_state(&g_state_idling);
    tick();
    CHECK((get<uint32_t>(g_pawn, kReticleDisabled) & kReticleDisabledMask) != 0);
    CHECK((get<uint32_t>(g_pawn2, kReticleDisabled) & kReticleDisabledMask) == 0);

    // HideZoomedReticle=0 leaves bReticleDisabled untouched even on Pistol
    use(true, false);
    set_hands_state(&g_state_zoomed_idling);
    tick();
    CHECK((get<uint32_t>(g_pawn, kReticleDisabled) & kReticleDisabledMask) == 0);
}

void reticle_scale_clamping_and_hud_filename_matching() {
    CHECK(clamp_reticle_scale(100) == 100);
    CHECK(clamp_reticle_scale(0) == 100);
    CHECK(clamp_reticle_scale(-5) == 100);
    CHECK(clamp_reticle_scale(10) == 25);
    CHECK(clamp_reticle_scale(65) == 65);
    CHECK(clamp_reticle_scale(250) == 200);
    CHECK(is_hud_movie_filename(L"..\\FlashMovies\\HUDPC.swf"));
    CHECK(is_hud_movie_filename(L"HUD.swf"));
    CHECK(is_hud_movie_filename(L"hudpc"));
    CHECK(!is_hud_movie_filename(L"..\\FlashMovies\\HUDRadial.swf"));
    CHECK(!is_hud_movie_filename(L"..\\FlashMovies\\PausePC.swf"));
    CHECK(!is_hud_movie_filename(nullptr));
}

void flash_display_scales_ranged_weapons_and_skips_excluded_and_other_movies() {
    use(true, false, 65);
    // Pistol is equipped -> tick publishes HUDPC movie_interface and scale 65
    tick();
    // non-HUD movie (HUDRadial) must not receive set_variable
    flash_display(&g_radial_movie_iface, nullptr);
    CHECK(g_display_calls == 1 && g_flash_var_count == 0);

    // HUDPC receives _xscale and _yscale = "65" on its root sprite_instance
    flash_display(&g_hud_movie_iface, nullptr);
    CHECK(g_display_calls == 2 && g_flash_var_count == 2);
    CHECK(g_flash_vars[0].movie == &g_hud_root_sprite &&
          !strcmp(g_flash_vars[0].path, "centerBox.ReticleHolder._xscale") && !strcmp(g_flash_vars[0].val, "65"));
    CHECK(g_flash_vars[1].movie == &g_hud_root_sprite &&
          !strcmp(g_flash_vars[1].path, "centerBox.ReticleHolder._yscale") && !strcmp(g_flash_vars[1].val, "65"));

    // exhaust the initial 5-frame warmup retries, then verify steady frames make 0 set_variable calls
    for (int i = 0; i < 6; i++) flash_display(&g_hud_movie_iface, nullptr);
    const unsigned after_warmup = g_flash_var_count;
    flash_display(&g_hud_movie_iface, nullptr);
    CHECK(g_flash_var_count == after_warmup);

    // switching to ResearchCamera restores scale to 100
    put(g_weapon, kClassAt, (const void *)&g_research_camera_class);
    tick();
    flash_display(&g_hud_movie_iface, nullptr);
    CHECK(g_flash_var_count == after_warmup + 2);
    CHECK(!strcmp(g_flash_vars[after_warmup].val, "100") && !strcmp(g_flash_vars[after_warmup + 1].val, "100"));

    // switching to Crossbow scales back to 65
    put(g_weapon, kClassAt, (const void *)&g_crossbow_class);
    tick();
    flash_display(&g_hud_movie_iface, nullptr);
    CHECK(g_flash_var_count == after_warmup + 4);
    CHECK(!strcmp(g_flash_vars[after_warmup + 2].val, "65") && !strcmp(g_flash_vars[after_warmup + 3].val, "65"));

    // Wrench and Plasmid (non-weapon) restore to 100
    put(g_weapon, kClassAt, (const void *)&g_wrench_class);
    tick();
    flash_display(&g_hud_movie_iface, nullptr);
    CHECK(g_flash_var_count == after_warmup + 6);
    CHECK(!strcmp(g_flash_vars[after_warmup + 4].val, "100"));

    put(g_weapon, kClassAt, (const void *)&g_pistol_class);
    tick();
    flash_display(&g_hud_movie_iface, nullptr);
    CHECK(!strcmp(g_flash_vars[after_warmup + 6].val, "65"));

    put(g_weapon, kClassAt, (const void *)&g_other_class);
    tick();
    flash_display(&g_hud_movie_iface, nullptr);
    CHECK(!strcmp(g_flash_vars[after_warmup + 8].val, "100"));

    // PCFilename="NoFileSpecified" must fall back to Filename="HUD.swf"
    static const wchar_t kNoFile[] = L"NoFileSpecified";
    static const wchar_t kHudFallback[] = L"..\\FlashMovies\\HUD.swf";
    put(g_hud_movie_obj, kFlashPcFilename, (const void *)kNoFile);
    put(g_hud_movie_obj, kFlashPcFilename + 4, (int32_t)(sizeof kNoFile / sizeof *kNoFile));
    put(g_hud_movie_obj, kFlashFilename, (const void *)kHudFallback);
    put(g_hud_movie_obj, kFlashFilename + 4, (int32_t)(sizeof kHudFallback / sizeof *kHudFallback));
    put(g_weapon, kClassAt, (const void *)&g_pistol_class);
    tick();
    flash_display(&g_hud_movie_iface, nullptr);
    CHECK(!strcmp(g_flash_vars[after_warmup + 10].val, "65"));

    // if viewport + viewport_flash_gui is null, StaticFindObject(FlashMovie, -1, L"HUD", 0) still finds HUD
    put(g_viewport, kViewportFlashGui, (const void *)nullptr);
    put(g_weapon, kClassAt, (const void *)&g_wrench_class);
    tick();
    flash_display(&g_hud_movie_iface, nullptr);
    CHECK(!strcmp(g_flash_vars[after_warmup + 12].val, "100"));
}

const modkit::test::Case kCases[] = {
    CASE(command_matching_respects_intercept_setting),
    CASE(the_button_down_unzoomed_presses_at_once),
    CASE(transitions_wait_before_pressing),
    CASE(a_release_waits_for_the_view_to_hold_still),
    CASE(unzoom_retries_past_max_presses_and_linger_counts_from_release),
    CASE(read_zoom_maps_all_five_hands_states),
    CASE(the_lookups_find_fields_and_states),
    CASE(queued_post_reload_rezoom_is_cancelled_on_release_and_kept_while_held),
    CASE(tick_forwards_args_and_return_value),
    CASE(other_bindings_pass_through),
    CASE(intercept_zoom_cycle_handles_plain_zoom_cycle_as_hold),
    CASE(release_during_zoom_in_waits_for_zoomed_and_steady),
    CASE(separate_zoom_cycle_toggle_yields_ownership_when_not_intercepting),
    CASE(reticle_step_tracks_ownership_and_preserves_external_hide),
    CASE(tick_hides_reticle_for_pistol_and_machine_gun_without_runner),
    CASE(crossbow_cutscene_pawn_swap_and_setting_off_leave_reticle_alone),
    CASE(reticle_scale_clamping_and_hud_filename_matching),
    CASE(flash_display_scales_ranged_weapons_and_skips_excluded_and_other_movies),
};

}  // namespace

int main(int argc, char **argv) { return modkit::test::run(kCases, argc, argv); }
