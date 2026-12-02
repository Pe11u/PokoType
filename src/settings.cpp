#include "settings.h"

#include "app.h"
#include "focus.h"
#include "resource.h"
#include "ui.h"

#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <windowsx.h>

#include <cmath>

namespace {

using namespace Gdiplus;
using ui::Tr;

constexpr wchar_t kClass[] = L"PokoTypeSettings";
constexpr float kWidth = 720, kHeight = 500;
constexpr float kRowHeight = 32;
constexpr double kMaxSoundSeconds = 3.0;
constexpr UINT WM_END_RENAME = WM_APP + 20;
constexpr DWORD kDwmCaptionColor = 35;
constexpr DWORD kDwmTextColor = 36;

enum HitId {
    kNone, kMaster, kSlider, kPack, kAddPreset, kRename, kDelete, kFile, kClear,
    kApp, kAdd, kRefresh, kAutoStart, kMouse
};

struct Hit {
    RectF rc;
    int id;
    int arg;
};

struct AppRow {
    std::wstring exe, title;
    bool checked;
};

struct State {
    std::vector<Hit> hits;
    std::vector<AppRow> apps;
    int hoverId = kNone, hoverArg = 0;
    int pressId = kNone, pressArg = 0;
    bool dragging = false;
    bool tracking = false;
    bool autoStart = false;
    float scale = 1;
    float appScroll = 0, packScroll = 0;
    RectF sliderTrack, appList, packList, nameRect;
    std::unique_ptr<Font> fTitle, fBold, fText, fSmall;

