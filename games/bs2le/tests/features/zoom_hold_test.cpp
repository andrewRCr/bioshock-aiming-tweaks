// SPDX-License-Identifier: MIT

// zoom_hold_test.cpp: the zoom hold's rules, command matching, object reading and UpdateInput tick (features/zoom_hold.cpp)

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

constexpr ZoomView kUnzoomed = {-1, 75.0f, 75.0f};
constexpr ZoomView kZoomed = {0, 40.0f, 75.0f};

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

void a_zoom_that_matches_the_button_is_settled() {
    HoldState s = at_rest(40.0f);
    CHECK(zoom_step(s, true, kZoomed, 1000) == ZoomStep::settled);
    s = at_rest(75.0f);
    CHECK(zoom_step(s, false, kUnzoomed, 1000) == ZoomStep::settled);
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

void no_press_while_the_view_fades() {
    HoldState s{};
    zoom_watch_reset(s);
    ZoomView v = kZoomed;
    for (int i = 0; i < 20; i++) {
        v.fov = 40.0f + i;
        zoom_watch(s, v.fov);
        CHECK(zoom_step(s, false, v, 1000 + 16 * i) == ZoomStep::wait);
    }
}

void a_press_that_changed_nothing_is_sent_again_after_the_wait() {
    HoldState s = at_rest(75.0f);
    CHECK(zoom_step(s, true, kUnzoomed, 1000) == ZoomStep::press);
    CHECK(zoom_step(s, true, kUnzoomed, 1000 + kRetryMs - 1) == ZoomStep::wait);
    CHECK(zoom_step(s, true, kUnzoomed, 1000 + kRetryMs) == ZoomStep::press);
}

void it_gives_up_while_held_but_keeps_retrying_unzoom_past_reloads() {
    HoldState s = at_rest(75.0f);
    uint32_t t = 1000;
    for (uint32_t i = 0; i < kMaxPresses; i++, t += kRetryMs)
        CHECK(zoom_step(s, true, kUnzoomed, t) == ZoomStep::press);
    CHECK(zoom_step(s, true, kUnzoomed, t) == ZoomStep::gave_up);
    // releasing with a zoomed weapon keeps retrying past kMaxPresses (e.g., long reload ignoring ZoomCycle)
    t += 11 * kRetryMs;
    for (uint32_t i = 0; i < kMaxPresses + 4; i++, t += kRetryMs)
        CHECK(zoom_step(s, false, kZoomed, t) == ZoomStep::press);
}

void release_linger_counts_from_release_not_old_press() {
    HoldState s = at_rest(75.0f);
    CHECK(zoom_step(s, true, kUnzoomed, 1000) == ZoomStep::press);
    // held well past kLingerMs, then reload drops zoom and player releases at t = 10000
    CHECK(zoom_step(s, false, kUnzoomed, 10000) == ZoomStep::settled);
    CHECK(!zoom_done(s, false, 10000));
    CHECK(!zoom_done(s, false, 10000 + kLingerMs - 1));
    CHECK(zoom_done(s, false, 10000 + kLingerMs));
}

void a_zoom_dropped_while_held_is_restored() {
    HoldState s = at_rest(40.0f);
    CHECK(zoom_step(s, true, kZoomed, 1000) == ZoomStep::settled);
    zoom_watch(s, 75.0f);
    CHECK(zoom_step(s, true, kUnzoomed, 1016) == ZoomStep::press);
}

void a_player_holding_a_weapon_reads_its_zoom() {
    reset_game();
    const ZoomFields f = fields();
    put(g_weapon, kZoomLevel, 1);
    put(g_controller, kDesiredFov, 30.0f);
    ZoomView v{};
    CHECK(read_zoom(code(), f, &g_controller, &v));
    CHECK(v.level == 1 && v.fov == 30.0f && v.default_fov == 75.0f);
}

void broken_chains_read_nothing() {
    reset_game();
    const ZoomFields f = fields();
    ZoomView v{};
    put(g_controller, kPawn, (const void *)nullptr);
    CHECK(!read_zoom(code(), f, &g_controller, &v));
    reset_game();
    put(g_hands, kHoldable, unmapped());
    CHECK(!read_zoom(code(), f, &g_controller, &v));
}

void the_lookups_find_each_field() {
    reset_game();
    ZoomFields f;
    char why[200] = "";
    CHECK(zoom_lookup(code(), &f, why, sizeof why));
    CHECK(f.pawn == kPawn && f.hands == kHands && f.holdable == kHoldable && f.zoom_level == kZoomLevel &&
          f.desired_fov == kDesiredFov && f.default_fov == kDefaultFov && f.playing_movies == kPlayingMovies &&
          f.flash_filename == kFlashFilename && f.flash_pc_filename == kFlashPcFilename &&
          f.flash_movie_iface == kFlashMovieIface);
    CHECK(f.melee_weapon == &g_melee_weapon_class && f.research_video_camera == &g_research_video_camera_class &&
          f.flash_gui == &g_flash_gui_class && f.flash_movie == &g_flash_movie_class);
    CHECK(f.has_transition_seq && f.right_hand == kRightHand && f.transition_seq == kTransitionSeq &&
          f.seq_state_names == kSeqStateNames && f.seq_next_index == kSeqNextIndex &&
          f.name_zooming_in == kNameZoomingIn && f.name_zoomed_idling == kNameZoomedIdling &&
          f.name_weapon_idling == kNameWeaponIdling);
}

void run(const wchar_t *cmd, int action) {
    put(g_input, kAction, action);
    zoom_runner(&g_input, nullptr, cmd, g_log_device);
}

void tick() {
    const uint32_t ret = zoom_tick(&g_viewport, nullptr, 1, 2);
    CHECK(ret == g_tick_ret && g_tick_a1 == 1 && g_tick_a2 == 2);
}

void use(bool intercept_cycle, int reticle_scale = 100) {
    *zoom_runner_orig() = (void *)fake_runner;
    *zoom_tick_orig() = (void *)fake_tick;
    *flash_display_orig() = (void *)fake_flash_display;
    zoom_use(code(), intercept_cycle, reticle_scale);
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
    put(g_weapon, kZoomLevel, 0);
    put(g_controller, kDesiredFov, 40.0f);
    for (uint32_t i = 0; i <= kSteadyFrames; i++) tick();
    run(L"ZoomCycle", 3);
    CHECK(g_exec_count == 2 && !wcscmp(g_execs[1], L"ZoomCycle"));
}

void the_release_unzooms_once_the_view_holds_still() {
    use(true);
    run(L"ZoomHold", 1);
    put(g_weapon, kZoomLevel, 0);
    for (int i = 0; i < 5; i++) {
        put(g_controller, kDesiredFov, 70.0f - 5 * i);
        tick();
    }
    run(L"ZoomHold", 3);
    CHECK(g_exec_count == 1);
    for (uint32_t i = 1; i < kSteadyFrames; i++) tick();
    CHECK(g_exec_count == 1);
    tick();
    CHECK(g_exec_count == 2 && !wcscmp(g_execs[1], L"ZoomCycle"));
    put(g_weapon, kZoomLevel, -1);
    put(g_controller, kDesiredFov, 75.0f);
    for (int i = 0; i < 10; i++) tick();
    CHECK(g_exec_count == 2);
}

void a_late_zoom_after_release_is_undone() {
    use(true);
    run(L"ZoomHold", 1);
    run(L"ZoomHold", 3);
    CHECK(g_exec_count == 1);
    put(g_weapon, kZoomLevel, 0);
    put(g_controller, kDesiredFov, 40.0f);
    for (uint32_t i = 0; i <= kSteadyFrames; i++) tick();
    CHECK(g_exec_count == 2 && !wcscmp(g_execs[1], L"ZoomCycle"));
}

void separate_zoom_cycle_toggle_yields_ownership_when_not_intercepting() {
    use(false);
    run(L"ZoomHold", 1);
    run(L"ZoomHold", 3);
    CHECK(g_exec_count == 1);
    // user deliberately toggles ZoomCycle on while ZoomHold is in its release linger window
    run(L"ZoomCycle", 1);
    CHECK(g_passed_count == 1);
    put(g_weapon, kZoomLevel, 0);
    put(g_controller, kDesiredFov, 40.0f);
    for (uint32_t i = 0; i <= kSteadyFrames + 2; i++) tick();
    // ZoomHold must not fight the separate toggle key
    CHECK(g_exec_count == 1);
}

void queued_post_reload_rezoom_is_cancelled_on_release_and_kept_while_held() {
    use(true);
    // simulate RightHand entering ZoomedWeaponReloading with [ZoomingOut, Reloading, ZoomingIn, ZoomedIdling]
    g_seq_names[0] = kNameZoomingOut;
    g_seq_names[1] = kNameReloading;
    g_seq_names[2] = kNameZoomingIn;
    g_seq_names[3] = kNameZoomedIdling;
    put(g_right_hand, kTransitionSeq + kSeqStateNames, (void *)g_seq_names);
    put(g_right_hand, kTransitionSeq + kSeqStateNames + 4, (int32_t)4);
    put(g_right_hand, kTransitionSeq + kSeqStateNames + 8, (int32_t)8);
    put(g_right_hand, kTransitionSeq + kSeqNextIndex, (int32_t)2);

    // while held during reload, leave WeaponZoomingIn intact and send no spurious ZoomCycle presses
    run(L"ZoomHold", 1);
    CHECK(g_exec_count == 0);
    for (int i = 0; i < 4; i++) tick();
    CHECK(g_exec_count == 0 && g_seq_names[2] == kNameZoomingIn &&
          get<int32_t>(g_right_hand, kTransitionSeq + kSeqStateNames + 4) == 4);

    // releasing mid-reload rewrites WeaponZoomingIn -> WeaponIdling and trims trailing WeaponZoomedIdling
    run(L"ZoomHold", 3);
    CHECK(g_exec_count == 0 && g_seq_names[2] == kNameWeaponIdling &&
          get<int32_t>(g_right_hand, kTransitionSeq + kSeqStateNames + 4) == 3);

    // an already-active WeaponZoomingIn (NextStateIndex past it) is not rewritten
    g_seq_names[0] = kNameZoomingIn;
    g_seq_names[1] = kNameZoomedIdling;
    put(g_right_hand, kTransitionSeq + kSeqStateNames + 4, (int32_t)2);
    put(g_right_hand, kTransitionSeq + kSeqNextIndex, (int32_t)1);
    CHECK(!check_queued_rezoom(fields(), &g_right_hand, true));
    CHECK(g_seq_names[0] == kNameZoomingIn && get<int32_t>(g_right_hand, kTransitionSeq + kSeqStateNames + 4) == 2);
}

void reticle_scale_clamping_and_hud_filename_matching() {
    CHECK(clamp_reticle_scale(100) == 100);
    CHECK(clamp_reticle_scale(0) == 100);
    CHECK(clamp_reticle_scale(10) == 25);
    CHECK(clamp_reticle_scale(60) == 60);
    CHECK(clamp_reticle_scale(250) == 200);
    CHECK(is_hud_movie_filename(L"..\\FlashMovies\\HUDPC.swf"));
    CHECK(is_hud_movie_filename(L"HUD.swf"));
    CHECK(!is_hud_movie_filename(L"..\\FlashMovies\\HUDRadial.swf"));
    CHECK(!is_hud_movie_filename(L"NoFileSpecified"));
}

void flash_display_scales_ranged_weapons_and_skips_drill_camera_and_other_movies() {
    use(true, 60);
    tick();
    flash_display(&g_radial_movie_iface, nullptr);
    CHECK(g_display_calls == 1 && g_flash_var_count == 0);

    flash_display(&g_hud_movie_iface, nullptr);
    CHECK(g_display_calls == 2 && g_flash_var_count == 2);
    CHECK(g_flash_vars[0].sprite == &g_hud_root_sprite &&
          !strcmp(g_flash_vars[0].path, "centerBox.ReticleHolder._xscale") && !strcmp(g_flash_vars[0].val, "60"));
    CHECK(g_flash_vars[1].sprite == &g_hud_root_sprite &&
          !strcmp(g_flash_vars[1].path, "centerBox.ReticleHolder._yscale") && !strcmp(g_flash_vars[1].val, "60"));

    for (int i = 0; i < 6; i++) flash_display(&g_hud_movie_iface, nullptr);
    const unsigned after_warmup = g_flash_var_count;
    flash_display(&g_hud_movie_iface, nullptr);
    CHECK(g_flash_var_count == after_warmup);

    // Drill (PlayerMeleeWeapon) restores to 100
    put(g_weapon, kClassAt, (const void *)&g_drill_class);
    tick();
    flash_display(&g_hud_movie_iface, nullptr);
    CHECK(g_flash_var_count == after_warmup + 2 && !strcmp(g_flash_vars[after_warmup].val, "100"));

    // back to ranged weapon -> 60
    put(g_weapon, kClassAt, (const void *)&g_weapon_class);
    tick();
    flash_display(&g_hud_movie_iface, nullptr);
    CHECK(g_flash_var_count == after_warmup + 4 && !strcmp(g_flash_vars[after_warmup + 2].val, "60"));

    // ResearchVideoCamera restores to 100
    put(g_weapon, kClassAt, (const void *)&g_research_video_camera_class);
    tick();
    flash_display(&g_hud_movie_iface, nullptr);
    CHECK(g_flash_var_count == after_warmup + 6 && !strcmp(g_flash_vars[after_warmup + 4].val, "100"));

    // PCFilename="NoFileSpecified" falls back to Filename="HUD.swf"
    static const wchar_t kNoFile[] = L"NoFileSpecified";
    static const wchar_t kHudFallback[] = L"..\\FlashMovies\\HUD.swf";
    put(g_hud_movie_obj, kFlashPcFilename, (const void *)kNoFile);
    put(g_hud_movie_obj, kFlashPcFilename + 4, (int32_t)(sizeof kNoFile / sizeof *kNoFile));
    put(g_hud_movie_obj, kFlashFilename, (const void *)kHudFallback);
    put(g_hud_movie_obj, kFlashFilename + 4, (int32_t)(sizeof kHudFallback / sizeof *kHudFallback));
    put(g_weapon, kClassAt, (const void *)&g_weapon_class);
    tick();
    flash_display(&g_hud_movie_iface, nullptr);
    CHECK(g_flash_var_count == after_warmup + 8 && !strcmp(g_flash_vars[after_warmup + 6].val, "60"));
}

const modkit::test::Case kCases[] = {
    CASE(command_matching_respects_intercept_setting),
    CASE(the_button_down_unzoomed_presses_at_once),
    CASE(a_zoom_that_matches_the_button_is_settled),
    CASE(a_release_waits_for_the_view_to_hold_still),
    CASE(no_press_while_the_view_fades),
    CASE(a_press_that_changed_nothing_is_sent_again_after_the_wait),
    CASE(it_gives_up_while_held_but_keeps_retrying_unzoom_past_reloads),
    CASE(release_linger_counts_from_release_not_old_press),
    CASE(a_zoom_dropped_while_held_is_restored),
    CASE(a_player_holding_a_weapon_reads_its_zoom),
    CASE(broken_chains_read_nothing),
    CASE(the_lookups_find_each_field),
    CASE(queued_post_reload_rezoom_is_cancelled_on_release_and_kept_while_held),
    CASE(tick_forwards_args_and_return_value),
    CASE(other_bindings_pass_through),
    CASE(intercept_zoom_cycle_handles_plain_zoom_cycle_as_hold),
    CASE(the_release_unzooms_once_the_view_holds_still),
    CASE(a_late_zoom_after_release_is_undone),
    CASE(separate_zoom_cycle_toggle_yields_ownership_when_not_intercepting),
    CASE(reticle_scale_clamping_and_hud_filename_matching),
    CASE(flash_display_scales_ranged_weapons_and_skips_drill_camera_and_other_movies),
};

}  // namespace

int main(int argc, char **argv) { return modkit::test::run(kCases, argc, argv); }
