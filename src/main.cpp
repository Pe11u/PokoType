#include "app.h"
#include "focus.h"
#include "resource.h"
#include "settings.h"
#include "ui.h"

#include <commctrl.h>
#include <objbase.h>
#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <memory>

App g;

namespace {

using ui::Tr;

constexpr wchar_t kWindowClass[] = L"PokoTypeMainWindow";
constexpr wchar_t kMutexName[] = L"PokoType.SingleInstance";
constexpr UINT kTrayId = 1;

enum : UINT { IDM_ENABLE = 100, IDM_SETTINGS, IDM_EXIT, IDM_PACK_FIRST = 1000 };

HHOOK s_keyboardHook = nullptr;
HWINEVENTHOOK s_foregroundHook = nullptr;
HWINEVENTHOOK s_restoreHook = nullptr;
bool s_keyDown[256];
HICON s_iconOn = nullptr;
HICON s_iconOff = nullptr;
UINT s_taskbarCreated = 0;

constexpr DWORD kRepeatWindowMs = 400;

HWINEVENTHOOK s_caretMoveHook = nullptr;
DWORD s_watchedPid = 0;
bool s_repeatPending = false;
bool s_repeatIsRepeat = false;
DWORD s_repeatVk = 0;
DWORD s_repeatTick = 0;
std::vector<DWORD> s_caretApps;

bool ReportsCaret(DWORD pid) { return std::find(s_caretApps.begin(), s_caretApps.end(), pid) != s_caretApps.end(); }

void RememberCaretApp(DWORD pid) {
    if (ReportsCaret(pid)) return;
    if (s_caretApps.size() >= 64) s_caretApps.erase(s_caretApps.begin());
    s_caretApps.push_back(pid);
}

void CALLBACK CaretEventProc(HWINEVENTHOOK, DWORD event, HWND, LONG idObject, LONG, DWORD, DWORD) {
    if (idObject != OBJID_CARET || event != EVENT_OBJECT_LOCATIONCHANGE) return;
    RememberCaretApp(s_watchedPid);
    if (s_repeatPending) {
        s_repeatPending = false;
        if (GetTickCount() - s_repeatTick < kRepeatWindowMs) g.audio.KeyDown(s_repeatVk, s_repeatIsRepeat);
    }
}

void UnwatchCaret() {
    if (s_caretMoveHook) UnhookWinEvent(s_caretMoveHook);
    s_caretMoveHook = nullptr;
    s_watchedPid = 0;
    s_repeatPending = false;
}

void WatchCaret(HWND foreground) {
    DWORD pid = 0;
    const DWORD thread = GetWindowThreadProcessId(foreground, &pid);
    if (pid == s_watchedPid) return;
    UnwatchCaret();
    s_watchedPid = pid;
    s_caretMoveHook = SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, nullptr,
                                      CaretEventProc, pid, 0, WINEVENT_OUTOFCONTEXT);

    GUITHREADINFO info{sizeof(info)};
    if (GetGUIThreadInfo(thread, &info) && info.hwndCaret) RememberCaretApp(pid);
}

void SoundIfCaretMoves(DWORD vk, bool repeat) {
    if (!ReportsCaret(s_watchedPid)) {
        g.audio.KeyDown(vk, repeat);
    } else {
        s_repeatPending = true;
        s_repeatIsRepeat = repeat;
        s_repeatVk = vk;
        s_repeatTick = GetTickCount();
    }
}

