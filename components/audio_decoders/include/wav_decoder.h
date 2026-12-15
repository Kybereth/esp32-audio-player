#pragma once
#include "i_audio_decoder.h"
#include <cstdio>
#include <cstring>

namespace Audio {
    class WavDecoder : public IAudioDecoder {
    public:
        ~WavDecoder() { _close(); };

        bool open(const char* file_path) override;
        size_t decode(int16_t* pcm_buffer, size_t max_samples) override;
        bool seek(size_t seek_sec) override;

    private:
        void _close();
        FILE* _file{nullptr};
        uint16_t _blockAlign;
        size_t _data_offset;
    };
}  // namespace Audio