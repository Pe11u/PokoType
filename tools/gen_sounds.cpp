#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace {

constexpr uint32_t kRate = 48000;
constexpr float kTwoPi = 6.28318530718f;

using Buf = std::vector<float>;

size_t At(float seconds) { return static_cast<size_t>(seconds * kRate); }

struct Noise {
    uint32_t state;
    float Next() {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return static_cast<float>(state >> 8) * (1.0f / 8388608.0f) - 1.0f;
    }
};

void AddDrop(Buf& b, float start, float f0, float f1, float glideTau, float decayTau, float amp) {
    double phase = 0;
    for (size_t i = At(start), n = 0; i < b.size(); ++i, ++n) {
        const float t = static_cast<float>(n) / kRate;
        const float freq = f0 + (f1 - f0) * (1.0f - std::exp(-t / glideTau));
        phase += freq / kRate;
        phase -= std::floor(phase);
        const float env = (1.0f - std::exp(-t / 0.0015f)) * std::exp(-t / decayTau);
        const float p = static_cast<float>(phase) * kTwoPi;
        b[i] += amp * env * (std::sin(p) + 0.16f * std::exp(-t / 0.02f) * std::sin(2 * p));
    }
}

void AddTone(Buf& b, float start, float freq, float amp, float attackTau, float decayTau) {
    for (size_t i = At(start), n = 0; i < b.size(); ++i, ++n) {
        const float t = static_cast<float>(n) / kRate;
        const float env = (1.0f - std::exp(-t / attackTau)) * std::exp(-t / decayTau);
        b[i] += amp * env * std::sin(kTwoPi * freq * t);
    }
}

void AddThock(Buf& b, float start, float freq, float extra, float dropTau, float decayTau, float amp) {
    double phase = 0;
    for (size_t i = At(start), n = 0; i < b.size(); ++i, ++n) {
        const float t = static_cast<float>(n) / kRate;
        phase += (freq + extra * std::exp(-t / dropTau)) / kRate;
        phase -= std::floor(phase);
        const float env = (1.0f - std::exp(-t / 0.0008f)) * std::exp(-t / decayTau);
        b[i] += amp * env * std::sin(static_cast<float>(phase) * kTwoPi);
    }
}

void AddNoise(Buf& b, float start, float cutoff, float decayTau, float amp, uint32_t seed) {
    Noise noise{seed};
    const float a = 1.0f - std::exp(-kTwoPi * cutoff / kRate);
    float lp1 = 0, lp2 = 0;
    for (size_t i = At(start), n = 0; i < b.size(); ++i, ++n) {
        const float t = static_cast<float>(n) / kRate;
        const float env = std::exp(-t / decayTau);
        if (env < 1e-4f) break;
        lp1 += a * (noise.Next() - lp1);
        lp2 += a * (lp1 - lp2);
        b[i] += amp * env * lp2 * 3.0f;
    }
}

std::filesystem::path g_root;

void Save(const char* relative, Buf b, float peak = 0.8f) {
    const size_t fade = std::min(b.size(), At(0.006f));
    for (size_t i = 0; i < fade; ++i) b[b.size() - 1 - i] *= static_cast<float>(i) / fade;
    float maxAbs = 0;
    for (float s : b) maxAbs = std::max(maxAbs, std::fabs(s));
    const float gain = maxAbs > 0 ? peak / maxAbs : 0;

    const std::filesystem::path path = g_root / relative;
    std::filesystem::create_directories(path.parent_path());
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"wb") != 0 || !f) {
        std::printf("cannot write %s\n", relative);
        return;
    }
    const uint32_t dataBytes = static_cast<uint32_t>(b.size() * 2);
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); u32(36 + dataBytes); std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(1); u32(kRate); u32(kRate * 2); u16(2); u16(16);
    std::fwrite("data", 1, 4, f); u32(dataBytes);
    for (float s : b) {
        const int16_t v = static_cast<int16_t>(std::lround(std::clamp(s * gain, -1.0f, 1.0f) * 32767.0f));
        std::fwrite(&v, 2, 1, f);
    }
    std::fclose(f);
    std::printf("wrote %-22s %.3f s\n", relative, b.size() / static_cast<double>(kRate));
}

