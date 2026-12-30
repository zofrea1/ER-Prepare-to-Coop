// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
#include "savecopy.h"

#include "startlog.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wincrypt.h>

#include <cstring>

namespace coop::savecopy {

namespace {

constexpr uint64_t kMostBytes = 256ull << 20;  // the game's save is about 9 MB

// The whole file and its date. False: not there or not readable (`error`).
bool read_file(const std::wstring& path, std::vector<uint8_t>* bytes, FILETIME* written, DWORD* error) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        *error = GetLastError();
        return false;
    }
    LARGE_INTEGER size = {};
    DWORD got = 0;
    bool ok = GetFileSizeEx(f, &size) && GetFileTime(f, nullptr, nullptr, written);
    if (ok && static_cast<uint64_t>(size.QuadPart) > kMostBytes) {
        ok = false;
        SetLastError(ERROR_FILE_TOO_LARGE);
    }
    if (ok) {
        bytes->resize(static_cast<size_t>(size.QuadPart));
        ok = bytes->empty() || (ReadFile(f, bytes->data(), static_cast<DWORD>(bytes->size()), &got, nullptr) &&
                                got == bytes->size());
    }
    if (!ok) *error = GetLastError();
    CloseHandle(f);
    return ok;
}

// On the disk under `path` with the save's date, or nothing left there.
bool write_file(const std::wstring& path, const std::vector<uint8_t>& bytes, const FILETIME& written, DWORD* error) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        *error = GetLastError();
        return false;
    }
    DWORD put = 0;
    const bool ok = WriteFile(f, bytes.data(), static_cast<DWORD>(bytes.size()), &put, nullptr) && put == bytes.size() &&
                    SetFileTime(f, nullptr, nullptr, &written) && FlushFileBuffers(f);
    if (!ok) *error = GetLastError();
    CloseHandle(f);
    if (!ok) DeleteFileW(path.c_str());
    return ok;
}

template <class T>
T at(const std::vector<uint8_t>& file, uint64_t offset) {
    T value;
    std::memcpy(&value, file.data() + offset, sizeof(value));
    return value;
}

bool md5(HCRYPTPROV provider, const uint8_t* data, size_t size, uint8_t out[16]) {
    HCRYPTHASH hash = 0;
    if (!CryptCreateHash(provider, CALG_MD5, 0, 0, &hash)) return false;
    DWORD n = 16;
    const bool ok = CryptHashData(hash, data, static_cast<DWORD>(size), 0) &&
                    CryptGetHashParam(hash, HP_HASHVAL, out, &n, 0) && n == 16;
    CryptDestroyHash(hash);
    return ok;
}

// The file's name for the log, without the folder (it holds the Windows user's name and the Steam id).
std::string file_name(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    char out[256];
    const wchar_t* name = path.c_str() + (slash == std::wstring::npos ? 0 : slash + 1);
    if (!WideCharToMultiByte(CP_UTF8, 0, name, -1, out, sizeof(out), nullptr, nullptr)) return "the save";
    return out;
}

}  // namespace

bool whole(const std::vector<uint8_t>& file, std::string* why) {
    // The header: "BND4", the number of entries at 0x0C, the size of an entry's header at 0x20; the entries' headers
    // from 0x40: the size (64 bits) at +8, the place of the contents at +0x10.
    constexpr uint64_t kHeader = 0x40, kEntry = 0x20;
    if (file.empty()) return *why = "it is empty", false;
    if (file.size() < kHeader || std::memcmp(file.data(), "BND4", 4) != 0) return *why = "it is not a save file", false;
    const uint32_t entries = at<uint32_t>(file, 0x0C);
    if (entries == 0 || entries > 64 || at<uint64_t>(file, 0x20) != kEntry || file.size() < kHeader + entries * kEntry) {
        return *why = "its list of contents is not the expected one", false;
    }
    HCRYPTPROV provider = 0;
    if (!CryptAcquireContextW(&provider, nullptr, nullptr, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT | CRYPT_SILENT)) {
        return *why = "Windows gave no way to check it (error " + std::to_string(GetLastError()) + ")", false;
    }
    bool ok = true;
    for (uint32_t i = 0; ok && i < entries; ++i) {
        const uint64_t head = kHeader + i * kEntry;
        const uint64_t size = at<uint64_t>(file, head + 8), place = at<uint32_t>(file, head + 0x10);
        if (size <= 16 || place > file.size() || size > file.size() - place) {
            *why = "it is cut short (part " + std::to_string(i + 1) + " of " + std::to_string(entries) + ")";
            ok = false;
            break;
        }
        uint8_t sum[16] = {};
        ok = md5(provider, file.data() + place + 16, static_cast<size_t>(size - 16), sum) &&
             std::memcmp(sum, file.data() + place, 16) == 0;
        if (!ok) *why = "part " + std::to_string(i + 1) + " of " + std::to_string(entries) + " does not match its checksum";
    }
    CryptReleaseContext(provider, 0);
    return ok;
}

