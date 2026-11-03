#pragma once
// Shared by the installer and the elevated helper.
//
// Explorer keeps the loaded PSDExplorerShell.dll open (explorer.exe, dllhost.exe,
// prevhost.exe), so a newer DLL can never overwrite it in place. Instead every build is
// installed in its own folder named after a fingerprint of the DLL contents; the old folder
// is simply abandoned until Explorer lets go of it and is then cleaned up.
#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>
#include <cwchar>

inline std::wstring FileFingerprint(const std::wstring& path) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (h == INVALID_HANDLE_VALUE) return L"";
    uint64_t hash = 1469598103934665603ull; // FNV-1a 64
    std::vector<unsigned char> buf(64 * 1024);
    for (;;) {
        DWORD got = 0;
        if (!ReadFile(h, buf.data(), static_cast<DWORD>(buf.size()), &got, nullptr)) { CloseHandle(h); return L""; }
        if (!got) break;
        for (DWORD i = 0; i < got; ++i) { hash ^= buf[i]; hash *= 1099511628211ull; }
    }
    CloseHandle(h);
    static const wchar_t* hex = L"0123456789abcdef";
    std::wstring out;
    for (int shift = 60; shift >= 28; shift -= 4) out.push_back(hex[(hash >> shift) & 0xF]); // 8 hex digits
    return out;
}

// Deletes sibling install folders (<root>\<prefix>*) other than `keepName`. Folders whose
// DLL is still loaded stay behind and are removed on a later install.
inline void RemoveOldInstallDirs(const std::wstring& root, const std::wstring& prefix, const std::wstring& keepName) {
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW((root + L"\\" + prefix + L"*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        if (keepName == fd.cFileName || !wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        std::wstring dir = root + L"\\" + fd.cFileName;
        DeleteFileW((dir + L"\\PSDExplorerShell.dll").c_str());
        RemoveDirectoryW(dir.c_str());
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}
