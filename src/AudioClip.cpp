#include "AudioClip.h"
#include <SDL3_mixer/SDL_mixer.h>
#include <memory>
#include <stop_token>

#include "Logging.h"

struct DecoderDestroyer {
    void operator()(MIX_AudioDecoder* decoder) const {
        MIX_DestroyAudioDecoder(decoder);
    }
};

std::unique_ptr<AudioClip> LoadAudioClipFromFile(const std::string& filePath,
                                                 std::stop_token cancelToken) {
    // Auto destroy the decoder when returning from this function
    std::unique_ptr<MIX_AudioDecoder, DecoderDestroyer> decoder(
        MIX_CreateAudioDecoder(filePath.c_str(), 0));

    if (!decoder) {
        LogSDLError("MIX_CreateAudioDecoder");
        return nullptr;
    }

    SDL_AudioSpec sourceSpec;
    if (!MIX_GetAudioDecoderFormat(decoder.get(), &sourceSpec)) {
        LogSDLError("MIX_GetAudioDecoderFormat");
        return nullptr;
    }

    SDL_AudioSpec targetSpec;
    targetSpec.freq = sourceSpec.freq;
    targetSpec.channels = sourceSpec.channels;
    targetSpec.format = SDL_AUDIO_F32;

    std::unique_ptr<AudioClip> clip = std::make_unique<AudioClip>();
    clip->sampleRate = targetSpec.freq;
    clip->channels = targetSpec.channels;
    clip->filePath = filePath;

    std::vector<float> buffer(4096 * targetSpec.channels);
    while (true) {
        if (cancelToken.stop_requested()) {
            return nullptr;
        }

        int bytesRead =
            MIX_DecodeAudio(decoder.get(), buffer.data(),
                            buffer.size() * sizeof(float), &targetSpec);
        if (bytesRead <= 0) {  // End of file
            break;
        }

        size_t samplesRead = bytesRead / sizeof(float);
        clip->samples.insert(clip->samples.end(), buffer.begin(),
                             buffer.begin() + samplesRead);
    }

    if (cancelToken.stop_requested()) {
        return nullptr;
    }

    return clip;
}