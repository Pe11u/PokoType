#pragma once
#include <string>
#include <vector>

#include "sounds.h"

struct Preset {
    std::wstring name;
    std::wstring files[kSlotCount];
};

constexpr size_t kMaxPresets = 30;

struct Config {
    bool enabled = true;
    int volume = 30;
    bool mouse = false;
    std::wstring pack;
    std::vector<Preset> presets;
    std::vector<std::wstring> targets;
    bool firstRun = false;

    void Load();
    void Save() const;
    bool IsTarget(const wchar_t* exe) const;

    static std::wstring PresetId(size_t index) { return L"#" + std::to_wstring(index); }
    static int PresetIndexOf(const std::wstring& id, size_t count);
    int CurrentPreset() const { return PresetIndexOf(pack, presets.size()); }

    mutable size_t storedPresets = 0;
};

std::wstring ExeDir();
std::wstring AppDataDir();
