// SPDX-License-Identifier: MIT

// install.cpp: which process is the game, finding the zoom hold's code in its build, and installing its detours

#include "core/install.h"

#include <windows.h>

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include "arc-modkit/check.h"
#include "arc-modkit/hook.h"
#include "arc-modkit/log.h"
#include "arc-modkit/scan.h"
#include "core/game.h"

using namespace bs2le;

namespace {

bool fail(char *why, size_t n, const char *format, ...) {
    va_list args;
    va_start(args, format);
    vsnprintf(why, n, format, args);
    va_end(args);
    return false;
}

uint32_t u32_at(const uint8_t *p) {
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}

// the one place in the code that anchor matches
const uint8_t *find_once(const uint8_t *text, uint32_t text_size, const char *anchor, const char *what, char *why,
                         size_t n) {
    modkit::scan::Pattern pattern;
    if (!modkit::scan::parse(anchor, &pattern)) return fail(why, n, "%s's anchor can't be read", what), nullptr;
    modkit::scan::Found found;
    modkit::scan::find(text, text_size, &pattern, 1, &found);
    if (found.count != 1) return fail(why, n, "%s found %u times", what, (unsigned)found.count), nullptr;
    if (found.at + 0x40 > text_size) return fail(why, n, "%s runs out of the code", what), nullptr;
    return text + found.at;
}

// the function a rel32 call at p calls, if it lies in the code
uintptr_t call_target(const uint8_t *p, const uint8_t *text, uint32_t text_size) {
    if (p[0] != 0xe8) return 0;
    const uint8_t *to = p + 5 + (int32_t)u32_at(p + 1);
    return to >= text && to < text + text_size ? (uintptr_t)to : 0;
}

// a function found by its anchor at anchor_at, its hash checked
const uint8_t *checked_function(const uint8_t *text, uint32_t text_size, const char *anchor, uint32_t anchor_at,
                                uint32_t length, uint64_t hash, const uint16_t *masked, size_t masked_count,
                                const char *what, char *why, size_t n) {
    const uint8_t *a = find_once(text, text_size, anchor, what, why, n);
    if (!a) return nullptr;
    if ((uint32_t)(a - text) < anchor_at || (uint32_t)(a - text) - anchor_at + length > text_size)
        return fail(why, n, "%s runs out of the code", what), nullptr;
    const uint8_t *f = a - anchor_at;
    if (modkit::scan::masked_hash(f, length, masked, masked_count) != hash)
        return fail(why, n, "%s has changed", what), nullptr;
    return f;
}

// an offset the code holds in two places
template <size_t N>
bool one_offset(const uint8_t *code, const uint32_t (&at)[N], uint32_t *out, char *why, size_t n, const char *what) {
    for (size_t i = 0; i < N; i++) {
        const uint32_t v = u32_at(code + at[i]);
        if (v >= 0x10000 || v % 4) return fail(why, n, "%s, read at +%#x, is an unlikely offset (%#x)", what, at[i], v);
        if (i && v != *out) return fail(why, n, "%s differs between +%#x and +%#x", what, at[0], at[i]);
        *out = v;
    }
    return true;
}

// a signaled manual-reset named event scoped to this process, so other modules can detect an active feature
void *create_feature_event(const wchar_t *feature) {
    wchar_t name[96];
    const int n = swprintf(name, sizeof name / sizeof *name, L"Local\\AimingTweaks.%ls.%lu", feature,
                           (unsigned long)GetCurrentProcessId());
    if (n <= 0 || (size_t)n >= sizeof name / sizeof *name) return nullptr;
    return CreateEventW(nullptr, TRUE, TRUE, name);
}

}  // namespace

bool is_game(const wchar_t *exe_path) {
    const wchar_t *name = exe_path;
    for (const wchar_t *p = exe_path; *p; p++)
        if (*p == L'\\' || *p == L'/') name = p + 1;
    return _wcsnicmp(name, L"Bioshock2HD", 11) == 0;
}

