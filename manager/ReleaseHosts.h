#pragma once
#include <windows.h>
#include <tlhelp32.h>
#include <vector>

// Explorer starts prevhost.exe (preview pane) and dllhost.exe (thumbnails) as
// separate processes that keep PSDExplorerShell.dll loaded even after Explorer
// restarts. Closing only the ones that really have our DLL makes Windows start
// fresh hosts with the newly registered build; Explorer respawns them on demand.
inline void ReleaseShellHosts() {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return;
    std::vector<DWORD> pids;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe)) {
        if (_wcsicmp(pe.szExeFile, L"prevhost.exe") != 0 && _wcsicmp(pe.szExeFile, L"dllhost.exe") != 0) continue;
        HANDLE mods = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pe.th32ProcessID);
        if (mods == INVALID_HANDLE_VALUE) continue;
        MODULEENTRY32W me{};
        me.dwSize = sizeof(me);
        bool loaded = false;
        for (BOOL m = Module32FirstW(mods, &me); m; m = Module32NextW(mods, &me)) {
            if (_wcsicmp(me.szModule, L"PSDExplorerShell.dll") == 0) { loaded = true; break; }
        }
        CloseHandle(mods);
        if (loaded) pids.push_back(pe.th32ProcessID);
    }
    CloseHandle(snap);
    for (DWORD pid : pids) {
        if (HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, pid)) {
            TerminateProcess(h, 0);
            WaitForSingleObject(h, 2000);
            CloseHandle(h);
        }
    }
}
