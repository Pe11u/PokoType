#include "audio.h"

#include <windows.h>
#include <mmreg.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <avrt.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {

constexpr float kVoiceGain = 0.6f;
constexpr float kLimiterCeiling = 0.9f;
constexpr float kPitchSpread = 0.015f;
constexpr float kRepeatGain = 0.75f;
constexpr float kMouseGain = 0.7f;
constexpr float kMoveGain = 0.35f;

const GUID kSubtypeIeeeFloat = {0x00000003, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};

bool IsFloat32(const WAVEFORMATEX* f) {
    if (f->wBitsPerSample != 32) return false;
    if (f->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) return true;
    return f->wFormatTag == WAVE_FORMAT_EXTENSIBLE && f->cbSize >= 22 &&
           IsEqualGUID(reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(f)->SubFormat, kSubtypeIeeeFloat);
}

struct Device {
    ComPtr<IAudioClient> client;
    ComPtr<IAudioRenderClient> render;
    UINT32 bufferFrames = 0;
    UINT32 channels = 2;
    UINT32 rate = 48000;

    void Close() {
        if (client) client->Stop();
        render.Reset();
        client.Reset();
    }
};

bool OpenDevice(IMMDeviceEnumerator* enumerator, HANDLE bufferEvent, Device& dev) {
    dev.Close();
    ComPtr<IMMDevice> endpoint;
    if (FAILED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &endpoint))) return false;

    bool ready = false;

    {
        ComPtr<IAudioClient> client;
        ComPtr<IAudioClient3> client3;
        WAVEFORMATEX* mix = nullptr;
        if (SUCCEEDED(endpoint->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client)) &&
            SUCCEEDED(client.As(&client3)) && SUCCEEDED(client->GetMixFormat(&mix)) && IsFloat32(mix)) {
            UINT32 defPeriod = 0, fundamental = 0, minPeriod = 0, maxPeriod = 0;
            if (SUCCEEDED(client3->GetSharedModeEnginePeriod(mix, &defPeriod, &fundamental, &minPeriod, &maxPeriod)) &&
                SUCCEEDED(client3->InitializeSharedAudioStream(AUDCLNT_STREAMFLAGS_EVENTCALLBACK, minPeriod, mix, nullptr))) {
                dev.client = client;
                dev.channels = mix->nChannels;
                dev.rate = mix->nSamplesPerSec;
                ready = true;
            }
        }
        CoTaskMemFree(mix);
    }

    if (!ready) {
        ComPtr<IAudioClient> client;
        WAVEFORMATEX fmt{};
        fmt.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
        fmt.nChannels = 2;
        fmt.nSamplesPerSec = 48000;
        fmt.wBitsPerSample = 32;
        fmt.nBlockAlign = 8;
        fmt.nAvgBytesPerSec = fmt.nSamplesPerSec * fmt.nBlockAlign;
        if (FAILED(endpoint->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client)) ||
            FAILED(client->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                      AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                                          AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                                      0, 0, &fmt, nullptr)))
            return false;
        dev.client = client;
        dev.channels = 2;
        dev.rate = 48000;
    }

    if (FAILED(dev.client->SetEventHandle(bufferEvent)) || FAILED(dev.client->GetBufferSize(&dev.bufferFrames)) ||
        FAILED(dev.client->GetService(IID_PPV_ARGS(&dev.render))) || dev.bufferFrames == 0) {
        dev.Close();
        return false;
    }
    return true;
}

class DeviceNotifier final : public IMMNotificationClient {
public:
    DeviceNotifier(std::atomic<bool>& dirty, HANDLE wake) : dirty_(dirty), wake_(wake) {}

    STDMETHODIMP QueryInterface(REFIID riid, void** out) override {
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IMMNotificationClient)) {
            *out = static_cast<IMMNotificationClient*>(this);
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }

    STDMETHODIMP OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR) override {
        if (flow == eRender && role == eConsole) {
            dirty_ = true;
            SetEvent(wake_);
        }
        return S_OK;
    }
    STDMETHODIMP OnDeviceStateChanged(LPCWSTR, DWORD) override { return S_OK; }
    STDMETHODIMP OnDeviceAdded(LPCWSTR) override { return S_OK; }
    STDMETHODIMP OnDeviceRemoved(LPCWSTR) override { return S_OK; }
    STDMETHODIMP OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override { return S_OK; }

