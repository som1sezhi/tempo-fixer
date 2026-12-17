#pragma once

#include <vector>
#include <string>
#include <memory>
#include <stop_token>

#include "Utils.h"

struct AudioClip {
    int sampleRate = 0;
    int channels = 0;
    std::vector<float> samples;
    std::string filePath;

    size_t GetSampleCount() const {
        return channels > 0 ? samples.size() / channels : 0;
    }

    double GetDurationSeconds() const {
        return sampleRate > 0
                   ? static_cast<double>(GetSampleCount()) / sampleRate
                   : 0.0;
    }
};

enum class AudioLoadResultStatus { Success, Failure, Cancelled };

struct AudioLoadResult {
    AudioLoadResultStatus status = AudioLoadResultStatus::Failure;
    std::unique_ptr<AudioClip> clip;
    std::string error;
};

AudioLoadResult LoadAudioClipFromFile(const std::string& filePath,
                                      std::stop_token stopToken,
                                      ProgressTracker& progress);