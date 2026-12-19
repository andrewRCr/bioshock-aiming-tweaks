// SPDX-License-Identifier: MIT

// load_test.cpp: the built .asi loaded into a process that isn't the game, as an ASI loader loads it

#include <windows.h>

#include "../../../tests/dll_exports.h"
#include "arc-modkit/test.h"

namespace {

void path_of(const wchar_t *name, wchar_t *out) {
    wchar_t dir[MAX_PATH] = L".";
    if (const char *d = modkit::test::option("--dir")) MultiByteToWideChar(CP_ACP, 0, d, -1, dir, MAX_PATH);
    _snwprintf(out, MAX_PATH, L"%ls\\%ls", dir, name);
}

bool as_game() {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const wchar_t *name = exe;
    for (const wchar_t *p = exe; *p; p++)
        if (*p == L'\\' || *p == L'/') name = p + 1;
    return _wcsnicmp(name, L"Bioshock2HD", 11) == 0;
}

bool load_and_read_log(const char *ini_body, char *text, size_t size) {
    wchar_t ini[MAX_PATH], log[MAX_PATH], asi[MAX_PATH];
    path_of(L"BS2LE_AimingTweaks.ini", ini);
    path_of(L"BS2LE_AimingTweaks.log", log);
    path_of(L"BS2LE_AimingTweaks.asi", asi);
    DeleteFileW(log);
    DeleteFileW(ini);
    if (ini_body) {
        FILE *f = _wfopen(ini, L"wb");
        fputs(ini_body, f);
        fclose(f);
    }
    HMODULE m = LoadLibraryW(asi);
    if (!m) return false;
    FreeLibrary(m);
    bool gone = false;
    for (int i = 0; i < 250 && !gone; i++) {
        gone = !GetModuleHandleW(L"BS2LE_AimingTweaks.asi");
        if (!gone) Sleep(20);
    }
    text[0] = 0;
    if (FILE *f = _wfopen(log, L"rb")) {
        const size_t n = fread(text, 1, size - 1, f);
        text[n] = 0;
        fclose(f);
    }
    DeleteFileW(ini);
    return gone;
}

void a_program_without_the_games_code_is_refused() {
    if (!as_game()) return modkit::test::skip("run under a name the .asi takes for the game");
    char text[4096];
    CHECK(load_and_read_log(nullptr, text, sizeof text));
    CHECK(strstr(text, "AimingTweaks 1.1.3, for BioShock 2: Legacy Edition (modkit 0."));
    CHECK(strstr(text, "the game's code isn't as the mod knows it (") && strstr(text, "); nothing changed"));
    wchar_t ev_name[96];
    swprintf(ev_name, sizeof ev_name / sizeof *ev_name, L"Local\\AimingTweaks.ZoomHold.%lu",
             (unsigned long)GetCurrentProcessId());
    CHECK(!OpenEventW(SYNCHRONIZE, FALSE, ev_name));
    if (!strstr(text, "isn't as the mod knows it")) printf("      log:\n%s\n", text);
}

void enabled_0_stops_before_patching() {
    if (!as_game()) return modkit::test::skip("run under a name the .asi takes for the game");
    char text[4096];
    CHECK(load_and_read_log("[AimingTweaks]\r\nEnabled=0\r\n", text, sizeof text));
    CHECK(strstr(text, "disabled in the ini (Enabled=0); nothing changed") && !strstr(text, "the game's code"));
    wchar_t ev_name[96];
    swprintf(ev_name, sizeof ev_name / sizeof *ev_name, L"Local\\AimingTweaks.ZoomHold.%lu",
             (unsigned long)GetCurrentProcessId());
    CHECK(!OpenEventW(SYNCHRONIZE, FALSE, ev_name));
}

void another_program_gets_no_log() {
    if (as_game()) return modkit::test::skip("run under a name the .asi doesn't take for the game");
    char text[4096];
    CHECK(load_and_read_log(nullptr, text, sizeof text));
    wchar_t log[MAX_PATH];
    path_of(L"BS2LE_AimingTweaks.log", log);
    CHECK(GetFileAttributesW(log) == INVALID_FILE_ATTRIBUTES);
}

void the_asi_exports_nothing() {
    wchar_t asi[MAX_PATH];
    path_of(L"BS2LE_AimingTweaks.asi", asi);
    const long size = export_table_size(asi);
    CHECK(size == 0);
    if (size != 0) printf("      export table: %ld bytes\n", size);
}

const modkit::test::Case kCases[] = {
    CASE(a_program_without_the_games_code_is_refused),
    CASE(enabled_0_stops_before_patching),
    CASE(another_program_gets_no_log),
    CASE(the_asi_exports_nothing),
};

}  // namespace

int main(int argc, char **argv) { return modkit::test::run(kCases, argc, argv); }
