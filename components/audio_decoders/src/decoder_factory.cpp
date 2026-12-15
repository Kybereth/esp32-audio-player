#include "decoder_factory.h"
#include "mp3_decoder.h"
#include "ogg_decoder.h"
#include "wav_decoder.h"
#include <cstring>
#include <memory>

namespace Audio {
    std::unique_ptr<IAudioDecoder> DecoderFactory::create(const char* file_path) {
        if (file_path == nullptr) return nullptr;
        const char* fileType = strrchr(file_path, '.');
        if (fileType == nullptr) {
            return nullptr;
        }

        if (strcasecmp(fileType, ".wav") == 0) {
            return std::make_unique<WavDecoder>();
        }

        else if (strcasecmp(fileType, ".mp3") == 0) {
            return std::make_unique<Mp3Decoder>();
        }

        else if (strcasecmp(fileType, ".ogg") == 0) {
            return std::make_unique<OggDecoder>();
        }

        return nullptr;
    }
}  // namespace Audio