bool find_zoom(const uint8_t *base, ZoomFound *out, char *why, size_t n) {
    *out = {};
    uint32_t text_rva, text_size, data_rva, data_size;
    if (!modkit::scan::section(base, ".text", &text_rva, &text_size) ||
        !modkit::scan::section(base, ".data", &data_rva, &data_size))
        return fail(why, n, "no code or data section");
    const uint8_t *text = base + text_rva, *data = base + data_rva;
    ZoomCode &c = out->code;

    const uint8_t *tick = checked_function(text, text_size, kTickAnchor, 0, kTickLength, kTickHash, kTickMasked,
                                           sizeof kTickMasked / sizeof *kTickMasked, "the input poll", why, n);
    if (!tick) return false;

    const uint8_t *runner = checked_function(text, text_size, kRunnerAnchor, kRunnerAnchorAt, kRunnerLength,
                                             kRunnerHash, kRunnerMasked, sizeof kRunnerMasked / sizeof *kRunnerMasked,
                                             "the command runner", why, n);
    if (!runner || !one_offset(runner, kViewportAt, &c.viewport, why, n, "the input's viewport") ||
        !one_offset(runner, kActionAt, &c.action, why, n, "the input's action"))
        return false;
    c.viewport_actor = runner[kViewportActor];
    c.viewport_exec = runner[kViewportExec];
    c.exec_slot = runner[kExecSlot];

    const uint8_t *log_caller = find_once(text, text_size, kLogCallerAnchor, "the log's caller", why, n);
    if (!log_caller) return false;
    c.log_global = u32_at(log_caller + kLogGlobal);
    if (c.log_global < (uintptr_t)data || c.log_global + 4 > (uintptr_t)(data + data_size))
        return fail(why, n, "the engine's log isn't in the game's data");

    const uint8_t *get = find_once(text, text_size, kGetAnchor, "the GET command", why, n);
    if (!get) return false;
    c.find_class = call_target(get + kFindClassCall, text, text_size);
    c.find_field = call_target(get + kFindFieldCall, text, text_size);
    if (!c.find_class || !c.find_field) return fail(why, n, "the GET command's calls don't lead into the code");
    // FindClass is a thin wrapper around UObject::StaticFindObject; follow its thunk if present and extract that call
    const uint8_t *fc = (const uint8_t *)c.find_class;
    if (fc + 5 <= text + text_size && fc[0] == 0xe9) {
        const uint8_t *target = fc + 5 + (int32_t)u32_at(fc + 1);
        if (target >= text && target < text + text_size) fc = target;
    }
    for (uint32_t off = 0; off < 0x40 && fc + off + sizeof kFindObjectCallPrefix + 4 <= text + text_size; off++) {
        if (memcmp(fc + off, kFindObjectCallPrefix, sizeof kFindObjectCallPrefix) == 0) {
            c.find_object = call_target(fc + off + sizeof kFindObjectCallPrefix - 1, text, text_size);
            break;
        }
    }
    if (!c.find_object) return fail(why, n, "FindClass's StaticFindObject call wasn't found");

    const uint8_t *field = checked_function(text, text_size, kFieldAnchor, 0, kFieldLength, kFieldHash, kFieldMasked,
                                            sizeof kFieldMasked / sizeof *kFieldMasked, "the field opcode", why, n);
    if (!field) return false;
    c.field_offset = field[kFieldOffset];

    const uint8_t *is_a = find_once(text, text_size, kIsAAnchor, "IsA", why, n);
    const uint8_t *child_of = is_a ? find_once(text, text_size, kChildOfAnchor, "ClassIsChildOf", why, n) : nullptr;
    if (!child_of) return false;
    c.object_class = is_a[kObjectClass];
    c.child_of_slot = u32_at(child_of + kChildOfSlot);
    if (c.child_of_slot >= 0x1000 || c.child_of_slot % 4)
        return fail(why, n, "IsChildOf's place in a class's table is unlikely (%#x)", (unsigned)c.child_of_slot);

    const uint8_t *flash_gui = checked_function(text, text_size, kFlashGuiAnchor, kFlashGuiAnchorAt, kFlashGuiLength,
                                                kFlashGuiHash, nullptr, 0, "GetFlashGUIController", why, n);
    if (!flash_gui) return false;
    c.viewport_flash_gui = flash_gui[kViewportFlashGui];
    if (c.viewport_flash_gui % 4)
        return fail(why, n, "the viewport's Flash controller offset is unlikely (%#x)", (unsigned)c.viewport_flash_gui);

    const uint8_t *flash_display = checked_function(text, text_size, kFlashDisplayAnchor, 0, kFlashDisplayLength,
                                                    kFlashDisplayHash, nullptr, 0, "Flash display", why, n);
    if (!flash_display) return false;
    c.flash_root_sprite = flash_display[kFlashRootSprite];
    if (c.flash_root_sprite % 4)
        return fail(why, n, "Flash root sprite offset is unlikely (%#x)", (unsigned)c.flash_root_sprite);

    const uint8_t *flash_set_var = checked_function(
        text, text_size, kFlashSetVarAnchor, kFlashSetVarAnchorAt, kFlashSetVarLength, kFlashSetVarHash,
        kFlashSetVarMasked, sizeof kFlashSetVarMasked / sizeof *kFlashSetVarMasked, "Flash set_variable", why, n);
    if (!flash_set_var) return false;
    c.flash_set_var = (uintptr_t)flash_set_var;

    out->tick = (uint8_t *)tick;
    out->runner = (uint8_t *)runner;
    out->flash_display = (uint8_t *)flash_display;
    return true;
}

