#include "sounds.h"

#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstring>

using Microsoft::WRL::ComPtr;

namespace {

constexpr wchar_t kDroplet[] = L"Soft Water Droplet";
constexpr wchar_t kCream[] = L"Cozy Cream Switch";
constexpr wchar_t kGura[] = L"Gura";

constexpr uint32_t kMaxSeconds = 8;
constexpr size_t kMaxVariants = 8;
constexpr LONGLONG kMaxFileBytes = 64ll * 1024 * 1024;

uint16_t Rd16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
uint32_t Rd32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<uint32_t>(p[3]) << 24); }

bool ParseWav(const uint8_t* file, size_t fileSize, Sound& out) {
    if (!file || fileSize < 12) return false;
    if (memcmp(file, "RIFF", 4) != 0 || memcmp(file + 8, "WAVE", 4) != 0) return false;

    uint16_t tag = 0, channels = 0, bits = 0;
    uint32_t rate = 0;
    const uint8_t* data = nullptr;
    size_t dataLen = 0;

    for (size_t off = 12; off + 8 <= fileSize;) {
        const uint8_t* chunk = file + off;
        const size_t size = std::min<size_t>(Rd32(chunk + 4), fileSize - off - 8);
        if (memcmp(chunk, "fmt ", 4) == 0 && size >= 16) {
            tag = Rd16(chunk + 8);
            channels = Rd16(chunk + 10);
            rate = Rd32(chunk + 12);
            bits = Rd16(chunk + 22);
            if (tag == 0xFFFE && size >= 26) tag = Rd16(chunk + 32);
        } else if (memcmp(chunk, "data", 4) == 0) {
            data = chunk + 8;
            dataLen = size;
        }
        off += 8 + size + (size & 1);
    }

    const bool pcm = tag == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32);
    const bool flt = tag == 3 && (bits == 32 || bits == 64);
    if (!data || (!pcm && !flt) || channels < 1 || channels > 8 || rate < 4000 || rate > 384000) return false;

    const size_t bytes = bits / 8;
    const size_t frames = std::min<size_t>(dataLen / (bytes * channels), static_cast<size_t>(rate) * kMaxSeconds);
    if (frames < 2) return false;
    const uint16_t outCh = std::min<uint16_t>(channels, 2);

    out.rate = rate;
    out.channels = outCh;
    out.pcm.resize(frames * outCh);
    for (size_t i = 0; i < frames; ++i) {
        for (uint16_t c = 0; c < outCh; ++c) {
            const uint8_t* p = data + (i * channels + c) * bytes;
            float v = 0;
            if (flt) {
                if (bits == 32) { float f; memcpy(&f, p, 4); v = f; }
                else { double d; memcpy(&d, p, 8); v = static_cast<float>(d); }
            } else if (bits == 8) {
                v = (p[0] - 128) / 128.0f;
            } else if (bits == 16) {
                v = static_cast<int16_t>(Rd16(p)) / 32768.0f;
            } else if (bits == 24) {
                v = (static_cast<int32_t>((p[0] << 8) | (p[1] << 16) | (static_cast<uint32_t>(p[2]) << 24)) >> 8) / 8388608.0f;
            } else {
                v = static_cast<int32_t>(Rd32(p)) / 2147483648.0f;
            }
            out.pcm[i * outCh + c] = std::isfinite(v) ? std::clamp(v, -4.0f, 4.0f) : 0.0f;
        }
    }
    return true;
}

void FadeTail(Sound& sound) {
    const size_t frames = sound.frames();
    const size_t fade = std::min<size_t>(frames, sound.rate / 200);
    for (size_t i = 0; i < fade; ++i)
        for (uint16_t c = 0; c < sound.channels; ++c)
            sound.pcm[(frames - 1 - i) * sound.channels + c] *= static_cast<float>(i) / fade;
}

constexpr wchar_t kWaveType[] = L"WAVE";

struct ResourceQuery {
    const wchar_t* prefix;
    std::vector<std::wstring> names;
};

