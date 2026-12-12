// SPDX-License-Identifier: MIT

// game.h: BioShock 2's code the mod hooks and reads, and how each piece is found in a build
//
// Build/Final/Bioshock2HD.exe, 32-bit, preferred base 0x10900000, ASLR on. the addresses in these comments are Steam
// builds 27295546 and 27329463 at the preferred base, for reading along in a disassembly; the mod carries none of them.
//
// the game zooms only by stepping: its ZoomCycle command zooms in a level, or out once the weapon's last level is
// reached, and a weapon switch drops the zoom on its own. the mod detours two functions, both outside the mouse-read
// block (0x11543e24):
//
// 1. the input object's command runner (0x10f9cf60): notes when a zoom binding is pressed or released, and checks the
//    zoom at once.
// 2. the window driver's per-frame input poll (UWindowsViewport::UpdateInput, 0x11542c50, 0x11d4 bytes before the
//    mouse block): runs unconditionally every frame on the game thread in both keyboard-and-mouse and controller modes,
//    giving the zoom check a frame tick without touching the mouse block.
//
// the mod reads the game's objects by the names their scripts give their fields, using the functions behind the
// engine's console GET command (0x113eb28b), so it carries no struct field offsets either.

#pragma once

#include <stddef.h>
#include <stdint.h>

