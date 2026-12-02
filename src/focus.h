#pragma once
#include <windows.h>

#include <string>
#include <vector>

std::wstring ExeNameOfWindow(HWND hwnd);

struct RunningApp {
    std::wstring exe;
    std::wstring title;
};

std::vector<RunningApp> ListRunningApps();