BOOL CALLBACK CollectResourceName(HMODULE, LPCWSTR, LPWSTR name, LONG_PTR param) {
    auto* query = reinterpret_cast<ResourceQuery*>(param);
    if (!IS_INTRESOURCE(name) && _wcsnicmp(name, query->prefix, wcslen(query->prefix)) == 0)
        query->names.emplace_back(name);
    return TRUE;
}

void LoadEmbedded(const std::wstring& prefix, std::vector<Sound>& into) {
    ResourceQuery query{prefix.c_str(), {}};
    EnumResourceNamesW(nullptr, kWaveType, CollectResourceName, reinterpret_cast<LONG_PTR>(&query));
    std::sort(query.names.begin(), query.names.end());
    for (const auto& name : query.names) {
        if (into.size() >= kMaxVariants) break;
        HRSRC res = FindResourceW(nullptr, name.c_str(), kWaveType);
        HGLOBAL handle = res ? LoadResource(nullptr, res) : nullptr;
        const auto* bytes = handle ? static_cast<const uint8_t*>(LockResource(handle)) : nullptr;
        Sound sound;
        if (bytes && ParseWav(bytes, SizeofResource(nullptr, res), sound)) {
            FadeTail(sound);
            into.push_back(std::move(sound));
        }
    }
}

void LoadEmbeddedPack(const wchar_t* folder, SoundPack& pack) {
    LoadEmbedded(std::wstring(folder) + L"_KEY", pack.keys);
    LoadEmbedded(std::wstring(folder) + L"_ENTER", pack.enter);
}

bool ReadFileBytes(const std::wstring& path, std::vector<uint8_t>& out) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    bool ok = GetFileSizeEx(f, &size) && size.QuadPart > 0 && size.QuadPart <= kMaxFileBytes;
    if (ok) {
        out.resize(static_cast<size_t>(size.QuadPart));
        DWORD read = 0;
        ok = ReadFile(f, out.data(), static_cast<DWORD>(out.size()), &read, nullptr) && read == out.size();
    }
    CloseHandle(f);
    return ok;
}

bool MfDecodeImpl(const wchar_t* path, Sound* out) {
    if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_LITE))) return false;
    bool ok = false;
    {
        const DWORD kAudio = static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
        ComPtr<IMFSourceReader> reader;
        ComPtr<IMFMediaType> want, actual;
        UINT32 channels = 0, rate = 0;
        if (SUCCEEDED(MFCreateSourceReaderFromURL(path, nullptr, &reader)) &&
            SUCCEEDED(MFCreateMediaType(&want)) &&
            SUCCEEDED(want->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio)) &&
            SUCCEEDED(want->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float)) &&
            SUCCEEDED(reader->SetCurrentMediaType(kAudio, nullptr, want.Get())) &&
            SUCCEEDED(reader->GetCurrentMediaType(kAudio, &actual)) &&
            SUCCEEDED(actual->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels)) &&
            SUCCEEDED(actual->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate)) &&
            channels >= 1 && channels <= 8 && rate >= 4000 && rate <= 384000) {
            const UINT32 outCh = std::min<UINT32>(channels, 2);
            const size_t maxSamples = static_cast<size_t>(rate) * kMaxSeconds * outCh;
            std::vector<float> pcm;
            while (pcm.size() < maxSamples) {
                DWORD flags = 0;
                ComPtr<IMFSample> sample;
                if (FAILED(reader->ReadSample(kAudio, 0, nullptr, &flags, nullptr, &sample))) break;
                if (flags & (MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_ENDOFSTREAM |
                             MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED)) break;
                if (!sample) continue;
                ComPtr<IMFMediaBuffer> buffer;
                BYTE* bytes = nullptr;
                DWORD len = 0;
                if (FAILED(sample->ConvertToContiguousBuffer(&buffer)) || FAILED(buffer->Lock(&bytes, nullptr, &len))) break;
                const size_t frames = len / (sizeof(float) * channels);
                for (size_t i = 0; i < frames && pcm.size() < maxSamples; ++i) {
                    for (UINT32 c = 0; c < outCh; ++c) {
                        float v;
                        memcpy(&v, bytes + (i * channels + c) * sizeof(float), sizeof(float));
                        pcm.push_back(std::isfinite(v) ? std::clamp(v, -4.0f, 4.0f) : 0.0f);
                    }
                }
                buffer->Unlock();
            }
            if (pcm.size() >= 2 * outCh) {
                out->pcm = std::move(pcm);
                out->rate = rate;
                out->channels = static_cast<uint16_t>(outCh);
                ok = true;
            }
        }
    }
    MFShutdown();
    return ok;
}