void Droplet() {
    {
        Buf b(At(0.18f));
        AddDrop(b, 0, 470, 1180, 0.020f, 0.032f, 1.0f);
        Save("droplet/key.wav", std::move(b));
    }
    Buf b(At(0.9f));
    AddDrop(b, 0.0f, 300, 700, 0.045f, 0.085f, 1.0f);
    AddDrop(b, 0.115f, 640, 1480, 0.020f, 0.050f, 0.5f);
    AddTone(b, 0.0f, 523.25f, 0.10f, 0.012f, 0.28f);
    AddTone(b, 0.115f, 783.99f, 0.08f, 0.012f, 0.28f);
    Save("droplet/enter.wav", std::move(b));
}

void Cream() {
    {
        const float scale = 0.94f;
        Buf b(At(0.12f));
        AddThock(b, 0, 150 * scale, 90 * scale, 0.012f, 0.028f, 1.0f);
        AddTone(b, 0, 430 * scale, 0.30f, 0.0008f, 0.012f);
        AddNoise(b, 0, 2200, 0.006f, 0.45f, 0x1234567u);
        Save("cream/key.wav", std::move(b));
    }
    Buf b(At(0.65f));
    AddThock(b, 0, 105, 70, 0.020f, 0.055f, 1.0f);
    AddTone(b, 0, 300, 0.35f, 0.0008f, 0.025f);
    AddNoise(b, 0, 1500, 0.012f, 0.45f, 0xBEEF123u);
    AddThock(b, 0.038f, 170, 60, 0.010f, 0.022f, 0.25f);
    AddNoise(b, 0.038f, 1800, 0.006f, 0.12f, 0xC0FFEEu);
    AddTone(b, 0.0f, 392.00f, 0.10f, 0.010f, 0.22f);
    AddTone(b, 0.0f, 587.33f, 0.06f, 0.010f, 0.18f);
    Save("cream/enter.wav", std::move(b));
}

void Gura() {
    {
        Buf b(At(0.2f));
        AddDrop(b, 0.0f, 260, 620, 0.030f, 0.045f, 1.0f);
        AddDrop(b, 0.045f, 420, 980, 0.018f, 0.030f, 0.45f);
        Save("gura/key.wav", std::move(b));
    }
    Buf b(At(0.8f));
    AddDrop(b, 0.00f, 220, 520, 0.040f, 0.070f, 1.0f);
    AddDrop(b, 0.09f, 330, 760, 0.030f, 0.060f, 0.7f);
    AddDrop(b, 0.17f, 480, 1150, 0.020f, 0.050f, 0.55f);
    AddTone(b, 0.0f, 440.0f, 0.08f, 0.012f, 0.30f);
    Save("gura/enter.wav", std::move(b));
}

void Common() {
    Buf tick(At(0.06f));
    AddTone(tick, 0, 1250, 1.0f, 0.0025f, 0.011f);
    AddTone(tick, 0, 2500, 0.12f, 0.0015f, 0.006f);
    Save("common/move.wav", std::move(tick));

    Buf click(At(0.045f));
    AddNoise(click, 0, 7000, 0.0012f, 1.0f, 0x5EED5EEDu);
    AddTone(click, 0, 3400, 0.55f, 0.0003f, 0.0035f);
    AddTone(click, 0, 1900, 0.35f, 0.0004f, 0.0060f);
    Save("common/click.wav", std::move(click));

    Buf button(At(0.09f));
    AddThock(button, 0, 280, 170, 0.006f, 0.022f, 1.0f);
    AddNoise(button, 0, 900, 0.004f, 0.18f, 0xB0770Bu);
    Save("common/button.wav", std::move(button), 0.6f);
}

}

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) {
        std::printf("usage: gen_sounds <output folder, e.g. res\\sounds>\n");
        return 1;
    }
    g_root = argv[1];
    Droplet();
    Cream();
    Gura();
    Common();
    return 0;
}
