#include "config.h"

#include <windows.h>
#include <shlobj.h>

#include <algorithm>

namespace {

constexpr wchar_t kSection[] = L"PokoType";
constexpr const wchar_t* kSlotKeys[kSlotCount] = {L"KeySound", L"EnterSound", L"ClickSound", L"MoveSound"};

constexpr const wchar_t* kLegacyKeys[kSlotCount] = {L"CustomKeySound", L"CustomEnterSound", L"CustomClickSound",
                                                    L"CustomMoveSound"};

std::wstring ConfigPath() { return AppDataDir() + L"\\config.ini"; }

std::wstring PresetSection(size_t index) { return L"Preset" + std::to_wstring(index); }

std::wstring ReadString(const wchar_t* section, const wchar_t* key, const std::wstring& path) {
    wchar_t buf[8192];
    GetPrivateProfileStringW(section, key, L"", buf, ARRAYSIZE(buf), path.c_str());
    return buf;
}

}

std::wstring ExeDir() {
    wchar_t buf[1024];
    DWORD n = GetModuleFileNameW(nullptr, buf, ARRAYSIZE(buf));
    std::wstring path(buf, n);
    size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"." : path.substr(0, slash);
}

std::wstring AppDataDir() {
    std::wstring dir;
    PWSTR roaming = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_CREATE, nullptr, &roaming))) {
        dir = roaming;
        dir += L"\\PokoType";
        CreateDirectoryW(dir.c_str(), nullptr);
    } else {
        dir = ExeDir();
    }
    CoTaskMemFree(roaming);
    return dir;
}

int Config::PresetIndexOf(const std::wstring& id, size_t count) {
    if (id.size() < 2 || id[0] != L'#') return -1;
    size_t index = 0;
    for (size_t i = 1; i < id.size(); ++i) {
        if (id[i] < L'0' || id[i] > L'9' || index > 100000) return -1;
        index = index * 10 + (id[i] - L'0');
    }
    return index < count ? static_cast<int>(index) : -1;
}

void Config::Load() {
    const std::wstring path = ConfigPath();
    firstRun = GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES;

    enabled = GetPrivateProfileIntW(kSection, L"Enabled", 1, path.c_str()) != 0;
    volume = std::clamp(static_cast<int>(GetPrivateProfileIntW(kSection, L"Volume", 30, path.c_str())), 0, 100);
    mouse = GetPrivateProfileIntW(kSection, L"MouseButtons", 0, path.c_str()) != 0;
    pack = ReadString(kSection, L"SoundPack", path);

    presets.clear();
    storedPresets = std::min<size_t>(GetPrivateProfileIntW(kSection, L"PresetCount", 0, path.c_str()), kMaxPresets);
    for (size_t i = 0; i < storedPresets; ++i) {
        const std::wstring section = PresetSection(i);
        Preset preset;
        preset.name = ReadString(section.c_str(), L"Name", path);
        for (int slot = 0; slot < kSlotCount; ++slot) preset.files[slot] = ReadString(section.c_str(), kSlotKeys[slot], path);
        presets.push_back(std::move(preset));
    }

    Preset legacy;
    bool legacyUsed = pack == L"Custom";
    for (int slot = 0; slot < kSlotCount; ++slot) {
        legacy.files[slot] = ReadString(kSection, kLegacyKeys[slot], path);
        legacyUsed = legacyUsed || !legacy.files[slot].empty();
    }
    if (legacyUsed && presets.size() < kMaxPresets) {
        legacy.name = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_JAPANESE ? L"プリセット 1" : L"Preset 1";
        presets.push_back(std::move(legacy));
        if (pack == L"Custom") pack = PresetId(presets.size() - 1);
    }

    targets.clear();
    const std::wstring all = ReadString(kSection, L"Targets", path);
    size_t start = 0;
    while (start <= all.size()) {
        size_t end = all.find(L'|', start);
        if (end == std::wstring::npos) end = all.size();
        std::wstring item = all.substr(start, end - start);
        if (!item.empty() && !IsTarget(item.c_str())) targets.push_back(std::move(item));
        start = end + 1;
    }
}

void Config::Save() const {
    const std::wstring path = ConfigPath();

    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f != INVALID_HANDLE_VALUE) {
        const BYTE bom[] = {0xFF, 0xFE};
        DWORD written = 0;
        WriteFile(f, bom, sizeof(bom), &written, nullptr);
        CloseHandle(f);
    }

    std::wstring joined;
    for (const auto& t : targets) {
        if (!joined.empty()) joined += L'|';
        joined += t;
    }

    std::wstring main;
    auto add = [&main](const wchar_t* key, const std::wstring& value) {
        main += key;
        main += L'=';
        main += value;
        main += L'\0';
    };
    add(L"Enabled", enabled ? L"1" : L"0");
    add(L"Volume", std::to_wstring(volume));
    add(L"MouseButtons", mouse ? L"1" : L"0");
    add(L"SoundPack", pack);
    add(L"PresetCount", std::to_wstring(presets.size()));
    add(L"Targets", joined);
    main += L'\0';
    WritePrivateProfileSectionW(kSection, main.c_str(), path.c_str());

    for (size_t i = 0; i < presets.size(); ++i) {
        std::wstring data = L"Name=" + presets[i].name + L'\0';
        for (int slot = 0; slot < kSlotCount; ++slot)
            data += std::wstring(kSlotKeys[slot]) + L"=" + presets[i].files[slot] + L'\0';
        data += L'\0';
        WritePrivateProfileSectionW(PresetSection(i).c_str(), data.c_str(), path.c_str());
    }
    for (size_t i = presets.size(); i < storedPresets; ++i)
        WritePrivateProfileStringW(PresetSection(i).c_str(), nullptr, nullptr, path.c_str());
    storedPresets = presets.size();
}

bool Config::IsTarget(const wchar_t* exe) const {
    for (const auto& t : targets)
        if (_wcsicmp(t.c_str(), exe) == 0) return true;
    return false;
}