bool MfDecode(const wchar_t* path, Sound* out) {
#ifdef _MSC_VER
    __try {
        return MfDecodeImpl(path, out);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
#else
    return MfDecodeImpl(path, out);
#endif
}

const wchar_t* Extension(const std::wstring& path) {
    const size_t dot = path.find_last_of(L'.');
    const size_t slash = path.find_last_of(L"\\/");
    if (dot == std::wstring::npos || (slash != std::wstring::npos && dot < slash)) return L"";
    return path.c_str() + dot;
}

bool DecodeFile(const std::wstring& path, Sound& out) {
    const wchar_t* ext = Extension(path);
    const bool wav = _wcsicmp(ext, L".wav") == 0, ogg = _wcsicmp(ext, L".ogg") == 0;
    if (wav || ogg) {
        std::vector<uint8_t> file;
        if (ReadFileBytes(path, file)) {
            if (wav && ParseWav(file.data(), file.size(), out)) return true;
            if (ogg && DecodeOggVorbis(file.data(), file.size(), kMaxSeconds, out)) return true;
        }
    }
    return MfDecode(path.c_str(), &out);
}

}

bool LoadSoundFile(const std::wstring& path, Sound& out) {
    if (path.empty() || !DecodeFile(path, out)) return false;
    FadeTail(out);
    return true;
}

std::vector<std::wstring> ListSoundPacks() { return {kDroplet, kCream, kGura}; }

std::unique_ptr<SoundPack> LoadSoundPack(const std::wstring& name, const std::wstring* customFiles) {
    auto pack = std::make_unique<SoundPack>();
    pack->name = name;

    if (!customFiles && name == kCream) {
        LoadEmbeddedPack(L"CREAM", *pack);
        pack->keySteps = {1.0f, 1.064f, 1.138f};
        pack->gain = 1.5f;
    } else if (!customFiles && name == kGura) {
        LoadEmbeddedPack(L"GURA", *pack);
        pack->fixedPitch = true;
        pack->enterGain = 2.25f;
    } else {
        if (!customFiles) pack->name = kDroplet;
        LoadEmbeddedPack(L"DROPLET", *pack);
        pack->keySteps = {0.94f, 1.0f, 1.07f};
    }

    LoadEmbedded(L"COMMON_CLICK", pack->mouse);
    LoadEmbedded(L"COMMON_BUTTON", pack->mouseOther);
    LoadEmbedded(L"COMMON_MOVE", pack->move);

    if (customFiles) {
        Sound custom;
        if (LoadSoundFile(customFiles[kSlotKey], custom)) {
            pack->keys.clear();
            pack->keys.push_back(std::move(custom));
            pack->keySteps.clear();
        }
        if (LoadSoundFile(customFiles[kSlotEnter], custom)) {
            pack->enter.clear();
            pack->enter.push_back(std::move(custom));
        }
        if (LoadSoundFile(customFiles[kSlotClick], custom)) {
            pack->mouse.clear();
            pack->mouse.push_back(std::move(custom));
            pack->mouseOther.clear();
            pack->tunedMouse = false;
        }
        if (LoadSoundFile(customFiles[kSlotMove], custom)) {
            pack->move.clear();
            pack->move.push_back(std::move(custom));
            pack->tunedMove = false;
        }
    }
    return pack;
}
