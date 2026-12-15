#pragma once
#include "i_audio_decoder.h"
#include <memory>

namespace Audio {
    class DecoderFactory {
    public:
        static std::unique_ptr<IAudioDecoder> create(const char* file_path);
    };
}  // namespace Audio