Installed install(uint8_t *base, bool intercept_zoom_cycle, int reticle_scale) {
    Installed in{};
    in.timestamp = modkit::pe_timestamp(base);
    in.intercept_zoom_cycle = intercept_zoom_cycle;
    in.reticle_scale = clamp_reticle_scale(reticle_scale);
    LARGE_INTEGER t0, t1, hz;
    QueryPerformanceCounter(&t0);
    ZoomFound zoom;
    in.found = find_zoom(base, &zoom, in.why, sizeof in.why);
    QueryPerformanceCounter(&t1);
    QueryPerformanceFrequency(&hz);
    in.find_ms = (uint32_t)((t1.QuadPart - t0.QuadPart) * 1000 / hz.QuadPart);
    if (!in.found) return in;

    // all detours pass everything on until zoom_use activates them
    if (!modkit::detour(zoom.runner, kRunnerMoved, (const void *)zoom_runner, zoom_runner_orig())) {
        snprintf(in.why, sizeof in.why, "the command runner couldn't be detoured");
        return in;
    }
    if (!modkit::detour(zoom.tick, kTickMoved, (const void *)zoom_tick, zoom_tick_orig())) {
        snprintf(in.why, sizeof in.why, "the input poll couldn't be detoured");
        return in;
    }
    if (in.reticle_scale != 100 &&
        !modkit::detour(zoom.flash_display, kFlashDisplayMoved, (const void *)flash_display, flash_display_orig())) {
        snprintf(in.why, sizeof in.why, "Flash display couldn't be detoured");
        return in;
    }
    zoom_use(zoom.code, intercept_zoom_cycle, in.reticle_scale);
    in.installed = true;
    return in;
}

void log_installed(const Installed &in) {
    if (!in.found) {
        modkit::log::line(1, "the game's code isn't as the mod knows it (%s; PE timestamp %08x); nothing changed",
                          in.why, in.timestamp);
    } else if (!in.installed) {
        modkit::log::line(1, "couldn't install hooks (%s); nothing changed", in.why);
    } else {
        const Build *b = nullptr;
        for (const Build &k : kBuilds)
            if (k.timestamp == in.timestamp) b = &k;
        char build[96];
        if (!b)
            snprintf(build, sizeof build, "a build the tests don't cover (PE timestamp %08x)", in.timestamp);
        else
            snprintf(build, sizeof build, "Steam build %u", (unsigned)b->steam_build);
        char scale[32] = "";
        if (in.reticle_scale != 100) snprintf(scale, sizeof scale, ", reticle scale %d%%", in.reticle_scale);
        modkit::log::line(1, "found the game's code in %u ms, %s: aiming tweaks ready (%s%s)", (unsigned)in.find_ms,
                          build, in.intercept_zoom_cycle ? "ZoomHold and ZoomCycle" : "ZoomHold only", scale);
    }
}

ActiveEvents publish_active(const Installed &in) {
    ActiveEvents ev{};
    if (!in.installed) return ev;
    ev.zoom_hold = create_feature_event(L"ZoomHold");
    if (in.reticle_scale != 100) ev.reticle_scale = create_feature_event(L"ReticleScale");
    return ev;
}