private:
    std::atomic<bool>& dirty_;
    HANDLE wake_;
};

}

AudioEngine::AudioEngine() = default;

AudioEngine::~AudioEngine() { Stop(); }

void AudioEngine::Start() {
    if (thread_.joinable()) return;
    wake_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    bufferEvent_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    rng_ ^= GetTickCount();
    if (!rng_) rng_ = 1;
    quit_ = false;
    thread_ = std::thread([this] { ThreadMain(); });
}

void AudioEngine::Stop() {
    if (!thread_.joinable()) return;
    quit_ = true;
    SetEvent(wake_);
    thread_.join();
    CloseHandle(wake_);
    CloseHandle(bufferEvent_);
    wake_ = bufferEvent_ = nullptr;
}

void AudioEngine::SetPack(std::unique_ptr<SoundPack> pack) {
    {
        std::lock_guard lock(mu_);
        for (Voice& v : voices_) v.sound = nullptr;
        pack_.swap(pack);
        lastKey_ = lastEnter_ = lastNote_ = -1;
    }
}

void AudioEngine::SetVolume(int percent) {
    const float v = std::clamp(percent, 0, 100) / 100.0f;
    volume_ = v * v;
}

float AudioEngine::Rand() {
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    return static_cast<float>(rng_ >> 8) * (1.0f / 16777216.0f);
}

size_t AudioEngine::PickVariant(size_t count, int& last) {
    size_t pick = static_cast<size_t>(Rand() * count) % count;
    if (count > 1 && static_cast<int>(pick) == last) pick = (pick + 1) % count;
    last = static_cast<int>(pick);
    return pick;
}

void AudioEngine::StartVoice(const Sound* sound, double rate, float gain, unsigned delay) {
    Voice* slot = &voices_[0];
    for (Voice& v : voices_) {
        if (!v.sound) {
            slot = &v;
            break;
        }
        if (static_cast<int32_t>(v.serial - slot->serial) < 0) slot = &v;
    }
    slot->sound = sound;
    slot->pos = 0;
    slot->rate = rate;
    slot->gain = gain;
    slot->delay = delay;
    slot->serial = ++serial_;
}

void AudioEngine::KeyDown(unsigned vk, bool repeat) {
    {
        std::lock_guard lock(mu_);
        if (!pack_) return;
        const float base = kVoiceGain * (repeat ? kRepeatGain : 1.0f);
        if (vk >= VK_LEFT && vk <= VK_DOWN && !pack_->move.empty()) {
            static constexpr double kDirection[] = {1.0, 1.12, 1.06, 0.94};
            const double tune = pack_->tunedMove ? kDirection[vk - VK_LEFT] : 1.0;
            StartVoice(&pack_->move[0], tune * (1.0 + (Rand() - 0.5) * 0.02), base * kMoveGain, 0);
        } else if (vk == VK_RETURN && !pack_->enter.empty()) {
            const Sound& s = pack_->enter[PickVariant(pack_->enter.size(), lastEnter_)];
            StartVoice(&s, pack_->fixedPitch ? 1.0 : 1.0 + (Rand() - 0.5) * 0.01,
                       base * pack_->gain * pack_->enterGain, 0);
        } else if (!pack_->keys.empty()) {
            const Sound& s = pack_->keys[PickVariant(pack_->keys.size(), lastKey_)];
            double rate = 1.0 + (Rand() * 2 - 1) * kPitchSpread;
            if (!pack_->keySteps.empty()) rate *= pack_->keySteps[PickVariant(pack_->keySteps.size(), lastNote_)];
            if (pack_->fixedPitch) {
                rate = 1.0;
            } else if (vk == VK_SPACE) {
                rate *= 0.84;
            } else if (vk == VK_BACK) {
                rate *= 0.92;
            }
            StartVoice(&s, rate, base * pack_->gain * (0.85f + 0.15f * Rand()), 0);
        } else {
            return;
        }
    }
    SetEvent(wake_);
}

