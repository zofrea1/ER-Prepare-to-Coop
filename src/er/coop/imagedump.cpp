// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "imagedump.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace coop::imagedump {

namespace {

// One page, or zeros where it cannot be read.
void copy_page(uint8_t* out, const uint8_t* in, size_t n, int* unreadable) {
    __try {
        std::memcpy(out, in, n);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        std::memset(out, 0, n);
        ++*unreadable;
    }
}

}  // namespace

std::string write(const wchar_t* path) {
    const auto* base = reinterpret_cast<const uint8_t*>(GetModuleHandleW(nullptr));
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    const size_t size = nt->OptionalHeader.SizeOfImage;
    std::vector<uint8_t> image(size);
    int unreadable = 0;
    for (size_t at = 0; at < size; at += 0x1000) {
        copy_page(image.data() + at, base + at, size - at < 0x1000 ? size - at : 0x1000, &unreadable);
    }
    // The copy's headers: each section's bytes are where the image has them.
    auto* out_nt = reinterpret_cast<IMAGE_NT_HEADERS*>(image.data() + dos->e_lfanew);
    out_nt->OptionalHeader.FileAlignment = out_nt->OptionalHeader.SectionAlignment;
    IMAGE_SECTION_HEADER* s = IMAGE_FIRST_SECTION(out_nt);
    for (unsigned i = 0; i < out_nt->FileHeader.NumberOfSections; ++i, ++s) {
        const DWORD align = out_nt->OptionalHeader.SectionAlignment;
        s->PointerToRawData = s->VirtualAddress;
        s->SizeOfRawData = (s->Misc.VirtualSize + align - 1) / align * align;
    }
    const HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        char text[96];
        std::snprintf(text, sizeof(text), "image NOT written: the file could not be made (error %lu)", GetLastError());
        return text;
    }
    size_t done = 0;
    bool ok = true;
    while (ok && done < size) {
        DWORD wrote = 0;
        const DWORD chunk = static_cast<DWORD>(size - done < (1u << 24) ? size - done : (1u << 24));
        ok = WriteFile(file, image.data() + done, chunk, &wrote, nullptr) && wrote == chunk;
        done += wrote;
    }
    CloseHandle(file);
    char text[256];
    std::snprintf(text, sizeof(text),
                  "image %s: %zu bytes from base %p (the file's preferred base %llX), %d page(s) unreadable and left zero",
                  ok ? "written" : "NOT written whole", done, static_cast<const void*>(base),
                  static_cast<unsigned long long>(nt->OptionalHeader.ImageBase), unreadable);
    return text;
}

}  // namespace coop::imagedump
