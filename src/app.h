#pragma once
#include <windows.h>

#include <string>
#include <vector>

#include "audio.h"
#include "config.h"

constexpr UINT WM_APP_TRAY = WM_APP + 1;
constexpr UINT WM_APP_SHOW_SETTINGS = WM_APP + 2;

struct App {
    HINSTANCE inst = nullptr;
    HWND mainWnd = nullptr;
    HWND settingsWnd = nullptr;
    Config cfg;
    AudioEngine audio;
    std::vector<std::wstring> packs;
};

extern App g;

void ApplyEnabled(bool enabled);
void ApplyVolume(int percent, bool commit);
void ApplyPack(const std::wstring& name, int previewSlot = -1);
void PresetsChanged();
void ApplyMouse(bool enabled);
void TargetsChanged();

const wchar_t* PackDisplayName(const std::wstring& name);

bool AutoStartEnabled();
void SetAutoStart(bool enabled);