LRESULT CALLBACK KeyboardProc(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION) {
        const DWORD vk = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lp)->vkCode & 0xFF;
        if (wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN) {
            if (!s_keyDown[vk]) {
                s_keyDown[vk] = !(vk >= 0xF0 && vk <= 0xF6);
                s_repeatPending = false;
                if (vk >= VK_LEFT && vk <= VK_DOWN) SoundIfCaretMoves(vk, false);
                else g.audio.KeyDown(vk, false);
            } else {
                const bool silentWhenHeld = (vk >= VK_SHIFT && vk <= VK_MENU) || (vk >= VK_LSHIFT && vk <= VK_RMENU) ||
                                            vk == VK_LWIN || vk == VK_RWIN || vk == VK_CAPITAL || vk == VK_NUMLOCK ||
                                            vk == VK_SCROLL;
                if (!silentWhenHeld && vk != VK_DELETE) SoundIfCaretMoves(vk, true);
            }
        } else {
            s_keyDown[vk] = false;
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

HHOOK s_mouseHook = nullptr;

LRESULT CALLBACK MouseProc(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION && wp != WM_MOUSEMOVE) {
        const int button = wp == WM_LBUTTONDOWN ? 0 : wp == WM_RBUTTONDOWN ? 1 : wp == WM_MBUTTONDOWN ? 2 :
                           wp == WM_XBUTTONDOWN ? 3 : -1;
        if (button >= 0) {
            RECT rc;
            HWND foreground = GetForegroundWindow();
            if (foreground && GetWindowRect(foreground, &rc) &&
                PtInRect(&rc, reinterpret_cast<const MSLLHOOKSTRUCT*>(lp)->pt))
                g.audio.MouseDown(button);
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

void UpdateFocusState() {
    HWND target = nullptr;
    if (g.cfg.enabled && !g.cfg.targets.empty()) {
        HWND foreground = GetForegroundWindow();
        if (foreground && g.cfg.IsTarget(ExeNameOfWindow(foreground).c_str())) target = foreground;
    }
    if (target) {
        WatchCaret(target);
        if (!s_keyboardHook) {
            std::fill(std::begin(s_keyDown), std::end(s_keyDown), false);
            s_keyboardHook = SetWindowsHookExW(WH_KEYBOARD_LL, KeyboardProc, g.inst, 0);
        }
    } else {
        UnwatchCaret();
        if (s_keyboardHook) {
            UnhookWindowsHookEx(s_keyboardHook);
            s_keyboardHook = nullptr;
        }
    }

    const bool wantMouse = target && g.cfg.mouse;
    if (wantMouse && !s_mouseHook) {
        s_mouseHook = SetWindowsHookExW(WH_MOUSE_LL, MouseProc, g.inst, 0);
    } else if (!wantMouse && s_mouseHook) {
        UnhookWindowsHookEx(s_mouseHook);
        s_mouseHook = nullptr;
    }
}

void CALLBACK WinEventProc(HWINEVENTHOOK, DWORD, HWND, LONG idObject, LONG, DWORD, DWORD) {
    if (idObject == OBJID_WINDOW) UpdateFocusState();
}

void TraySet(DWORD message) {
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = g.mainWnd;
    nid.uID = kTrayId;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    nid.uCallbackMessage = WM_APP_TRAY;
    nid.hIcon = g.cfg.enabled ? s_iconOn : s_iconOff;
    lstrcpynW(nid.szTip, g.cfg.enabled ? L"PokoType" : Tr(L"PokoType (off)", L"PokoType（オフ）"), ARRAYSIZE(nid.szTip));
    Shell_NotifyIconW(message, &nid);
    if (message == NIM_ADD) {
        nid.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &nid);
    }
}

void TrayRemove() {
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = g.mainWnd;
    nid.uID = kTrayId;
    Shell_NotifyIconW(NIM_DELETE, &nid);
}

struct MenuEntry {
    std::wstring text;
    bool checked = false;
    bool separator = false;
};

std::vector<std::unique_ptr<MenuEntry>> s_menuEntries;
std::unique_ptr<Gdiplus::Font> s_menuFont;
float s_menuScale = 1.0f;

void AddMenuEntry(HMENU menu, UINT_PTR idOrSubmenu, const wchar_t* text, bool checked, bool submenu = false) {
    auto entry = std::make_unique<MenuEntry>();
    entry->text = text ? text : L"";
    entry->checked = checked;
    entry->separator = text == nullptr;
    UINT flags = MF_OWNERDRAW;
    if (submenu) flags |= MF_POPUP;
    if (entry->separator) flags |= MF_DISABLED;
    AppendMenuW(menu, flags, idOrSubmenu, reinterpret_cast<LPCWSTR>(entry.get()));
    s_menuEntries.push_back(std::move(entry));
}

void MeasureMenuEntry(MEASUREITEMSTRUCT* mis) {
    const auto* entry = reinterpret_cast<const MenuEntry*>(mis->itemData);
    if (!entry || !s_menuFont) return;
    if (entry->separator) {
        mis->itemWidth = 10;
        mis->itemHeight = static_cast<UINT>(11 * s_menuScale);
        return;
    }
    HDC dc = GetDC(g.mainWnd);
    {
        Gdiplus::Graphics graphics(dc);
        const float width = ui::TextWidth(graphics, entry->text, *s_menuFont);
        mis->itemWidth = static_cast<UINT>(width + 64 * s_menuScale);
    }
    ReleaseDC(g.mainWnd, dc);
    mis->itemHeight = static_cast<UINT>(34 * s_menuScale);
}

void DrawMenuEntry(const DRAWITEMSTRUCT* dis) {
    const auto* entry = reinterpret_cast<const MenuEntry*>(dis->itemData);
    if (!entry || !s_menuFont) return;
    const float k = s_menuScale;
    const ui::RectF rc(static_cast<float>(dis->rcItem.left), static_cast<float>(dis->rcItem.top),
                       static_cast<float>(dis->rcItem.right - dis->rcItem.left),
                       static_cast<float>(dis->rcItem.bottom - dis->rcItem.top));

    Gdiplus::Graphics graphics(dis->hDC);
    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    graphics.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
    Gdiplus::SolidBrush background(ui::kBackground);
    graphics.FillRectangle(&background, rc);

    if (entry->separator) {
        Gdiplus::SolidBrush line(ui::kCardBorder);
        graphics.FillRectangle(&line, rc.X + 12 * k, rc.Y + rc.Height / 2 - k, rc.Width - 24 * k, 2 * k);
        return;
    }
    if (dis->itemState & ODS_SELECTED)
        ui::FillRound(graphics, ui::RectF(rc.X + 5 * k, rc.Y + 2 * k, rc.Width - 10 * k, rc.Height - 4 * k), 9 * k,
                      ui::kPinkHover);
    if (entry->checked) ui::DrawIcon(graphics, ui::Icon::Check, rc.X + 19 * k, rc.Y + rc.Height / 2, 15 * k, ui::kPinkDeep, 2.6f);
    ui::Text(graphics, entry->text, ui::RectF(rc.X + 34 * k, rc.Y, rc.Width - 40 * k, rc.Height), *s_menuFont, ui::kInk);
}

void ShowTrayMenu(POINT pt) {
    ui::Acquire();
    s_menuScale = GetDpiForWindow(g.mainWnd) / 96.0f;
    s_menuFont = ui::MakeFont(13.5f * s_menuScale, false);

    HMENU menu = CreatePopupMenu();
    HMENU packs = CreatePopupMenu();
    AddMenuEntry(menu, IDM_ENABLE, Tr(L"Typing sounds on", L"タイプ音オン"), g.cfg.enabled);
    for (size_t i = 0; i < g.packs.size(); ++i)
        AddMenuEntry(packs, IDM_PACK_FIRST + i, PackDisplayName(g.packs[i]), g.packs[i] == g.cfg.pack);
    AddMenuEntry(menu, reinterpret_cast<UINT_PTR>(packs), Tr(L"Sound", L"サウンド"), false, true);
    AddMenuEntry(menu, 0, nullptr, false);
    AddMenuEntry(menu, IDM_SETTINGS, Tr(L"Settings", L"設定"), false);
    AddMenuEntry(menu, IDM_EXIT, Tr(L"Quit", L"終了"), false);

    static HBRUSH background = CreateSolidBrush(ui::kBackgroundRef);
    MENUINFO info{sizeof(info)};
    info.fMask = MIM_BACKGROUND | MIM_APPLYTOSUBMENUS;
    info.hbrBack = background;
    SetMenuInfo(menu, &info);

    SetForegroundWindow(g.mainWnd);
    const UINT align = GetSystemMetrics(SM_MENUDROPALIGNMENT) ? TPM_RIGHTALIGN : TPM_LEFTALIGN;
    const UINT cmd = static_cast<UINT>(
        TrackPopupMenuEx(menu, TPM_RIGHTBUTTON | TPM_RETURNCMD | align, pt.x, pt.y, g.mainWnd, nullptr));
    PostMessageW(g.mainWnd, WM_NULL, 0, 0);
    DestroyMenu(menu);
    s_menuEntries.clear();
    s_menuFont.reset();
    ui::Release();

    if (cmd == IDM_ENABLE) ApplyEnabled(!g.cfg.enabled);
    else if (cmd == IDM_SETTINGS) ShowSettings();
    else if (cmd == IDM_EXIT) DestroyWindow(g.mainWnd);
    else if (cmd >= IDM_PACK_FIRST && cmd - IDM_PACK_FIRST < g.packs.size()) ApplyPack(g.packs[cmd - IDM_PACK_FIRST]);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_APP_TRAY:
        switch (LOWORD(lp)) {
        case NIN_SELECT:
        case NIN_KEYSELECT:
            ShowSettings();
            break;
        case WM_CONTEXTMENU:
            ShowTrayMenu({GET_X_LPARAM(wp), GET_Y_LPARAM(wp)});
            break;
        }
        return 0;

    case WM_MEASUREITEM:
        MeasureMenuEntry(reinterpret_cast<MEASUREITEMSTRUCT*>(lp));
        return TRUE;

    case WM_DRAWITEM:
        DrawMenuEntry(reinterpret_cast<const DRAWITEMSTRUCT*>(lp));
        return TRUE;

    case WM_APP_SHOW_SETTINGS:
        ShowSettings();
        return 0;

    case WM_DESTROY:
        if (g.settingsWnd) DestroyWindow(g.settingsWnd);
        TrayRemove();
        PostQuitMessage(0);
        return 0;
    }
    if (msg == s_taskbarCreated && s_taskbarCreated) {
        TraySet(NIM_ADD);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValue[] = L"PokoType";
constexpr wchar_t kTrayArg[] = L"--tray";

std::wstring AutoStartCommand() {
    wchar_t path[1024];
    const DWORD n = GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
    return L"\"" + std::wstring(path, n) + L"\" " + kTrayArg;
}

std::wstring StoredAutoStartCommand() {
    wchar_t value[1100];
    DWORD bytes = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, kRunKey, kRunValue, RRF_RT_REG_SZ, nullptr, value, &bytes) != ERROR_SUCCESS)
        return {};
    return value;
}

void RebuildPackList() {
    g.packs = ListSoundPacks();
    for (size_t i = 0; i < g.cfg.presets.size(); ++i) g.packs.push_back(Config::PresetId(i));
}

void LoadCurrentPack() {
    const int preset = g.cfg.CurrentPreset();
    auto pack = LoadSoundPack(g.cfg.pack, preset >= 0 ? g.cfg.presets[preset].files : nullptr);
    g.cfg.pack = pack->name;
    g.audio.SetPack(std::move(pack));
}

}

