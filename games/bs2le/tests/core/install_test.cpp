// SPDX-License-Identifier: MIT

// install_test.cpp: finding the zoom hold's code and installing its detours (core/install.cpp) against Bioshock2HD.exe

#include <windows.h>

#include <stdlib.h>
#include <wchar.h>

#include "../../../../tests/pe_image.h"
#include "arc-modkit/check.h"
#include "arc-modkit/scan.h"
#include "arc-modkit/test.h"
#include "core/game.h"
#include "core/install.h"
#include "features/zoom_hold.h"

namespace {

using namespace bs2le;

pe_image::Image g_img;
uint8_t *g_before;

uint8_t *fresh() {
    if (!g_img.base) {
        const char *exe = modkit::test::option("--exe");
        if (!exe) {
            modkit::test::skip("no --exe given");
            return nullptr;
        }
        size_t size;
        uint8_t *file = pe_image::read_file(exe, &size);
        const bool mapped = file && pe_image::map(file, size, &g_img);
        free(file);
        if (!mapped) {
            modkit::test::check(false, "the --exe file can be read and mapped");
            return nullptr;
        }
        g_before = (uint8_t *)malloc(g_img.size);
        memcpy(g_before, g_img.base, g_img.size);
    }
    memcpy(g_img.base, g_before, g_img.size);
    return g_img.base;
}

uint32_t rva(const uint8_t *img, const void *p) { return (uint32_t)((const uint8_t *)p - img); }
uint32_t rva(const uint8_t *img, uintptr_t p) { return (uint32_t)(p - (uintptr_t)img); }

struct Expected {
    uint32_t timestamp;
    uint32_t tick, runner, flash_display, flash_set_var, find_class, find_field, log_global;
};
constexpr Expected kExpected[] = {{0x6b187876, 0xc42c50, 0x69cf60, 0xba5660, 0xbb0ab0, 0x19dd, 0x5696, 0x19605a4},
                                  {0x6b1c6936, 0xc42c50, 0x69cf60, 0xba5660, 0xbb0ab0, 0x19dd, 0x5696, 0x19605a4},
                                  {0x6b1b2546, 0xc76300, 0x6ac7c0, 0xbd7d30, 0xbe3430, 0x19dd, 0x5682, 0x19ce5e4}};

// mouse-read block in these builds: must stay untouched
constexpr uint32_t kMouseBlockRva = 0xc43e24;
constexpr uint32_t kMouseBlockSize = 0xac;

bool found_zoom(const uint8_t *img, ZoomFound *z) {
    char why[160] = "";
    const bool ok = find_zoom(img, z, why, sizeof why);
    if (!ok) printf("      not found: %s\n", why);
    return ok;
}

void refuses(uint8_t *img, const char *why_has, const char *what) {
    uint8_t *was = (uint8_t *)malloc(g_img.size);
    memcpy(was, img, g_img.size);
    const Installed in = install(img, true);
    const bool ok = !in.found && !in.installed && strstr(in.why, why_has) && !memcmp(img, was, g_img.size);
    free(was);
    modkit::test::check(ok, what);
    if (!ok) printf("      %s: found %d, installed %d, why: %s\n", what, in.found, in.installed, in.why);
}

void the_copy_is_moved_and_relocated() {
    uint8_t *img = fresh();
    if (!img) return;
    CHECK((uintptr_t)img != g_img.preferred && g_img.relocations > 1000 && g_img.other_relocations == 0);
}

void the_zoom_code_is_found_and_checks_out() {
    uint8_t *img = fresh();
    if (!img) return;
    ZoomFound z;
    CHECK(found_zoom(img, &z));
    const ZoomCode &c = z.code;
    CHECK(c.viewport == 0x690 && c.action == 0x698 && c.viewport_actor == 0x48 && c.viewport_exec == 0x44 &&
          c.viewport_flash_gui == 0x7c && c.flash_root_sprite == 0x0c && c.exec_slot == 4);
    CHECK(c.field_offset == 0x74 && c.object_class == 0x30 && c.child_of_slot == 0x12c);
    const Expected *e = nullptr;
    for (const Expected &x : kExpected)
        if (x.timestamp == modkit::pe_timestamp(img)) e = &x;
    if (!e) return modkit::test::skip("a build game.h doesn't list");
    CHECK(rva(img, z.tick) == e->tick);
    CHECK(rva(img, z.runner) == e->runner);
    CHECK(rva(img, z.flash_display) == e->flash_display && rva(img, c.flash_set_var) == e->flash_set_var);
    CHECK(rva(img, c.find_class) == e->find_class && rva(img, c.find_field) == e->find_field);
    CHECK(rva(img, c.log_global) == e->log_global);
}

void install_detours_tick_and_runner_and_leaves_mouse_block_alone() {
    uint8_t *img = fresh();
    if (!img) return;
    ZoomFound z;
    CHECK(found_zoom(img, &z));
    const Installed in = install(img, true);
    CHECK(in.found && in.installed && in.find_ms < 1000);

    // runner detour
    const uint8_t *r = z.runner;
    const uint8_t *rstub = r + 5 + (int32_t)pe_image::rd32(r + 1);
    CHECK(r[0] == 0xe9 && rstub[0] == 0xe9 &&
          rstub + 5 + (int32_t)pe_image::rd32(rstub + 1) == (const uint8_t *)zoom_runner);
    const uint8_t *rorig = (const uint8_t *)*zoom_runner_orig();
    CHECK(!memcmp(rorig, g_before + rva(img, r), kRunnerMoved));
    CHECK(rorig[kRunnerMoved] == 0xe9 &&
          rorig + kRunnerMoved + 5 + (int32_t)pe_image::rd32(rorig + kRunnerMoved + 1) == r + kRunnerMoved);

    // tick detour
    const uint8_t *t = z.tick;
    const uint8_t *tstub = t + 5 + (int32_t)pe_image::rd32(t + 1);
    CHECK(t[0] == 0xe9 && tstub[0] == 0xe9 &&
          tstub + 5 + (int32_t)pe_image::rd32(tstub + 1) == (const uint8_t *)zoom_tick);
    const uint8_t *torig = (const uint8_t *)*zoom_tick_orig();
    CHECK(!memcmp(torig, g_before + rva(img, t), kTickMoved));
    CHECK(torig[kTickMoved] == 0xe9 &&
          torig + kTickMoved + 5 + (int32_t)pe_image::rd32(torig + kTickMoved + 1) == t + kTickMoved);

    // nothing changed outside tick and runner prologues, and the mouse-read block is untouched
    const uint32_t at_tick = rva(img, t), at_runner = rva(img, r);
    size_t changed = 0, outside = 0;
    for (uint32_t i = 0; i < g_img.size; i++) {
        if (img[i] == g_before[i]) continue;
        changed++;
        outside += (i < at_tick || i >= at_tick + kTickMoved) &&
                   (i < at_runner || i >= at_runner + kRunnerMoved);
    }
    CHECK(changed > 0 && outside == 0);
    CHECK(!memcmp(img + kMouseBlockRva, g_before + kMouseBlockRva, kMouseBlockSize));
}

void install_with_reticle_scale_also_detours_flash_display() {
    uint8_t *img = fresh();
    if (!img) return;
    ZoomFound z;
    CHECK(found_zoom(img, &z));
    const Installed in = install(img, true, 65);
    CHECK(in.found && in.installed && in.reticle_scale == 65);

    const uint8_t *d = z.flash_display;
    const uint8_t *dstub = d + 5 + (int32_t)pe_image::rd32(d + 1);
    CHECK(d[0] == 0xe9 && dstub[0] == 0xe9 &&
          dstub + 5 + (int32_t)pe_image::rd32(dstub + 1) == (const uint8_t *)flash_display);
    const uint8_t *dorig = (const uint8_t *)*flash_display_orig();
    CHECK(!memcmp(dorig, g_before + rva(img, d), kFlashDisplayMoved));
    CHECK(dorig[kFlashDisplayMoved] == 0xe9 &&
          dorig + kFlashDisplayMoved + 5 + (int32_t)pe_image::rd32(dorig + kFlashDisplayMoved + 1) ==
              d + kFlashDisplayMoved);

    const uint32_t at_tick = rva(img, z.tick), at_runner = rva(img, z.runner), at_disp = rva(img, d);
    size_t changed = 0, outside = 0;
    for (uint32_t i = 0; i < g_img.size; i++) {
        if (img[i] == g_before[i]) continue;
        changed++;
        outside += (i < at_tick || i >= at_tick + kTickMoved) &&
                   (i < at_runner || i >= at_runner + kRunnerMoved) &&
                   (i < at_disp || i >= at_disp + kFlashDisplayMoved);
    }
    CHECK(changed > 0 && outside == 0);
}

void a_second_install_refuses_and_changes_nothing() {
    uint8_t *img = fresh();
    if (!img) return;
    CHECK(install(img, true).installed);
    refuses(img, "the input poll found 0 times", "a second install refuses");
}

void a_changed_tick_refuses() {
    uint8_t *img = fresh();
    if (!img) return;
    ZoomFound z;
    CHECK(found_zoom(img, &z));
    z.tick[0x2d] ^= 0x10;
    refuses(img, "the input poll has changed", "a changed tick refuses");
}

void a_changed_runner_refuses() {
    uint8_t *img = fresh();
    if (!img) return;
    ZoomFound z;
    CHECK(found_zoom(img, &z));
    z.runner[0x30] ^= 0x10;
    refuses(img, "the command runner has changed", "a changed runner refuses");
}

void a_changed_flash_set_var_refuses() {
    uint8_t *img = fresh();
    if (!img) return;
    ZoomFound z;
    CHECK(found_zoom(img, &z));
    ((uint8_t *)z.code.flash_set_var)[0x40] ^= 0x10;
    refuses(img, "Flash set_variable has changed", "a changed Flash set_variable refuses");
}

void a_duplicate_anchor_refuses() {
    uint8_t *img = fresh();
    if (!img) return;
    modkit::scan::Pattern p;
    CHECK(modkit::scan::parse(kGetAnchor, &p));
    uint32_t text, size;
    CHECK(modkit::scan::section(img, ".text", &text, &size));
    modkit::scan::Found f;
    modkit::scan::find(img + text, size, &p, 1, &f);
    CHECK(f.count == 1);
    memcpy(img + text + 0x1000, img + text + f.at, p.n);
    refuses(img, "the GET command found 2 times", "a duplicate anchor refuses");
}

void a_log_outside_the_data_refuses() {
    uint8_t *img = fresh();
    if (!img) return;
    modkit::scan::Pattern p;
    CHECK(modkit::scan::parse(kLogCallerAnchor, &p));
    uint32_t text, size;
    CHECK(modkit::scan::section(img, ".text", &text, &size));
    modkit::scan::Found f;
    modkit::scan::find(img + text, size, &p, 1, &f);
    CHECK(f.count == 1);
    const uint32_t code = (uint32_t)(uintptr_t)(img + text);
    memcpy(img + text + f.at + kLogGlobal, &code, 4);
    refuses(img, "the engine's log isn't in the game's data", "a log outside data refuses");
}

void another_timestamp_alone_still_installs() {
    uint8_t *img = fresh();
    if (!img) return;
    const uint32_t lfanew = pe_image::rd32(img + 0x3c);
    img[lfanew + 8] ^= 1;
    const Installed in = install(img, false);
    CHECK(in.found && in.installed && !in.intercept_zoom_cycle);
}

void the_games_names_are_taken() {
    CHECK(is_game(L"C:\\Steam\\steamapps\\common\\BioShock 2 Remastered\\Build\\Final\\Bioshock2HD.exe"));
    CHECK(is_game(L"Z:/x/BIOSHOCK2HD-copy.exe"));
}

void other_programs_are_not() {
    CHECK(!is_game(L"C:\\g\\Bioshock2.exe"));
    CHECK(!is_game(L"C:\\Bioshock2HD\\launcher.exe"));
}

bool event_is_signaled(const wchar_t *feature) {
    wchar_t name[96];
    swprintf(name, sizeof name / sizeof *name, L"Local\\AimingTweaks.%ls.%lu", feature,
             (unsigned long)GetCurrentProcessId());
    HANDLE h = OpenEventW(SYNCHRONIZE, FALSE, name);
    if (!h) return false;
    const bool signaled = WaitForSingleObject(h, 0) == WAIT_OBJECT_0;
    CloseHandle(h);
    return signaled;
}

void publish_active_creates_nothing_when_not_installed() {
    Installed in{};
    in.reticle_scale = 60;
    const ActiveEvents ev = publish_active(in);
    CHECK(!ev.zoom_hold && !ev.reticle_scale);
    CHECK(!event_is_signaled(L"ZoomHold") && !event_is_signaled(L"ReticleScale"));
}

void publish_active_signals_zoom_hold_only_when_reticle_scale_is_off() {
    Installed in{};
    in.installed = true;
    in.reticle_scale = 100;
    const ActiveEvents ev = publish_active(in);
    CHECK(ev.zoom_hold && !ev.reticle_scale);
    CHECK(event_is_signaled(L"ZoomHold") && !event_is_signaled(L"ReticleScale"));
    CloseHandle(ev.zoom_hold);
    CHECK(!event_is_signaled(L"ZoomHold"));
}

void publish_active_signals_both_when_reticle_scale_is_on() {
    Installed in{};
    in.installed = true;
    in.reticle_scale = 60;
    const ActiveEvents ev = publish_active(in);
    CHECK(ev.zoom_hold && ev.reticle_scale);
    CHECK(event_is_signaled(L"ZoomHold") && event_is_signaled(L"ReticleScale"));
    CloseHandle(ev.zoom_hold);
    CloseHandle(ev.reticle_scale);
    CHECK(!event_is_signaled(L"ZoomHold") && !event_is_signaled(L"ReticleScale"));
}

const modkit::test::Case kCases[] = {
    CASE(the_copy_is_moved_and_relocated),
    CASE(the_zoom_code_is_found_and_checks_out),
    CASE(install_detours_tick_and_runner_and_leaves_mouse_block_alone),
    CASE(install_with_reticle_scale_also_detours_flash_display),
    CASE(a_second_install_refuses_and_changes_nothing),
    CASE(a_changed_tick_refuses),
    CASE(a_changed_runner_refuses),
    CASE(a_changed_flash_set_var_refuses),
    CASE(a_duplicate_anchor_refuses),
    CASE(a_log_outside_the_data_refuses),
    CASE(another_timestamp_alone_still_installs),
    CASE(the_games_names_are_taken),
    CASE(other_programs_are_not),
    CASE(publish_active_creates_nothing_when_not_installed),
    CASE(publish_active_signals_zoom_hold_only_when_reticle_scale_is_off),
    CASE(publish_active_signals_both_when_reticle_scale_is_on),
};

}  // namespace

int main(int argc, char **argv) { return modkit::test::run(kCases, argc, argv); }
