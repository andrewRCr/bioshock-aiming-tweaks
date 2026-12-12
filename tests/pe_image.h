// SPDX-License-Identifier: MIT

// pe_image.h: a game's executable, 64-bit or 32-bit, laid out in memory as the Windows loader lays it out, for the
// patch tests
//
// the file's headers and each section at its virtual address, with its base relocations applied for wherever the copy
// landed, so pointers in it point into the copy. the copy never lands at the file's preferred base, so a relocation
// the test or the mod forgets shows. the copy is executable, so a test can run one of the game's own leaf functions.
// right after it, at the next 64 KB boundary, sits a 64 KB read-only view whose pages can't be made writable: a patch
// aimed there makes a write fail, as one would on a protected page.

#pragma once

#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace pe_image {

/// a mapped copy of an executable
struct Image {
    uint8_t *base = nullptr;   ///< the copy, laid out as loaded
    uint32_t size = 0;         ///< SizeOfImage
    uint32_t locked_rva = 0;   ///< where the read-only view starts, relative to base
    uint64_t preferred = 0;    ///< the file's preferred base (ImageBase)
    unsigned relocations = 0;        ///< relocation entries applied: DIR64 in a 64-bit file, HIGHLOW in a 32-bit one
    unsigned other_relocations = 0;  ///< relocation entries of any other type, left alone
};

inline uint32_t rd32(const uint8_t *p) {
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}

inline uint16_t rd16(const uint8_t *p) {
    uint16_t v;
    memcpy(&v, p, 2);
    return v;
}

/// read a whole file. @return the bytes (free with free()), or nullptr.
inline uint8_t *read_file(const char *path, size_t *size) {
    FILE *f = fopen(path, "rb");
    if (!f) return nullptr;
    fseek(f, 0, SEEK_END);
    *size = (size_t)ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *d = (uint8_t *)malloc(*size);
    if (d && fread(d, 1, *size, f) != *size) {
        free(d);
        d = nullptr;
    }
    fclose(f);
    return d;
}

/// lay out a PE32+ or PE32 file (its bytes in file) as an image, with a read-only view after it
/// @return false if the file isn't a PE executable of either kind or the memory couldn't be had
inline bool map(const uint8_t *file, size_t file_size, Image *out) {
    if (file_size < 0x40) return false;
    const uint32_t lfanew = rd32(file + 0x3c);
    if (lfanew + 24 + 240 > file_size || memcmp(file + lfanew, "PE\0\0", 4)) return false;
    const uint8_t *opt = file + lfanew + 24;
    const uint16_t sections = rd16(file + lfanew + 6), opt_size = rd16(file + lfanew + 20), magic = rd16(opt);
    if (magic != 0x20b && magic != 0x10b) return false;
    const bool wide = magic == 0x20b;
    out->preferred = wide ? (uint64_t)rd32(opt + 24) | (uint64_t)rd32(opt + 28) << 32 : rd32(opt + 28);
    out->size = rd32(opt + 56);
    const uint32_t header_size = rd32(opt + 60);
    out->locked_rva = (out->size + 0xFFFF) & ~0xFFFFu;
    static HANDLE section = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READONLY, 0, 0x10000, nullptr);
    if (!section) return false;
    for (int tries = 0; tries < 16 && !out->base; tries++) {
        uint8_t *at = (uint8_t *)VirtualAlloc(nullptr, out->locked_rva + 0x10000, MEM_RESERVE, PAGE_NOACCESS);
        if (!at) return false;
        VirtualFree(at, 0, MEM_RELEASE);
        if ((uintptr_t)at == out->preferred) {
            // keep the preferred base taken while the next try looks elsewhere
            VirtualAlloc(at, 0x10000, MEM_RESERVE, PAGE_NOACCESS);
            continue;
        }
        uint8_t *img = (uint8_t *)VirtualAlloc(at, out->locked_rva, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
        if (!img) continue;
        if (MapViewOfFileEx(section, FILE_MAP_READ, 0, 0, 0x10000, img + out->locked_rva)) out->base = img;
        else VirtualFree(img, 0, MEM_RELEASE);
    }
    if (!out->base) return false;
    uint8_t *img = out->base;
    memcpy(img, file, header_size);
    const uint8_t *sec = opt + opt_size;
    for (unsigned i = 0; i < sections; i++, sec += 40) {
        const uint32_t vsize = rd32(sec + 8), va = rd32(sec + 12), rsize = rd32(sec + 16), roff = rd32(sec + 20);
        const uint32_t n = rsize < vsize ? rsize : vsize;
        if (n && roff + n <= file_size && va + n <= out->size) memcpy(img + va, file + roff, n);
    }
    // base relocations: data directory 5, which starts 16 bytes further on in a PE32+ optional header; a 64-bit image
    // has only DIR64 (type 10) entries, a 32-bit one HIGHLOW (type 3)
    const uint8_t *dirs = opt + (wide ? 112 : 96);
    const uint32_t rel_rva = rd32(dirs + 5 * 8), rel_size = rd32(dirs + 5 * 8 + 4);
    const int64_t delta = (int64_t)((uint64_t)(uintptr_t)img - out->preferred);
    for (uint32_t off = 0; off + 8 <= rel_size;) {
        const uint32_t page = rd32(img + rel_rva + off), size = rd32(img + rel_rva + off + 4);
        if (size < 8) break;
        for (uint32_t e = 8; e + 2 <= size; e += 2) {
            const uint16_t ent = rd16(img + rel_rva + off + e);
            if (wide && ent >> 12 == 10) {
                uint64_t v;
                memcpy(&v, img + page + (ent & 0xfff), 8);
                v += (uint64_t)delta;
                memcpy(img + page + (ent & 0xfff), &v, 8);
                out->relocations++;
            } else if (!wide && ent >> 12 == 3) {
                uint32_t v;
                memcpy(&v, img + page + (ent & 0xfff), 4);
                v += (uint32_t)delta;
                memcpy(img + page + (ent & 0xfff), &v, 4);
                out->relocations++;
            } else if (ent >> 12 != 0) {
                out->other_relocations++;
            }
        }
        off += size;
    }
    return true;
}

}  // namespace pe_image