void make(const std::wstring& save) {
    std::vector<uint8_t> file;
    FILETIME written = {};
    DWORD error = 0;
    if (!read_file(save, &file, &written, &error)) {
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) {
            coop::startlog::info("[coop] Save copies: there is no co-op save yet, nothing to copy");
        } else {
            coop::startlog::error("[coop] Save copies: the co-op's save could not be read (error %lu): no copy made", error);
        }
        return;
    }
    std::string why;
    if (!whole(file, &why)) {
        coop::startlog::error("[coop] Save copies: THE CO-OP'S SAVE IS NOT WHOLE: %s. It is not copied, and the copies "
                              "beside it stay as they are (%s.copy1 to .copy%d; to go back to one, close the game and "
                              "give it the save's name)", why.c_str(), file_name(save).c_str(), kKept);
        return;
    }
    // The copies there are: the newest, to see whether anything changed since, and the place of the next (a free one,
    // else the oldest's).
    struct Copy {
        std::wstring name;
        FILETIME date = {};
        bool there = false;
    } copies[kKept];
    const Copy* newest = nullptr;
    const Copy* place = nullptr;
    for (int i = 0; i < kKept; ++i) {
        Copy& c = copies[i];
        c.name = save + L".copy" + std::to_wstring(i + 1);
        WIN32_FILE_ATTRIBUTE_DATA info = {};
        c.there = GetFileAttributesExW(c.name.c_str(), GetFileExInfoStandard, &info) != 0;
        c.date = info.ftLastWriteTime;
        if (c.there && (!newest || CompareFileTime(&c.date, &newest->date) > 0)) newest = &c;
        if (!place || (place->there && (!c.there || CompareFileTime(&c.date, &place->date) < 0))) place = &c;
    }
    for (const Copy& c : copies) {
        if (!c.there || (&c != newest && CompareFileTime(&c.date, &written) != 0)) continue;
        std::vector<uint8_t> kept;
        FILETIME date = {};
        if (read_file(c.name, &kept, &date, &error) && kept == file) {
            coop::startlog::info("[coop] Save copies: the co-op's save is whole and has not changed since the copy %s",
                                 file_name(c.name).c_str());
            return;
        }
    }
    const std::wstring temporary = save + L".copy.new";
    if (!write_file(temporary, file, written, &error)) {
        coop::startlog::error("[coop] Save copies: a copy of the co-op's save could not be written (error %lu); the "
                              "earlier copies stay", error);
        return;
    }
    if (!MoveFileExW(temporary.c_str(), place->name.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        error = GetLastError();
        DeleteFileW(temporary.c_str());
        coop::startlog::error("[coop] Save copies: a copy of the co-op's save could not take its place (error %lu); the "
                              "earlier copies stay", error);
        return;
    }
    coop::startlog::info("[coop] Save copies: the co-op's save is whole and was copied to %s (%s; the last %d that "
                         "differ are kept)", file_name(place->name).c_str(),
                         place->there ? "in the place of the oldest copy" : "a new copy", kKept);
}

void allow_writing(const std::wstring& save) {
    std::vector<std::wstring> names{save, save + L".bak"};
    for (int i = 0; i < kKept; ++i) names.push_back(save + L".copy" + std::to_wstring(i + 1));
    for (const std::wstring& name : names) {
        const DWORD marks = GetFileAttributesW(name.c_str());
        if (marks == INVALID_FILE_ATTRIBUTES || !(marks & FILE_ATTRIBUTE_READONLY) || (marks & FILE_ATTRIBUTE_DIRECTORY)) continue;
        const DWORD rest = marks & ~static_cast<DWORD>(FILE_ATTRIBUTE_READONLY);
        if (SetFileAttributesW(name.c_str(), rest ? rest : FILE_ATTRIBUTE_NORMAL)) {
            coop::startlog::info("[coop] Save guard: %s was marked read-only, and the game could not have saved: the mark is taken off",
                                 file_name(name).c_str());
        } else {
            coop::startlog::error("[coop] Save guard: %s IS READ-ONLY and the mark cannot be taken off (error %lu): the game cannot save",
                                  file_name(name).c_str(), GetLastError());
        }
    }
}

}  // namespace coop::savecopy