void AudioEngine::MouseDown(int button) {
    {
        std::lock_guard lock(mu_);
        if (!pack_ || pack_->mouse.empty()) return;
        static constexpr double kButton[] = {1.0, 0.88, 1.0, 0.92};
        const bool other = button >= 2 && !pack_->mouseOther.empty();
        const std::vector<Sound>& sounds = other ? pack_->mouseOther : pack_->mouse;
        const double tune = pack_->tunedMouse ? kButton[std::clamp(button, 0, 3)] : 1.0;
        const double rate = tune * (1.0 + (Rand() * 2 - 1) * kPitchSpread);
        StartVoice(&sounds[PickVariant(sounds.size(), lastMouse_)], rate, kVoiceGain * kMouseGain, 0);
    }
    SetEvent(wake_);
}

void AudioEngine::PreviewSlot(int slot) {
    {
        std::lock_guard lock(mu_);
        if (!pack_) return;
        const std::vector<Sound>* sounds = &pack_->keys;
        float gain = kVoiceGain;
        if (slot == kSlotKey) gain *= pack_->gain;
        else if (slot == kSlotEnter) sounds = &pack_->enter, gain *= pack_->gain * pack_->enterGain;
        else if (slot == kSlotClick) sounds = &pack_->mouse, gain *= kMouseGain;
        else if (slot == kSlotMove) sounds = &pack_->move, gain *= kMoveGain;
        if (sounds->empty()) return;
        StartVoice(&(*sounds)[0], 1.0, gain, 0);
    }
    SetEvent(wake_);
}

void AudioEngine::Preview(bool withEnter) {
    {
        std::lock_guard lock(mu_);
        if (!pack_ || pack_->keys.empty()) return;
        StartVoice(&pack_->keys[0], 1.0, kVoiceGain * pack_->gain, 0);
        if (withEnter && !pack_->enter.empty())
            StartVoice(&pack_->enter[0], 1.0, kVoiceGain * pack_->gain * pack_->enterGain, 48000 * 3 / 10);
    }
    SetEvent(wake_);
}

bool AudioEngine::AnyVoice() {
    std::lock_guard lock(mu_);
    for (const Voice& v : voices_)
        if (v.sound) return true;
    return false;
}

void AudioEngine::DropVoices() {
    std::lock_guard lock(mu_);
    for (Voice& v : voices_) v.sound = nullptr;
}

bool AudioEngine::Mix(float* out, unsigned frames, unsigned outRate) {
    memset(out, 0, sizeof(float) * 2 * frames);
    bool any = false;
    {
        std::lock_guard lock(mu_);
        for (Voice& v : voices_) {
            if (!v.sound) continue;
            any = true;
            unsigned i = 0;
            if (v.delay) {
                i = std::min(frames, v.delay);
                v.delay -= i;
            }
            const Sound& s = *v.sound;
            const float* src = s.pcm.data();
            const size_t srcFrames = s.frames();
            const double step = v.rate * s.rate / outRate;
            const float gain = v.gain;
            double pos = v.pos;
            for (; i < frames; ++i) {
                const size_t k = static_cast<size_t>(pos);
                if (k + 1 >= srcFrames) {
                    v.sound = nullptr;
                    break;
                }
                const float frac = static_cast<float>(pos - static_cast<double>(k));
                if (s.channels == 1) {
                    const float x = (src[k] + (src[k + 1] - src[k]) * frac) * gain;
                    out[2 * i] += x;
                    out[2 * i + 1] += x;
                } else {
                    const float* p = src + 2 * k;
                    out[2 * i] += (p[0] + (p[2] - p[0]) * frac) * gain;
                    out[2 * i + 1] += (p[1] + (p[3] - p[1]) * frac) * gain;
                }
                pos += step;
            }
            v.pos = pos;
        }
    }
    if (!any && limiterEnv_ == 0) return false;

    const float volume = volume_.load(std::memory_order_relaxed);
    const float release = std::exp(-1.0f / (0.1f * outRate));
    float env = limiterEnv_;
    for (unsigned i = 0; i < frames; ++i) {
        float l = out[2 * i] * volume;
        float r = out[2 * i + 1] * volume;
        env = std::max(std::max(std::fabs(l), std::fabs(r)), env * release);
        if (env > kLimiterCeiling) {
            const float g = kLimiterCeiling / env;
            l *= g;
            r *= g;
        }
        out[2 * i] = l;
        out[2 * i + 1] = r;
    }
    limiterEnv_ = env < 1e-5f ? 0 : env;
    return any;
}