namespace bs2le {

/// the executable's preferred base, for the log's addresses
inline constexpr uintptr_t kPreferredBase = 0x10900000;

/// a build the tests cover: its PE timestamp and Steam build
struct Build {
    uint32_t timestamp;    ///< the executable's PE timestamp
    uint32_t steam_build;  ///< Steam's build number
};

/// the builds the tests cover, for the log
inline constexpr Build kBuilds[] = {{0x6b187876, 27295546}, {0x6b1c6936, 27329463}};

/// UWindowsViewport::UpdateInput prologue (0x11542c50, thiscall, ret 8): runs once per frame on the game thread in both
/// keyboard-and-mouse and controller modes
inline constexpr const char *kTickAnchor =
    "55 8b ec 6a ff 68 ?? ?? ?? ?? 64 a1 00 00 00 00 50 64 89 25 00 00 00 00 81 ec 90 03 00 00 "
    "a1 ?? ?? ?? ?? 53 56 8b f1 89 45 94 57 83 be 24 02 00 00 00 74";
/// the prologue block checked by hash (0x3d bytes, stopping before the first relative call)
inline constexpr uint32_t kTickLength = 0x3d;
/// the prologue block's hash, with relocated addresses masked
inline constexpr uint64_t kTickHash = 0x3ec086306d0dc58a;
/// the 4-byte relocated addresses in the prologue: the SEH handler and the keyboard-and-mouse flag
inline constexpr uint16_t kTickMasked[] = {0x06, 0x1f};
/// the first instructions the detour moves: push ebp; mov ebp,esp; push -1; push SEH_handler (no PC-relative operands)
inline constexpr uint32_t kTickMoved = 10;

/// the command runner: a binding's commands, split on '|', each run on press, or on release or hold after OnRelease
/// or OnHold (thiscall: the binding's text and an output device)
inline constexpr const char *kRunnerAnchor =
    "8b 86 ?? ?? ?? ?? 83 f8 01 74 ?? 83 f8 03 75 ?? 8d 45 fc 68 ?? ?? ?? ?? 50 e8 ?? ?? ?? ?? 83 c4 08 85 c0 75 ?? "
    "83 be ?? ?? ?? ?? 02";
/// where the anchor starts in the runner
inline constexpr uint32_t kRunnerAnchorAt = 0x1de;
/// the runner's length, hashed whole
inline constexpr uint32_t kRunnerLength = 0x263;
/// the runner's hash
inline constexpr uint64_t kRunnerHash = 0xb77d92180404d0d2;
/// the groups its hash leaves out: globals' and strings' addresses, and calls and jumps out of it
inline constexpr uint16_t kRunnerMasked[] = {0xb,   0x19,  0x28,  0x46,  0x9c,  0xa5,  0xaa,  0xb2,  0xb7,  0xc3,
                                             0x117, 0x127, 0x12f, 0x145, 0x14b, 0x162, 0x168, 0x184, 0x18a, 0x1a1,
                                             0x1a7, 0x1c3, 0x1c9, 0x1f2, 0x1f8, 0x210, 0x216, 0x24b};
/// the runner's first instructions, which the detour moves: push ebp; mov ebp,esp; sub esp,0x208
inline constexpr uint32_t kRunnerMoved = 9;
/// the input object's viewport, read twice (4-byte offsets in the runner)
inline constexpr uint32_t kViewportAt[] = {0x70, 0x228};
/// the input action being run, read twice: 1 press, 2 hold, 3 release (4-byte offsets in the runner)
inline constexpr uint32_t kActionAt[] = {0x1e0, 0x205};
/// the viewport's actor, the player controller (a byte offset in the runner)
inline constexpr uint32_t kViewportActor = 0x76;
/// the viewport's command interface (a byte offset in the runner)
inline constexpr uint32_t kViewportExec = 0x22e;
/// that interface's Exec, as a byte offset into its table (a byte in the runner)
inline constexpr uint32_t kExecSlot = 0x237;

/// a caller of the runner that passes the engine's log as the output device; the runner is the slot at +0x124
inline constexpr const char *kLogCallerAnchor =
    "83 7d e4 00 ff 35 ?? ?? ?? ?? 8b 75 e0 0f 45 ce 8b 02 51 8b ca c7 45 fc ?? 00 00 00 ff 90 24 01 00 00";
/// the global holding the engine's log, in the anchor
inline constexpr uint32_t kLogGlobal = 6;

/// the console GET command: it finds a class by name, then a field of it by name
inline constexpr const char *kGetAnchor =
    "50 6a ff e8 ?? ?? ?? ?? 8b f0 83 c4 0c 85 f6 0f 84 ?? ?? ?? ?? 6a 01 68 00 01 00 00 8d 85 ?? ?? ?? ?? 50 8d 45 08 "
    "50 e8 ?? ?? ?? ?? 83 c4 10 85 c0 0f 84 ?? ?? ?? ?? 8d 85 ?? ?? ?? ?? 50 56 e8";
/// the call that finds a class (cdecl: any package, the name, 0)
inline constexpr uint32_t kFindClassCall = 3;
/// the call that finds a field (cdecl: the class, the name)
inline constexpr uint32_t kFindFieldCall = 0x3f;

/// the script's instance-variable opcode, which adds a field's offset to the object: the whole function
inline constexpr const char *kFieldAnchor =
    "55 8b ec 8b 55 08 56 8b 42 0c 8b 30 83 c0 08 89 42 0c 89 35 ?? ?? ?? ?? 8b 56 ?? 03 d1 89 0d";
/// its length, hashed whole
inline constexpr uint32_t kFieldLength = 0x43;
/// its hash
inline constexpr uint64_t kFieldHash = 0x0fb85e0ecb215cde;
/// the groups its hash leaves out: the globals it sets
inline constexpr uint16_t kFieldMasked[] = {0x14, 0x1f, 0x28};
/// a field's offset within its object, in the field (a byte in the function)
inline constexpr uint32_t kFieldOffset = 0x1a;

/// the script's IsA, which walks the object's class (its tail)
inline constexpr const char *kIsAAnchor =
    "ff 46 0c 8d 45 f8 50 ff 77 ?? e8 ?? ?? ?? ?? 8b 4d 0c 83 c4 08 5f 89 01 5e 8b e5 5d c2 08 00";
/// an object's class, in the object (a byte in the anchor)
inline constexpr uint32_t kObjectClass = 9;

/// the script's ClassIsChildOf, which asks the class (its tail)
inline constexpr const char *kChildOfAnchor =
    "ff 46 0c 8b 55 08 5e 85 d2 74 ?? 8b 4d fc 85 c9 74 ?? 8b 01 52 ff 90 ?? ?? ?? ?? 8b 4d 0c 89 01";
/// a class's IsChildOf (thiscall: the parent class), as a byte offset into its table (4 bytes in the anchor)
inline constexpr uint32_t kChildOfSlot = 0x17;

}  // namespace bs2le
