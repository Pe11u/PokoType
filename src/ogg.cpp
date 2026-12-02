#include "sounds.h"

#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API

#ifdef _MSC_VER
#pragma warning(push, 0)
#pragma warning(disable : 4701 4702 4703)
#endif
#include "../third_party/stb_vorbis.c"
#ifdef _MSC_VER
#pragma warning(pop)
#endif

bool DecodeOggVorbis(const uint8_t* data, size_t size, uint32_t maxSeconds, Sound& out) {
    if (size > 0x7FFFFFFF) return false;
    int error = 0;
    stb_vorbis* vorbis = stb_vorbis_open_memory(data, static_cast<int>(size), &error, nullptr);
    if (!vorbis) return false;

    const stb_vorbis_info info = stb_vorbis_get_info(vorbis);
    const int channels = info.channels >= 2 ? 2 : 1;
    const size_t maxSamples = static_cast<size_t>(info.sample_rate) * maxSeconds * channels;

    std::vector<float> pcm;
    float chunk[4096];
    while (pcm.size() < maxSamples) {
        const int frames = stb_vorbis_get_samples_float_interleaved(vorbis, channels, chunk, 4096);
        if (frames <= 0) break;
        pcm.insert(pcm.end(), chunk, chunk + static_cast<size_t>(frames) * channels);
    }
    stb_vorbis_close(vorbis);

    if (pcm.size() > maxSamples) pcm.resize(maxSamples);
    if (pcm.size() < static_cast<size_t>(2 * channels) || info.sample_rate < 4000) return false;
    out.pcm = std::move(pcm);
    out.rate = info.sample_rate;
    out.channels = static_cast<uint16_t>(channels);
    return true;
}
