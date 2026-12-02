#include "focus.h"

#include <dwmapi.h>

#include <algorithm>

namespace {

std::wstring ExeNameOfPid(DWORD pid) {
    std::wstring name;
    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc) return name;
    wchar_t path[1024];
    DWORD len = ARRAYSIZE(path);
    if (QueryFullProcessImageNameW(proc, 0, path, &len)) {
        const wchar_t* base = path;
        for (const wchar_t* p = path; *p; ++p)
            if (*p == L'\\' || *p == L'/') base = p + 1;
        name = base;
    }
    CloseHandle(proc);
    return name;
}

struct ChildSearch {
    DWORD hostPid;
    DWORD foundPid;
};

BOOL CALLBACK FindForeignChild(HWND child, LPARAM lp) {
    auto* search = reinterpret_cast<ChildSearch*>(lp);
    DWORD pid = 0;
    GetWindowThreadProcessId(child, &pid);
    if (pid && pid != search->hostPid) {
        search->foundPid = pid;
        return FALSE;
    }
    return TRUE;
}

BOOL CALLBACK CollectWindow(HWND hwnd, LPARAM lp) {
    auto* apps = reinterpret_cast<std::vector<RunningApp>*>(lp);

    if (!IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER)) return TRUE;
    if (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) return TRUE;
    BOOL cloaked = FALSE;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) return TRUE;

    wchar_t title[200];
    if (GetWindowTextW(hwnd, title, ARRAYSIZE(title)) == 0) return TRUE;

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == GetCurrentProcessId()) return TRUE;

    std::wstring exe = ExeNameOfWindow(hwnd);
    if (exe.empty()) return TRUE;
    for (const auto& app : *apps)
        if (_wcsicmp(app.exe.c_str(), exe.c_str()) == 0) return TRUE;
    apps->push_back({std::move(exe), title});
    return TRUE;
}

}

std::wstring ExeNameOfWindow(HWND hwnd) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (!pid) return {};
    std::wstring name = ExeNameOfPid(pid);
    if (_wcsicmp(name.c_str(), L"ApplicationFrameHost.exe") == 0) {
        ChildSearch search{pid, 0};
        EnumChildWindows(hwnd, FindForeignChild, reinterpret_cast<LPARAM>(&search));
        if (search.foundPid) {
            std::wstring hosted = ExeNameOfPid(search.foundPid);
            if (!hosted.empty()) return hosted;
        }
    }
    return name;
}

std::vector<RunningApp> ListRunningApps() {
    std::vector<RunningApp> apps;
    EnumWindows(CollectWindow, reinterpret_cast<LPARAM>(&apps));
    std::sort(apps.begin(), apps.end(), [](const RunningApp& a, const RunningApp& b) {
        return _wcsicmp(a.exe.c_str(), b.exe.c_str()) < 0;
    });
    return apps;
}