void AudioEngine::ThreadMain() {
    const bool comReady = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    DWORD taskIndex = 0;
    HANDLE mmcss = AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIndex);

    {
        ComPtr<IMMDeviceEnumerator> enumerator;
        CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator));
        DeviceNotifier notifier(deviceDirty_, wake_);
        if (enumerator) enumerator->RegisterEndpointNotificationCallback(&notifier);

        Device dev;
        std::vector<float> scratch;
        bool running = false;
        UINT32 silentFrames = 0;

        auto render = [&]() -> bool {
            UINT32 padding = 0;
            if (FAILED(dev.client->GetCurrentPadding(&padding))) return false;
            const UINT32 frames = dev.bufferFrames - std::min(padding, dev.bufferFrames);
            if (frames == 0) return true;
            BYTE* data = nullptr;
            if (FAILED(dev.render->GetBuffer(frames, &data))) return false;

            if (scratch.size() < static_cast<size_t>(frames) * 2) scratch.resize(static_cast<size_t>(frames) * 2);
            const bool audible = Mix(scratch.data(), frames, dev.rate);
            if (audible) {
                silentFrames = 0;
                float* out = reinterpret_cast<float*>(data);
                const UINT32 ch = dev.channels;
                if (ch == 2) {
                    memcpy(out, scratch.data(), sizeof(float) * 2 * frames);
                } else if (ch == 1) {
                    for (UINT32 i = 0; i < frames; ++i) out[i] = 0.5f * (scratch[2 * i] + scratch[2 * i + 1]);
                } else {
                    memset(out, 0, sizeof(float) * ch * frames);
                    for (UINT32 i = 0; i < frames; ++i) {
                        out[i * ch] = scratch[2 * i];
                        out[i * ch + 1] = scratch[2 * i + 1];
                    }
                }
            } else {
                silentFrames += frames;
            }
            return SUCCEEDED(dev.render->ReleaseBuffer(frames, audible ? 0 : AUDCLNT_BUFFERFLAGS_SILENT));
        };

        auto closeDevice = [&] {
            dev.Close();
            running = false;
            limiterEnv_ = 0;
            DropVoices();
        };

        for (;;) {
            const HANDLE handles[2] = {wake_, bufferEvent_};
            const DWORD wait = WaitForMultipleObjects(running ? 2 : 1, handles, FALSE, running ? 2000 : INFINITE);
            if (quit_) break;

            if (deviceDirty_.exchange(false) && dev.client) {
                dev.Close();
                running = false;
            }

            if (!running) {
                if (!enumerator || !AnyVoice()) continue;
                if (!dev.client && !OpenDevice(enumerator.Get(), bufferEvent_, dev)) {
                    DropVoices();
                    continue;
                }
                silentFrames = 0;
                if (!render() || FAILED(dev.client->Start())) {
                    closeDevice();
                    continue;
                }
                running = true;
                continue;
            }

            if (wait == WAIT_TIMEOUT || wait == WAIT_FAILED) {
                closeDevice();
                continue;
            }
            if (wait != WAIT_OBJECT_0 + 1) continue;

            if (!render()) {
                closeDevice();
                continue;
            }
            if (silentFrames > dev.rate) {
                dev.client->Stop();
                dev.client->Reset();
                running = false;
            }
        }

        dev.Close();
        if (enumerator) enumerator->UnregisterEndpointNotificationCallback(&notifier);
    }

    if (mmcss) AvRevertMmThreadCharacteristics(mmcss);
    if (comReady) CoUninitialize();
}