    HWND edit = nullptr;
    HFONT editFont = nullptr;
    HBRUSH editBrush = nullptr;
    bool endingRename = false;
};

State* s = nullptr;

Preset* CurrentPreset() {
    const int index = g.cfg.CurrentPreset();
    return index >= 0 ? &g.cfg.presets[index] : nullptr;
}

void RefreshApps() {
    const std::vector<RunningApp> running = ListRunningApps();
    s->apps.clear();
    for (const auto& target : g.cfg.targets) {
        std::wstring title;
        for (const auto& app : running)
            if (_wcsicmp(app.exe.c_str(), target.c_str()) == 0) title = app.title;
        s->apps.push_back({target, title, true});
    }
    for (const auto& app : running)
        if (!g.cfg.IsTarget(app.exe.c_str())) s->apps.push_back({app.exe, app.title, false});
}

void CommitTargets() {
    g.cfg.targets.clear();
    for (const auto& app : s->apps)
        if (app.checked) g.cfg.targets.push_back(app.exe);
    TargetsChanged();
}

std::wstring FileName(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

void AddExe(HWND hwnd) {
    wchar_t file[MAX_PATH] = L"";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = Tr(L"Apps (*.exe)\0*.exe\0All files\0*.*\0", L"アプリ (*.exe)\0*.exe\0すべてのファイル\0*.*\0");
    ofn.lpstrFile = file;
    ofn.nMaxFile = ARRAYSIZE(file);
    ofn.lpstrTitle = Tr(L"Choose an app, or type its .exe name", L"アプリを選ぶか、.exe 名を入力してください");
    ofn.Flags = OFN_EXPLORER | OFN_HIDEREADONLY | OFN_NOCHANGEDIR | OFN_DONTADDTORECENT;
    if (!GetOpenFileNameW(&ofn)) return;

    std::wstring name = FileName(file);
    if (name.empty() || name.find(L'|') != std::wstring::npos) return;
    if (name.find(L'.') == std::wstring::npos) name += L".exe";
    if (!g.cfg.IsTarget(name.c_str())) {
        g.cfg.targets.push_back(name);
        TargetsChanged();
    }
    RefreshApps();
}

const wchar_t* SlotLabel(int slot) {
    switch (slot) {
    case kSlotKey: return Tr(L"Keys", L"キー");
    case kSlotEnter: return L"Enter";
    case kSlotClick: return Tr(L"Click", L"クリック");
    default: return Tr(L"Arrows", L"矢印キー");
    }
}

void ChooseSound(HWND hwnd, int slot) {
    if (!CurrentPreset()) return;
    wchar_t file[1024] = L"";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = Tr(L"Sounds (*.mp3;*.wav;*.ogg;*.m4a)\0*.mp3;*.wav;*.ogg;*.m4a\0All files\0*.*\0",
                         L"音声ファイル (*.mp3;*.wav;*.ogg;*.m4a)\0*.mp3;*.wav;*.ogg;*.m4a\0すべてのファイル\0*.*\0");
    ofn.lpstrFile = file;
    ofn.nMaxFile = ARRAYSIZE(file);
    const std::wstring title = std::wstring(Tr(L"Choose a sound: ", L"音を選ぶ：")) + SlotLabel(slot);
    ofn.lpstrTitle = title.c_str();
    ofn.Flags = OFN_EXPLORER | OFN_HIDEREADONLY | OFN_NOCHANGEDIR | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (!GetOpenFileNameW(&ofn)) return;

    Sound probe;
    if (!LoadSoundFile(file, probe)) {
        MessageBoxW(hwnd, Tr(L"That file could not be read as audio.", L"このファイルは音声として読み込めませんでした。"),
                    L"PokoType", MB_OK | MB_ICONINFORMATION);
        return;
    }

    const double seconds = static_cast<double>(probe.frames()) / probe.rate;
    if (seconds > kMaxSoundSeconds + 0.05) {
        wchar_t length[32];
        swprintf_s(length, L"%.1f", seconds);
        const std::wstring text =
            ui::Japanese() ? std::wstring(L"3秒以内の音声ファイルを選んでください。\n（このファイルは ") +
                                 (seconds >= 7.9 ? L"8秒以上" : std::wstring(L"約 ") + length + L" 秒") + L" あります）"
                           : std::wstring(L"Please choose a sound of 3 seconds or less.\n(This file is ") +
                                 (seconds >= 7.9 ? L"8 seconds or longer" : std::wstring(L"about ") + length + L" s") + L".)";
        MessageBoxW(hwnd, text.c_str(), L"PokoType", MB_OK | MB_ICONINFORMATION);
        return;
    }

    Preset* preset = CurrentPreset();
    if (!preset) return;
    preset->files[slot] = file;
    ApplyPack(g.cfg.pack, slot);
}

void ClearSound(int slot) {
    if (Preset* preset = CurrentPreset()) {
        preset->files[slot].clear();
        ApplyPack(g.cfg.pack, slot);
    }
}

void EndRename(HWND hwnd, bool keep) {
    if (!s->edit || s->endingRename) return;
    s->endingRename = true;
    if (keep) {
        wchar_t text[64];
        GetWindowTextW(s->edit, text, ARRAYSIZE(text));
        std::wstring name = text;
        const size_t first = name.find_first_not_of(L" \t"), last = name.find_last_not_of(L" \t");
        name = first == std::wstring::npos ? L"" : name.substr(first, last - first + 1);
        Preset* preset = CurrentPreset();
        if (preset && !name.empty() && name != preset->name) {
            preset->name = name;
            g.cfg.Save();
        }
    }
    DestroyWindow(s->edit);
    s->edit = nullptr;
    s->endingRename = false;
    InvalidateRect(hwnd, nullptr, FALSE);
}

LRESULT CALLBACK EditProc(HWND edit, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    switch (msg) {
    case WM_KEYDOWN:
        if (wp == VK_RETURN || wp == VK_ESCAPE) {
            PostMessageW(GetParent(edit), WM_END_RENAME, wp == VK_RETURN, 0);
            return 0;
        }
        break;
    case WM_CHAR:
        if (wp == L'\r' || wp == 27) return 0;
        break;
    case WM_KILLFOCUS:
        PostMessageW(GetParent(edit), WM_END_RENAME, 1, 0);
        break;
    }
    return DefSubclassProc(edit, msg, wp, lp);
}

void BeginRename(HWND hwnd) {
    Preset* preset = CurrentPreset();
    if (!preset || s->edit) return;

    const float k = s->scale;
    const int fontPx = static_cast<int>(std::lround(13.5f * k));
    if (!s->editFont)
        s->editFont = CreateFontW(-fontPx, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                  CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH,
                                  ui::Japanese() ? L"Yu Gothic UI" : L"Segoe UI");
    if (!s->editBrush) s->editBrush = CreateSolidBrush(RGB(255, 233, 238));

    const int height = fontPx + static_cast<int>(6 * k);
    const int x = static_cast<int>((s->nameRect.X + 14) * k);
    const int y = static_cast<int>((s->nameRect.Y + s->nameRect.Height / 2) * k) - height / 2;
    const int width = static_cast<int>((s->nameRect.Width - 26) * k);
    s->edit = CreateWindowExW(0, L"EDIT", preset->name.c_str(), WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, x, y, width,
                              height, hwnd, nullptr, g.inst, nullptr);
    if (!s->edit) return;
    SendMessageW(s->edit, WM_SETFONT, reinterpret_cast<WPARAM>(s->editFont), TRUE);
    SendMessageW(s->edit, EM_SETLIMITTEXT, 40, 0);
    SendMessageW(s->edit, EM_SETSEL, 0, -1);
    SetWindowSubclass(s->edit, EditProc, 1, 0);
    SetFocus(s->edit);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void AddPreset(HWND hwnd) {
    if (g.cfg.presets.size() >= kMaxPresets) {
        MessageBoxW(hwnd, Tr(L"That is the maximum number of presets.", L"プリセットはこれ以上追加できません。"), L"PokoType",
                    MB_OK | MB_ICONINFORMATION);
        return;
    }
    Preset preset;
    preset.name = std::wstring(Tr(L"Preset ", L"プリセット ")) + std::to_wstring(g.cfg.presets.size() + 1);
    g.cfg.presets.push_back(std::move(preset));
    g.cfg.pack = Config::PresetId(g.cfg.presets.size() - 1);
    PresetsChanged();
    s->packScroll = 1e6f;
    InvalidateRect(hwnd, nullptr, FALSE);
    UpdateWindow(hwnd);
    BeginRename(hwnd);
}

void DeletePreset(HWND hwnd) {
    const int index = g.cfg.CurrentPreset();
    if (index < 0) return;
    const std::wstring question =
        ui::Japanese() ? L"「" + g.cfg.presets[index].name + L"」を削除しますか？\n（音声ファイル自体は削除されません）"
                       : L"Delete \"" + g.cfg.presets[index].name + L"\"?\n(The audio files themselves are not deleted.)";
    if (MessageBoxW(hwnd, question.c_str(), L"PokoType", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return;
    if (g.cfg.CurrentPreset() != index) return;

    g.cfg.presets.erase(g.cfg.presets.begin() + index);
    g.cfg.pack = g.packs.empty() ? L"" : g.packs[0];
    PresetsChanged();
}

bool Hot(int id, int arg = 0) { return s->hoverId == id && s->hoverArg == arg; }

void AddHit(const RectF& rc, int id, int arg = 0) { s->hits.push_back({rc, id, arg}); }

void DrawMascot(Graphics& g2, float x, float y, float size, bool awake) {
    const float k = size / 32;
    ui::FillRound(g2, RectF(x + 2 * k, y + 6 * k, 28 * k, 24 * k), 7 * k, awake ? ui::kPinkDeep : Color(255, 190, 180, 186));
    ui::FillRound(g2, RectF(x + 4 * k, y + 3 * k, 24 * k, 21 * k), 6.5f * k, awake ? Color(255, 255, 211, 222) : Color(255, 232, 226, 229));
    SolidBrush ink(ui::kInk);
    Pen pen(ui::kInk, 1.5f * k);
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    if (awake) {
        g2.FillEllipse(&ink, x + 9.3f * k, y + 10.4f * k, 3.6f * k, 3.6f * k);
        g2.FillEllipse(&ink, x + 19.1f * k, y + 10.4f * k, 3.6f * k, 3.6f * k);
        g2.DrawArc(&pen, x + 13.2f * k, y + 11.6f * k, 5.6f * k, 5.2f * k, 25, 130);
    } else {
        g2.DrawArc(&pen, x + 9 * k, y + 9.5f * k, 4.2f * k, 4 * k, 20, 140);
        g2.DrawArc(&pen, x + 18.8f * k, y + 9.5f * k, 4.2f * k, 4 * k, 20, 140);
    }
}

void DrawToggle(Graphics& g2, const RectF& rc, bool on, bool hot) {
    ui::FillRound(g2, rc, rc.Height / 2, on ? (hot ? ui::kPinkDeep : ui::kPink) : (hot ? Color(255, 222, 207, 212) : ui::kOff));
    const float d = rc.Height - 6;
    SolidBrush knob(ui::kWhite);
    g2.FillEllipse(&knob, on ? rc.X + rc.Width - d - 3 : rc.X + 3, rc.Y + 3, d, d);
}

ui::Icon PackIcon(int index, int builtins) {
    static constexpr ui::Icon kBuiltin[] = {ui::Icon::Droplet, ui::Icon::Keyboard, ui::Icon::Shark};
    return index < builtins && index < static_cast<int>(std::size(kBuiltin)) ? kBuiltin[index] : ui::Icon::Heart;
}

void DrawButton(Graphics& g2, const RectF& rc, ui::Icon icon, const wchar_t* label, int id, bool primary) {
    const bool hot = Hot(id);
    if (primary) ui::FillRound(g2, rc, rc.Height / 2, hot ? ui::kPinkDeep : ui::kPink);
    else ui::FillRound(g2, rc, rc.Height / 2, hot ? ui::kPinkHover : ui::kPinkSoft);
    const Color color = primary ? ui::kWhite : ui::kInk;
    const float iconSize = 15, gap = 6;
    const float textW = ui::TextWidth(g2, label, *s->fBold);
    const float left = rc.X + (rc.Width - (iconSize + gap + textW)) / 2;
    ui::DrawIcon(g2, icon, left + iconSize / 2, rc.Y + rc.Height / 2, iconSize, color, 2.4f);
    ui::Text(g2, label, RectF(left + iconSize + gap, rc.Y, textW + 4, rc.Height), *s->fBold, color);
    AddHit(rc, id);
}

void DrawRoundIcon(Graphics& g2, const RectF& rc, ui::Icon icon, bool hot, Color idle) {
    SolidBrush back(hot ? ui::kPink : idle);
    g2.FillEllipse(&back, rc);
    ui::DrawIcon(g2, icon, rc.X + rc.Width / 2, rc.Y + rc.Height / 2, rc.Width * 0.52f, hot ? ui::kWhite : ui::kInkSoft, 2.4f);
}

void DrawScrollThumb(Graphics& g2, const RectF& area, float content, float scroll) {
    const float maxScroll = content - area.Height;
    if (maxScroll <= 0) return;
    const float thumbH = std::max(24.0f, area.Height * area.Height / content);
    const float thumbY = area.Y + (area.Height - thumbH) * (scroll / maxScroll);
    ui::FillRound(g2, RectF(area.X + area.Width - 4, thumbY, 4, thumbH), 2, ui::kPinkHover);
}

void DrawPackList(Graphics& g2, const RectF& area) {
    s->packList = area;
    const float content = g.packs.size() * kRowHeight;
    s->packScroll = std::clamp(s->packScroll, 0.0f, std::max(0.0f, content - area.Height));
    const int builtins = static_cast<int>(g.packs.size() - g.cfg.presets.size());

    const GraphicsState saved = g2.Save();
    g2.SetClip(area);
    for (size_t i = 0; i < g.packs.size(); ++i) {
        const RectF row(area.X, area.Y + i * kRowHeight - s->packScroll, area.Width - 8, kRowHeight);
        if (row.Y + row.Height < area.Y || row.Y > area.Y + area.Height) continue;
        const int index = static_cast<int>(i);
        const bool selected = g.packs[i] == g.cfg.pack, hot = Hot(kPack, index);
        const RectF pill(row.X, row.Y + 2, row.Width, row.Height - 4);
        if (selected) ui::FillRound(g2, pill, 12, hot ? ui::kPinkDeep : ui::kPink);
        else if (hot) ui::FillRound(g2, pill, 12, ui::kPinkSoft);
        ui::DrawIcon(g2, PackIcon(index, builtins), row.X + 20, row.Y + row.Height / 2, 18,
                     selected ? ui::kWhite : ui::kPinkDeep);
        ui::Text(g2, PackDisplayName(g.packs[i]), RectF(row.X + 38, row.Y, row.Width - 46, row.Height),
                 selected ? *s->fBold : *s->fText, selected ? ui::kWhite : ui::kInk);
        RectF visible = row;
        visible.Intersect(area);
        AddHit(visible, kPack, index);
    }
    g2.Restore(saved);
    DrawScrollThumb(g2, area, content, s->packScroll);
}

void DrawFileSlot(Graphics& g2, const RectF& rc, const Preset& preset, int slot) {
    const std::wstring& path = preset.files[slot];
    const bool hot = Hot(kFile, slot);
    ui::FillRound(g2, rc, rc.Height / 2, hot ? ui::kPinkHover : ui::kPinkSoft);
    ui::Text(g2, SlotLabel(slot), RectF(rc.X + 12, rc.Y, 52, rc.Height), *s->fSmall, ui::kInkSoft);
    const bool chosen = !path.empty();
    const float right = chosen ? 28.0f : 8.0f;
    ui::Text(g2, chosen ? FileName(path) : Tr(L"Choose", L"選ぶ"), RectF(rc.X + 62, rc.Y, rc.Width - 62 - right, rc.Height),
             *s->fText, chosen ? ui::kInk : ui::kInkSoft);
    AddHit(rc, kFile, slot);
    if (chosen) {
        const RectF x(rc.X + rc.Width - 25, rc.Y + (rc.Height - 20) / 2, 20, 20);
        DrawRoundIcon(g2, x, ui::Icon::X, Hot(kClear, slot), ui::kWhite);
        AddHit(x, kClear, slot);
    }
}

void DrawPresetEditor(Graphics& g2, float x, float y, float w) {
    const Preset* preset = CurrentPreset();
    if (!preset) {
        s->nameRect = RectF();
        ui::Text(g2, Tr(L"This is a built-in sound.", L"内蔵のサウンドです。"), RectF(x, y + 22, w, 20), *s->fSmall, ui::kInkSoft,
                 StringAlignmentCenter);
        ui::Text(g2, Tr(L"Make a preset to use your own sound files.", L"プリセットを作ると、自分の音声ファイルを使えます。"),
                 RectF(x, y + 44, w, 20), *s->fSmall, ui::kInkSoft, StringAlignmentCenter);
        return;
    }

    const RectF name(x, y, w - 38, 30);
    s->nameRect = name;
    ui::FillRound(g2, name, 15, Hot(kRename) && !s->edit ? ui::kPinkHover : ui::kPinkSoft);
    if (!s->edit) {
        ui::Text(g2, preset->name, RectF(name.X + 14, name.Y, name.Width - 46, name.Height), *s->fBold, ui::kInk);
        ui::DrawIcon(g2, ui::Icon::Pencil, name.X + name.Width - 20, name.Y + name.Height / 2, 14, ui::kInkSoft);
        AddHit(name, kRename);
    }
    const RectF del(x + w - 30, y, 30, 30);
    DrawRoundIcon(g2, del, ui::Icon::Trash, Hot(kDelete), ui::kPinkSoft);
    AddHit(del, kDelete);

    for (int slot = 0; slot < kSlotCount; ++slot)
        DrawFileSlot(g2, RectF(x + (slot % 2) * (w / 2 + 4), y + 38 + (slot / 2) * 36, w / 2 - 4, 30), *preset, slot);
}

void DrawCard(Graphics& g2, const RectF& rc) {
    ui::FillRound(g2, rc, 18, ui::kCard);
    ui::StrokeRound(g2, rc, 18, ui::kCardBorder, 1.2f);
}

void DrawAppList(Graphics& g2, const RectF& area) {
    s->appList = area;
    const float content = s->apps.size() * kRowHeight;
    s->appScroll = std::clamp(s->appScroll, 0.0f, std::max(0.0f, content - area.Height));

    if (s->apps.empty()) {
        ui::Text(g2, Tr(L"No apps with a window right now", L"ウィンドウを開いているアプリがありません"), area, *s->fText,
                 ui::kInkSoft, StringAlignmentCenter);
        return;
    }

    const GraphicsState saved = g2.Save();
    g2.SetClip(area);
    for (size_t i = 0; i < s->apps.size(); ++i) {
        const RectF row(area.X, area.Y + i * kRowHeight - s->appScroll, area.Width - 8, kRowHeight);
        if (row.Y + row.Height < area.Y || row.Y > area.Y + area.Height) continue;
        const AppRow& app = s->apps[i];
        const int index = static_cast<int>(i);
        if (Hot(kApp, index)) ui::FillRound(g2, RectF(row.X, row.Y + 1, row.Width, row.Height - 2), 10, ui::kPinkSoft);

        const RectF box(row.X + 8, row.Y + (row.Height - 18) / 2, 18, 18);
        if (app.checked) {
            SolidBrush fill(ui::kPink);
            g2.FillEllipse(&fill, box);
            ui::DrawIcon(g2, ui::Icon::Check, box.X + 9, box.Y + 9.2f, 12, ui::kWhite, 3.4f);
        } else {
            Pen ring(Color(255, 236, 205, 213), 1.6f);
            g2.DrawEllipse(&ring, box.X + 0.8f, box.Y + 0.8f, box.Width - 1.6f, box.Height - 1.6f);
        }

        const float nameX = row.X + 34;
        const float nameW = std::min(ui::TextWidth(g2, app.exe, app.checked ? *s->fBold : *s->fText) + 4, row.Width - 40);
        ui::Text(g2, app.exe, RectF(nameX, row.Y, nameW, row.Height), app.checked ? *s->fBold : *s->fText, ui::kInk);
        const float titleX = nameX + nameW + 6;
        if (titleX < row.X + row.Width - 30)
            ui::Text(g2, app.title, RectF(titleX, row.Y, row.X + row.Width - 6 - titleX, row.Height), *s->fSmall, ui::kInkSoft);

        RectF visible = row;
        visible.Intersect(area);
        AddHit(visible, kApp, index);
    }
    g2.Restore(saved);
    DrawScrollThumb(g2, area, content, s->appScroll);
}

void DrawToggleRow(Graphics& g2, float x, float y, float w, const wchar_t* label, bool on, int id) {
    ui::Text(g2, label, RectF(x, y, w - 60, 26), *s->fText, ui::kInk);
    DrawToggle(g2, RectF(x + w - 42, y + 2, 42, 22), on, Hot(id));
    AddHit(RectF(x, y, w, 26), id);
}

void Paint(Graphics& g2) {
    g2.Clear(ui::kBackground);
    s->hits.clear();

    DrawMascot(g2, 22, 18, 40, g.cfg.enabled);
    ui::Text(g2, L"PokoType", RectF(74, 18, 300, 40), *s->fTitle, ui::kInk);
    ui::Text(g2, g.cfg.enabled ? Tr(L"On", L"オン") : Tr(L"Off", L"オフ"), RectF(kWidth - 170, 24, 84, 28), *s->fBold,
             g.cfg.enabled ? ui::kPinkDeep : ui::kInkSoft, StringAlignmentFar);
    const RectF master(kWidth - 78, 24, 54, 28);
    DrawToggle(g2, master, g.cfg.enabled, Hot(kMaster));
    AddHit(master, kMaster);

    const RectF left(16, 76, 336, 408);
    DrawCard(g2, left);
    const float x = left.X + 16, w = left.Width - 32;
    float y = left.Y + 14;

    ui::Text(g2, Tr(L"Volume", L"音量"), RectF(x, y, 60, 32), *s->fBold, ui::kInk);
    const RectF track(x + 66, y + 13, w - 66 - 48, 6);
    s->sliderTrack = track;
    const float t = g.cfg.volume / 100.0f;
    ui::FillRound(g2, track, 3, ui::kOff);
    ui::FillRound(g2, RectF(track.X, track.Y, track.Width * t, track.Height), 3, ui::kPink);
    {
        const float cx = track.X + track.Width * t, cy = track.Y + 3;
        const float r = (Hot(kSlider) || s->dragging) ? 10.0f : 9.0f;
        SolidBrush white(ui::kWhite);
        Pen rim(ui::kPink, 2.4f);
        g2.FillEllipse(&white, cx - r, cy - r, 2 * r, 2 * r);
        g2.DrawEllipse(&rim, cx - r, cy - r, 2 * r, 2 * r);
    }
    ui::Text(g2, std::to_wstring(g.cfg.volume) + L"%", RectF(x + w - 46, y, 46, 32), *s->fText, ui::kInkSoft, StringAlignmentFar);
    AddHit(RectF(track.X - 10, y, track.Width + 20, 32), kSlider);
    y += 40;

    ui::Text(g2, Tr(L"Sound", L"サウンド"), RectF(x, y, w, 18), *s->fSmall, ui::kInkSoft);
    y += 22;
    DrawPackList(g2, RectF(left.X + 10, y, left.Width - 20, 5 * kRowHeight));
    y += 5 * kRowHeight + 8;
    DrawButton(g2, RectF(x, y, w, 30), ui::Icon::Plus, Tr(L"New preset", L"新しいプリセット"), kAddPreset, false);
    y += 42;
    DrawPresetEditor(g2, x, y, w);

    const RectF right(368, 76, 336, 408);
    DrawCard(g2, right);
    const float rx = right.X + 16, rw = right.Width - 32;
    ui::Text(g2, Tr(L"Play only while typing in", L"音を鳴らすアプリ"), RectF(rx, right.Y + 12, 220, 24), *s->fBold, ui::kInk);
    DrawAppList(g2, RectF(right.X + 8, right.Y + 42, right.Width - 16, 7 * kRowHeight));
    float ry = right.Y + 42 + 7 * kRowHeight + 10;
    DrawButton(g2, RectF(rx, ry, 168, 32), ui::Icon::Plus, Tr(L"Add an app", L"アプリを追加"), kAdd, true);
    DrawButton(g2, RectF(rx + 176, ry, 128, 32), ui::Icon::Refresh, Tr(L"Refresh", L"更新"), kRefresh, false);
    ry += 44;
    {
        SolidBrush line(ui::kCardBorder);
        g2.FillRectangle(&line, rx, ry, rw, 1.2f);
    }
    ry += 9;
    DrawToggleRow(g2, rx, ry, rw, Tr(L"Mouse button sounds", L"マウスボタンの音も鳴らす"), g.cfg.mouse, kMouse);
    ry += 32;
    DrawToggleRow(g2, rx, ry, rw, Tr(L"Start with Windows", L"Windows の起動時に開始"), s->autoStart, kAutoStart);
}

PointF ToLayout(LPARAM lp) { return PointF(GET_X_LPARAM(lp) / s->scale, GET_Y_LPARAM(lp) / s->scale); }

const Hit* HitTest(PointF p) {
    for (auto it = s->hits.rbegin(); it != s->hits.rend(); ++it)
        if (it->rc.Contains(p)) return &*it;
    return nullptr;
}

void DragVolume(HWND hwnd, float x, bool commit) {
    const float t = std::clamp((x - s->sliderTrack.X) / s->sliderTrack.Width, 0.0f, 1.0f);
    ApplyVolume(static_cast<int>(std::lround(t * 100)), commit);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void Activate(HWND hwnd, int id, int arg) {
    switch (id) {
    case kMaster:
        ApplyEnabled(!g.cfg.enabled);
        break;
    case kPack:
        if (static_cast<size_t>(arg) < g.packs.size()) ApplyPack(g.packs[arg]);
        break;
    case kAddPreset:
        AddPreset(hwnd);
        break;
    case kRename:
        BeginRename(hwnd);
        break;
    case kDelete:
        DeletePreset(hwnd);
        break;
    case kFile:
        ChooseSound(hwnd, arg);
        break;
    case kClear:
        ClearSound(arg);
        break;
    case kApp:
        if (static_cast<size_t>(arg) < s->apps.size()) {
            s->apps[arg].checked = !s->apps[arg].checked;
            CommitTargets();
        }
        break;
    case kAdd:
        AddExe(hwnd);
        break;
    case kRefresh:
        RefreshApps();
        break;
    case kMouse:
        ApplyMouse(!g.cfg.mouse);
        break;
    case kAutoStart:
        SetAutoStart(!AutoStartEnabled());
        s->autoStart = AutoStartEnabled();
        break;
    }
    if (s) InvalidateRect(hwnd, nullptr, FALSE);
}

void MakeFonts() {
    s->fTitle = ui::MakeFont(22, true);
    s->fBold = ui::MakeFont(13.5f, true);
    s->fText = ui::MakeFont(13.5f, false);
    s->fSmall = ui::MakeFont(12, false);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (!s) return DefWindowProcW(hwnd, msg, wp, lp);

    switch (msg) {
    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bitmap = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
        HGDIOBJ old = SelectObject(mem, bitmap);
        {
            Graphics graphics(mem);
            graphics.SetSmoothingMode(SmoothingModeAntiAlias);
            graphics.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
            graphics.ScaleTransform(s->scale, s->scale);
            Paint(graphics);
        }
        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old);
        DeleteObject(bitmap);
        DeleteDC(mem);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_CTLCOLOREDIT:
        if (s->editBrush) {
            SetBkColor(reinterpret_cast<HDC>(wp), RGB(255, 233, 238));
            SetTextColor(reinterpret_cast<HDC>(wp), ui::kInkRef);
            return reinterpret_cast<LRESULT>(s->editBrush);
        }
        break;

    case WM_END_RENAME:
        EndRename(hwnd, wp != 0);
        return 0;

    case WM_MOUSEMOVE: {
        const PointF p = ToLayout(lp);
        if (s->dragging) {
            DragVolume(hwnd, p.X, false);
            return 0;
        }
        if (!s->tracking) {
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&tme);
            s->tracking = true;
        }
        const Hit* hit = HitTest(p);
        const int id = hit ? hit->id : kNone, arg = hit ? hit->arg : 0;
        if (id != s->hoverId || arg != s->hoverArg) {
            s->hoverId = id;
            s->hoverArg = arg;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }

    case WM_MOUSELEAVE:
        s->tracking = false;
        if (s->hoverId != kNone) {
            s->hoverId = kNone;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;

    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT && reinterpret_cast<HWND>(wp) == hwnd) {
            SetCursor(LoadCursorW(nullptr, s->hoverId != kNone ? IDC_HAND : IDC_ARROW));
            return TRUE;
        }
        break;

    case WM_LBUTTONDOWN: {
        if (s->edit) EndRename(hwnd, true);
        const PointF p = ToLayout(lp);
        const Hit* hit = HitTest(p);
        s->pressId = hit ? hit->id : kNone;
        s->pressArg = hit ? hit->arg : 0;
        if (s->pressId == kSlider) {
            s->dragging = true;
            SetCapture(hwnd);
            DragVolume(hwnd, p.X, false);
        }
        return 0;
    }

    case WM_LBUTTONUP: {
        const PointF p = ToLayout(lp);
        if (s->dragging) {
            s->dragging = false;
            ReleaseCapture();
            DragVolume(hwnd, p.X, true);
            return 0;
        }
        const Hit* hit = HitTest(p);
        const int id = s->pressId, arg = s->pressArg;
        s->pressId = kNone;
        if (hit && hit->id == id && hit->arg == arg) Activate(hwnd, id, arg);
        return 0;
    }

    case WM_CAPTURECHANGED:
        s->dragging = false;
        return 0;

    case WM_MOUSEWHEEL: {
        POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(hwnd, &pt);
        const PointF p(pt.x / s->scale, pt.y / s->scale);
        const float step = GET_WHEEL_DELTA_WPARAM(wp) / 120.0f * kRowHeight * 1.5f;
        if (s->appList.Contains(p)) {
            s->appScroll -= step;
        } else if (s->packList.Contains(p)) {
            s->packScroll -= step;
        } else if (RectF(s->sliderTrack.X - 80, s->sliderTrack.Y - 14, s->sliderTrack.Width + 140, 34).Contains(p)) {
            ApplyVolume(g.cfg.volume + (GET_WHEEL_DELTA_WPARAM(wp) > 0 ? 5 : -5), true);
        }
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }

    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) DestroyWindow(hwnd);
        else if (wp == VK_F5) { RefreshApps(); InvalidateRect(hwnd, nullptr, FALSE); }
        else if (wp == VK_F2) BeginRename(hwnd);
        return 0;

    case WM_ACTIVATE:
        if (LOWORD(wp) != WA_INACTIVE) {
            s->autoStart = AutoStartEnabled();
            RefreshApps();
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        break;

    case WM_DPICHANGED: {
        if (s->edit) EndRename(hwnd, true);
        s->scale = HIWORD(wp) / 96.0f;
        if (s->editFont) DeleteObject(s->editFont);
        s->editFont = nullptr;
        const RECT* suggested = reinterpret_cast<const RECT*>(lp);
        SetWindowPos(hwnd, nullptr, suggested->left, suggested->top, suggested->right - suggested->left,
                     suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }

    case WM_CLOSE:
        if (s->edit) EndRename(hwnd, true);
        DestroyWindow(hwnd);
        return 0;

    case WM_NCDESTROY: {
        g.settingsWnd = nullptr;
        State* state = s;
        s = nullptr;
        if (state->editFont) DeleteObject(state->editFont);
        if (state->editBrush) DeleteObject(state->editBrush);
        delete state;
        ui::Release();
        break;
    }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

}

void ShowSettings() {
    if (!g.settingsWnd) {
        static bool registered = false;
        if (!registered) {
            WNDCLASSEXW wc{};
            wc.cbSize = sizeof(wc);
            wc.lpfnWndProc = WndProc;
            wc.hInstance = g.inst;
            wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            wc.hIcon = LoadIconW(g.inst, MAKEINTRESOURCEW(IDI_POKO));
            wc.hIconSm = static_cast<HICON>(LoadImageW(g.inst, MAKEINTRESOURCEW(IDI_POKO), IMAGE_ICON,
                                                       GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));
            wc.lpszClassName = kClass;
            RegisterClassExW(&wc);
            registered = true;
        }

        POINT cursor;
        GetCursorPos(&cursor);
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST), &mi);
        const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;

        ui::Acquire();
        s = new State;
        HWND hwnd = CreateWindowExW(0, kClass, L"PokoType", style, mi.rcWork.left, mi.rcWork.top, 100, 100, nullptr, nullptr,
                                    g.inst, nullptr);
        if (!hwnd) {
            delete s;
            s = nullptr;
            ui::Release();
            return;
        }
        g.settingsWnd = hwnd;

        const UINT dpi = GetDpiForWindow(hwnd);
        s->scale = dpi / 96.0f;
        s->autoStart = AutoStartEnabled();
        MakeFonts();
        RefreshApps();

        RECT rc{0, 0, static_cast<LONG>(std::lround(kWidth * s->scale)), static_cast<LONG>(std::lround(kHeight * s->scale))};
        AdjustWindowRectExForDpi(&rc, style, FALSE, 0, dpi);
        const int w = rc.right - rc.left, h = rc.bottom - rc.top;
        SetWindowPos(hwnd, nullptr, mi.rcWork.left + (mi.rcWork.right - mi.rcWork.left - w) / 2,
                     mi.rcWork.top + (mi.rcWork.bottom - mi.rcWork.top - h) / 2, w, h, SWP_NOZORDER | SWP_NOACTIVATE);

        const COLORREF caption = ui::kBackgroundRef, text = ui::kInkRef;
        DwmSetWindowAttribute(hwnd, kDwmCaptionColor, &caption, sizeof(caption));
        DwmSetWindowAttribute(hwnd, kDwmTextColor, &text, sizeof(text));
    }
    ShowWindow(g.settingsWnd, IsIconic(g.settingsWnd) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(g.settingsWnd);
}

void SettingsSync() {
    if (g.settingsWnd) InvalidateRect(g.settingsWnd, nullptr, FALSE);
}