void ApplyEnabled(bool enabled) {
    g.cfg.enabled = enabled;
    g.cfg.Save();
    TraySet(NIM_MODIFY);
    UpdateFocusState();
    SettingsSync();
}

void ApplyVolume(int percent, bool commit) {
    g.cfg.volume = std::clamp(percent, 0, 100);
    g.audio.SetVolume(g.cfg.volume);
    if (commit) {
        g.cfg.Save();
        g.audio.Preview(false);
    }
}

void ApplyPack(const std::wstring& name, int previewSlot) {
    g.cfg.pack = name;
    LoadCurrentPack();
    g.cfg.Save();
    SettingsSync();
    if (previewSlot >= 0) g.audio.PreviewSlot(previewSlot);
    else g.audio.Preview(true);
}

void PresetsChanged() {
    RebuildPackList();
    LoadCurrentPack();
    g.cfg.Save();
    SettingsSync();
}

void ApplyMouse(bool enabled) {
    g.cfg.mouse = enabled;
    g.cfg.Save();
    UpdateFocusState();
    if (enabled) g.audio.MouseDown(0);
}

void TargetsChanged() {
    g.cfg.Save();
    UpdateFocusState();
}

const wchar_t* PackDisplayName(const std::wstring& name) {
    if (name == L"Soft Water Droplet") return Tr(L"Water Droplet", L"しずく");
    if (name == L"Cozy Cream Switch") return Tr(L"Cream", L"くりーむ");
    const int preset = Config::PresetIndexOf(name, g.cfg.presets.size());
    if (preset >= 0) return g.cfg.presets[preset].name.c_str();
    return name.c_str();
}

