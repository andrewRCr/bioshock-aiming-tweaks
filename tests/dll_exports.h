// SPDX-License-Identifier: MIT

// dll_exports.h: the size of a built DLL's export table, read from its file, for the load tests
//
// an ASI loader calls nothing in an .asi by name, so each links with --exclude-all-symbols and exports nothing; without
// it the linker exports every global. the headers are read with this program's own types, so the test that reads them
// is built for the same architecture as the .asi.

#pragma once

#include <windows.h>
#include <stdio.h>
#include <string.h>

/// the size of the export table of the DLL at path, 0 if it exports nothing
/// @return -1 if the file can't be read as a DLL of this program's architecture
inline long export_table_size(const wchar_t *path) {
    unsigned char head[4096];
    FILE *f = _wfopen(path, L"rb");
    if (!f) return -1;
    const size_t n = fread(head, 1, sizeof head, f);
    fclose(f);
    IMAGE_DOS_HEADER dos;
    if (n < sizeof dos) return -1;
    memcpy(&dos, head, sizeof dos);
    if (dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew < 0 || (size_t)dos.e_lfanew + sizeof(IMAGE_NT_HEADERS) > n)
        return -1;
    IMAGE_NT_HEADERS nt;
    memcpy(&nt, head + dos.e_lfanew, sizeof nt);
    if (nt.Signature != IMAGE_NT_SIGNATURE || nt.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR_MAGIC) return -1;
    if (nt.OptionalHeader.NumberOfRvaAndSizes <= IMAGE_DIRECTORY_ENTRY_EXPORT) return 0;
    return (long)nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].Size;
}
