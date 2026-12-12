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
          f.default_fov == kDefaultFov);
    CHECK(f.state_zooming_in == &g_state_zooming_in && f.state_zoomed_idling == &g_state_zoomed_idling &&
          f.state_zoomed_firing == &g_state_zoomed_firing &&
          f.state_post_zoomed_firing == &g_state_post_zoomed_firing &&
          f.state_zooming_out == &g_state_zooming_out);
}

void run(const wchar_t *cmd, int action) {
    put(g_input, kAction, action);
    zoom_runner(&g_input, nullptr, cmd, g_log_device);
}

void tick() {
    const uint32_t ret = zoom_tick(&g_viewport, nullptr, 1, 2);
    CHECK(ret == g_tick_ret && g_tick_a1 == 1 && g_tick_a2 == 2);
}

void use(bool intercept_cycle) {
    if (g_execed)
        while (GetTickCount() - g_last_exec_at <= kLingerMs) Sleep(20);
    *zoom_runner_orig() = (void *)fake_runner;
    *zoom_tick_orig() = (void *)fake_tick;
    zoom_use(code(), intercept_cycle);
    reset_game();
    run(L"ZoomHold", 3);
    for (int i = 0; i <= (int)kSteadyFrames; i++) tick();
    g_exec_count = g_passed_count = g_tick_calls = 0;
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

const modkit::test::Case kCases[] = {
    CASE(command_matching_respects_intercept_setting),
    CASE(the_button_down_unzoomed_presses_at_once),
    CASE(transitions_wait_before_pressing),
    CASE(a_release_waits_for_the_view_to_hold_still),
    CASE(read_zoom_maps_all_five_hands_states),
    CASE(the_lookups_find_fields_and_states),
    CASE(tick_forwards_args_and_return_value),
    CASE(other_bindings_pass_through),
    CASE(intercept_zoom_cycle_handles_plain_zoom_cycle_as_hold),
    CASE(release_during_zoom_in_waits_for_zoomed_and_steady),
};

}  // namespace

int main(int argc, char **argv) { return modkit::test::run(kCases, argc, argv); }
