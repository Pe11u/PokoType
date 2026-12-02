#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct Sound {
    std::vector<float> pcm;
    uint32_t rate = 48000;
    uint16_t channels = 1;

    size_t frames() const { return pcm.size() / channels; }
};

struct SoundPack {
    std::wstring name;
    std::vector<Sound> keys;
    std::vector<Sound> enter;
    std::vector<Sound> move;
    std::vector<Sound> mouse;
    std::vector<Sound> mouseOther;
    std::vector<float> keySteps;
    float gain = 1.0f;
    float enterGain = 1.0f;
    bool fixedPitch = false;
    bool tunedMove = true;
    bool tunedMouse = true;
};

enum SoundSlot { kSlotKey, kSlotEnter, kSlotClick, kSlotMove, kSlotCount };

std::vector<std::wstring> ListSoundPacks();

std::unique_ptr<SoundPack> LoadSoundPack(const std::wstring& name, const std::wstring* customFiles);

bool LoadSoundFile(const std::wstring& path, Sound& out);

bool DecodeOggVorbis(const uint8_t* data, size_t size, uint32_t maxSeconds, Sound& out);