bool AutoStartEnabled() { return !StoredAutoStartCommand().empty(); }

void SetAutoStart(bool enabled) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) return;
    if (enabled) {
        const std::wstring command = AutoStartCommand();
        RegSetValueExW(key, kRunValue, 0, REG_SZ, reinterpret_cast<const BYTE*>(command.c_str()),
                       static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteValueW(key, kRunValue);
    }
    RegCloseKey(key);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmdLine, int) {
    HANDLE mutex = CreateMutexW(nullptr, FALSE, kMutexName);
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (HWND existing = FindWindowW(kWindowClass, nullptr)) PostMessageW(existing, WM_APP_SHOW_SETTINGS, 0, 0);
        return 0;
    }

    g.inst = inst;
    const bool comReady = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));

    g.cfg.Load();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.lpszClassName = kWindowClass;
    RegisterClassExW(&wc);
    s_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    g.mainWnd = CreateWindowExW(0, kWindowClass, L"PokoType", WS_OVERLAPPED, 0, 0, 0, 0, nullptr, nullptr, inst, nullptr);
    if (!g.mainWnd) return 1;

    LoadIconMetric(inst, MAKEINTRESOURCEW(IDI_POKO), LIM_SMALL, &s_iconOn);
    LoadIconMetric(inst, MAKEINTRESOURCEW(IDI_POKO_OFF), LIM_SMALL, &s_iconOff);

    g.audio.Start();
    g.audio.SetVolume(g.cfg.volume);
    RebuildPackList();
    LoadCurrentPack();

    TraySet(NIM_ADD);

    s_foregroundHook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, WinEventProc, 0, 0,
                                       WINEVENT_OUTOFCONTEXT);
    s_restoreHook = SetWinEventHook(EVENT_SYSTEM_MINIMIZEEND, EVENT_SYSTEM_MINIMIZEEND, nullptr, WinEventProc, 0, 0,
                                    WINEVENT_OUTOFCONTEXT);
    UpdateFocusState();

    const std::wstring stored = StoredAutoStartCommand();
    if (!stored.empty() && _wcsicmp(stored.c_str(), AutoStartCommand().c_str()) != 0) SetAutoStart(true);

    const bool quietStart = cmdLine && wcsstr(cmdLine, kTrayArg);
    if (!quietStart && (g.cfg.firstRun || g.cfg.targets.empty())) ShowSettings();

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    UnwatchCaret();
    if (s_mouseHook) UnhookWindowsHookEx(s_mouseHook);
    if (s_keyboardHook) UnhookWindowsHookEx(s_keyboardHook);
    if (s_foregroundHook) UnhookWinEvent(s_foregroundHook);
    if (s_restoreHook) UnhookWinEvent(s_restoreHook);
    g.audio.Stop();
    g.cfg.Save();
    if (s_iconOn) DestroyIcon(s_iconOn);
    if (s_iconOff) DestroyIcon(s_iconOff);
    if (comReady) CoUninitialize();
    if (mutex) CloseHandle(mutex);
    return 0;
}
