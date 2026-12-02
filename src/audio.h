#pragma once
#include "sounds.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>

class AudioEngine {
public:
    AudioEngine();
    ~AudioEngine();

    void Start();
    void Stop();

    void SetPack(std::unique_ptr<SoundPack> pack);
    void SetVolume(int percent);
    void KeyDown(unsigned vk, bool repeat = false);
    void MouseDown(int button);
    void PreviewSlot(int slot);
    void Preview(bool withEnter);

private:
    struct Voice {
        const Sound* sound = nullptr;
        double pos = 0;
        double rate = 1;
        float gain = 1;
        unsigned delay = 0;
        uint32_t serial = 0;
    };
    static constexpr int kVoices = 32;

    void ThreadMain();
    bool Mix(float* out, unsigned frames, unsigned outRate);
    void StartVoice(const Sound* sound, double rate, float gain, unsigned delay);
    bool AnyVoice();
    void DropVoices();
    float Rand();
    size_t PickVariant(size_t count, int& last);

    std::mutex mu_;
    Voice voices_[kVoices];
    std::unique_ptr<SoundPack> pack_;
    uint32_t serial_ = 0;
    uint32_t rng_ = 0x9E3779B9u;
    int lastKey_ = -1, lastEnter_ = -1, lastNote_ = -1, lastMouse_ = -1;

    std::atomic<float> volume_{0.5f};
    std::atomic<bool> quit_{false};
    std::atomic<bool> deviceDirty_{false};
    float limiterEnv_ = 0;

    void* wake_ = nullptr;
    void* bufferEvent_ = nullptr;
    std::thread thread_;
};
