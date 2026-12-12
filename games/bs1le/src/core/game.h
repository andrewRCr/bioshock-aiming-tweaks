// SPDX-License-Identifier: MIT

// game.h: BioShock's code the mod hooks and reads, and how each piece is found in a build
//
// Build/Final/BioshockHD.exe, 32-bit, preferred base 0x10900000, ASLR on. the addresses in these comments are Steam
// build 27327739 at the preferred base, for reading along in a disassembly; the mod carries none of them.
//
// the mod detours two functions, both outside the mouse-read block (0x1114646e):
//
// 1. the input object's command runner (0x10f0fd70): notes when a zoom binding is pressed or released, and checks the
//    zoom at once.
// 2. the window driver's per-frame input poll (UWindowsViewport::UpdateInput, 0x11145380, 0x10ee bytes before the
//    mouse block): runs unconditionally every frame on the game thread in both keyboard-and-mouse and controller modes.

#pragma once

#include <stddef.h>
#include <stdint.h>

namespace bs1le {

/// the executable's preferred base, for the log's addresses
inline constexpr uintptr_t kPreferredBase = 0x10900000;

/// a build the tests cover: its PE timestamp and Steam build
struct Build {
    uint32_t timestamp;    ///< the executable's PE timestamp
    uint32_t steam_build;  ///< Steam's build number
};

/// the builds the tests cover, for the log
inline constexpr Build kBuilds[] = {{0x6b1c5b22, 27327739}};

/// UWindowsViewport::UpdateInput prologue (0x11145380, thiscall, ret 8): runs once per frame on the game thread in both
/// keyboard-and-mouse and controller modes
inline constexpr const char *kTickAnchor =
    "55 8b ec 6a ff 68 ?? ?? ?? ?? 64 a1 00 00 00 00 50 64 89 25 00 00 00 00 81 ec 08 04 00 00 "
    "a1 ?? ?? ?? ?? 53 56 57 8b f9 89 45 a4 83 bf 18 02 00 00 00 74";
/// the prologue block checked by hash (0x3d bytes, stopping before the first indirect call)
inline constexpr uint32_t kTickLength = 0x3d;
/// the prologue block's hash, with relocated addresses masked
inline constexpr uint64_t kTickHash = 0x8942fdbde12f704a;
/// the 4-byte relocated addresses in the prologue: the SEH handler and the keyboard-and-mouse flag
inline constexpr uint16_t kTickMasked[] = {0x06, 0x1f};
/// the first instructions the detour moves: push ebp; mov ebp,esp; push -1; push SEH_handler (no PC-relative operands)
inline constexpr uint32_t kTickMoved = 10;

/// the command runner: a binding's commands, split on '|', each run on press, or on release or hold after OnRelease
/// or OnHold (thiscall: the binding's text and an output device)
inline constexpr const char *kRunnerAnchor =
    "8b 86 ?? ?? ?? ?? 83 f8 06 74 ?? 83 f8 01 74 ?? 83 f8 03 75 ?? 8d 44 24 10 68 ?? ?? ?? ?? 50 e8 ?? ?? ?? ?? 83 "
    "c4 08 85 c0 75 ?? 83 be ?? ?? ?? ?? 02";
/// where the anchor starts in the runner
inline constexpr uint32_t kRunnerAnchorAt = 0x1f7;
/// the runner's length, hashed whole
inline constexpr uint32_t kRunnerLength = 0x28b;
/// the runner's hash
inline constexpr uint64_t kRunnerHash = 0x1917b077ec16eccf;
/// the groups its hash leaves out: globals' and strings' addresses, and calls out of it
inline constexpr uint16_t kRunnerMasked[] = {0xe,   0x1c,  0x2b,  0x45,  0x9a,  0xee,  0xf5,  0xfb,  0x10b,
                                             0x121, 0x157, 0x15d, 0x178, 0x17e, 0x19b, 0x1a1, 0x1b9, 0x1bf,
                                             0x1dc, 0x1e2, 0x211, 0x217, 0x230, 0x236, 0x273};
/// the runner's first instructions, which the detour moves: push ebp; mov ebp,esp; and esp,-8; sub esp,0x20c
inline constexpr uint32_t kRunnerMoved = 12;
/// the input object's viewport, read four times (4-byte offsets in the runner)
inline constexpr uint32_t kViewportAt[] = {0x6f, 0xa0, 0xcf, 0x254};
/// the input action being run, read twice: 1 press, 2 hold, 3 release (4-byte offsets in the runner)
inline constexpr uint32_t kActionAt[] = {0x1f9, 0x224};
/// the viewport's actor, the player controller, read three times (byte offsets in the runner)
inline constexpr uint32_t kViewportActor[] = {0x75, 0xa9, 0xd5};
/// the viewport's command interface (a byte offset in the runner)
inline constexpr uint32_t kViewportExec = 0x25a;
/// where the runner calls Exec through slot 0 (mov eax,[ecx]; call [eax])
inline constexpr uint32_t kExecCallAt = 0x260;
/// the bytes at kExecCallAt confirming Exec is slot 0 of the viewport's command interface
inline constexpr uint8_t kExecCallBytes[] = {0x8b, 0x01, 0xff, 0x10};

/// a caller of the runner that passes the engine's log as the output device; the runner is the slot at +0x120
inline constexpr const char *kLogCallerAnchor =
    "83 7d dc 00 8b ce ff 35 ?? ?? ?? ?? 0f 45 45 d8 50 8b 06 ff 90 20 01 00 00";
/// the global holding the engine's log, in the anchor
inline constexpr uint32_t kLogGlobal = 8;

/// the console GET command: it finds a class with StaticFindObject(UClass::StaticClass(), -1, name, 0), then a
/// property on it with FindField (fastcall: the class, the name)
inline constexpr const char *kGetAnchor =
    "6a 00 8d 85 ?? ?? ?? ?? 50 6a ff e8 ?? ?? ?? ?? 50 e8 ?? ?? ?? ?? 8b f0 83 c4 10 85 f6 0f 84 ?? ?? ?? ?? 6a 01 "
    "68 00 01 00 00 8d 85 ?? ?? ?? ?? 50 8d 45 f0 50 e8";
/// the call to UClass::StaticClass() (cdecl, no arguments)
inline constexpr uint32_t kStaticClassCall = 0x0b;
/// the call to UObject::StaticFindObject (cdecl: class, outer or -1, name, exact)
inline constexpr uint32_t kFindObjectCall = 0x11;
/// mov ecx,esi right before the FindField call, checked beside kFindFieldCall
inline constexpr uint32_t kFindFieldSetup = 0x4b;
/// the call that finds a property on a class (fastcall: the class, the name)
inline constexpr uint32_t kFindFieldCall = 0x4d;

/// the script's instance-variable opcode, which adds a field's offset to the object: the whole function
inline constexpr const char *kFieldAnchor =
    "55 8b ec 83 e4 f8 51 8b 55 08 56 89 0d ?? ?? ?? ?? 8b 42 0c 8b 30 83 c0 08 89 42 0c 89 35 ?? ?? ?? ?? 8b 56 ?? "
    "03 d1";
/// its length, hashed whole
inline constexpr uint32_t kFieldLength = 0x49;
/// its hash
inline constexpr uint64_t kFieldHash = 0xb1ba6df0f9a87712;
/// the groups its hash leaves out: the globals it sets
inline constexpr uint16_t kFieldMasked[] = {0x0d, 0x1e, 0x2c};
/// a field's offset within its object, in the field (a byte in the function)
inline constexpr uint32_t kFieldOffset = 0x24;

/// the script's GetStateName, which reads an object's StateFrame and its active StateNode: the whole function
inline constexpr const char *kStateAnchor =
    "55 8b ec 8b 45 08 ff 40 0c 8b 49 ?? 85 c9 74 ?? 8b 49 ?? 85 c9 74 ?? 8b 45 0c 8b 51 ?? 8b 49 ?? 89 08 89 50 04 "
    "5d c2 08 00";
/// its length, hashed whole
inline constexpr uint32_t kStateLength = 0x3d;
/// its hash
inline constexpr uint64_t kStateHash = 0x15cdffc703b5bd31;
/// an object's StateFrame pointer, in the object (a byte in the function)
inline constexpr uint32_t kStateFrame = 0x0b;
/// a StateFrame's active StateNode pointer, in the frame (a byte in the function)
inline constexpr uint32_t kStateNode = 0x12;

/// the script's IsA, which walks the object's class (its tail)
inline constexpr const char *kIsAAnchor =
    "ff 46 0c 8d 54 24 08 8b 4f ?? e8 ?? ?? ?? ?? 8b 4d 0c 5f 5e 89 01 8b e5 5d c2 08 00";
/// an object's class, in the object (a byte in the anchor)
inline constexpr uint32_t kObjectClass = 9;

/// the script's ClassIsChildOf, which asks the class (its tail)
inline constexpr const char *kChildOfAnchor =
    "ff 46 0c 8b 45 08 5e 85 c0 74 ?? 8b 4d fc 85 c9 74 ?? 50 8b 01 ff 90 ?? ?? ?? ?? 8b 4d 0c 89 01";
/// a class's IsChildOf (thiscall: the parent class), as a byte offset into its table (4 bytes in the anchor)
inline constexpr uint32_t kChildOfSlot = 0x17;

}  // namespace bs1le
