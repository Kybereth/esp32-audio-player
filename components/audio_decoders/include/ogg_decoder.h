#pragma once
#include "i_audio_decoder.h"

struct stb_vorbis;

namespace Audio {
    class OggDecoder : public IAudioDecoder {
    public:
        ~OggDecoder() { _close(); };

        bool open(const char* file_path) override;
        size_t decode(int16_t* pcm_buffer, size_t max_samples) override;
        bool seek(size_t seek_sec) override;

    private:
        void _close();

        stb_vorbis* _vorbis{nullptr};
    };
}  // namespace Audio