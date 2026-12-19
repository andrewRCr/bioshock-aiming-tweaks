// SPDX-License-Identifier: MIT

// main.cpp: the entry point and start-up: the process check, settings and log, then installing the detours

#include <windows.h>

#include "arc-modkit/ini.h"
#include "arc-modkit/log.h"
#include "arc-modkit/version.h"
#include "core/install.h"

namespace {

constexpr const char *kVersion = "1.1.3";

HMODULE g_module;
DWORD g_loaded_at;
ActiveEvents g_active_events;

void start() {
    wchar_t exe[MAX_PATH], ini[MAX_PATH], log_path[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH);
    if (!n || n >= MAX_PATH || !is_game(exe)) return;
    if (!modkit::ini::beside_module(g_module, L".ini", ini, MAX_PATH) ||
        !modkit::ini::beside_module(g_module, L".log", log_path, MAX_PATH))
        return;
    modkit::log::Options o;
    o.path = log_path;
    o.clock = true;
    o.max_lines = 600;
    o.queued = true;
    modkit::log::open(o);
    modkit::log::line(1, "AimingTweaks %s, for BioShock 2: Legacy Edition (modkit %s)", kVersion, MODKIT_VERSION);
    if (!modkit::ini::get_int(ini, L"AimingTweaks", L"Enabled", 1)) {
        modkit::log::line(1, "disabled in the ini (Enabled=0); nothing changed");
        modkit::log::close();
        return;
    }
    const bool intercept_cycle = modkit::ini::get_int(ini, L"AimingTweaks", L"InterceptZoomCycle", 1) != 0;
    const int reticle_scale = modkit::ini::get_int(ini, L"AimingTweaks", L"ReticleScale", 100);
    const Installed in = install((uint8_t *)GetModuleHandleW(nullptr), intercept_cycle, reticle_scale);
    if (in.found)
        modkit::log::line(1, "checked the game's code %lu ms after the .asi was loaded", GetTickCount() - g_loaded_at);
    log_installed(in);
    if (in.installed) {
        g_active_events = publish_active(in);
        HMODULE pinned;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                           (LPCWSTR)(void *)start, &pinned);
        return;
    }
    modkit::log::close();
}

// self: the module, with a reference the thread owns and lets go of as it ends
DWORD WINAPI thread_main(LPVOID self) {
    start();
    FreeLibraryAndExitThread((HMODULE)self, 0);
}

}  // namespace

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        g_loaded_at = GetTickCount();
        DisableThreadLibraryCalls(module);
        HMODULE self;
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCWSTR)(void *)DllMain, &self))
            if (HANDLE t = CreateThread(nullptr, 0, thread_main, self, 0, nullptr)) CloseHandle(t);
    }
    return TRUE;
}
