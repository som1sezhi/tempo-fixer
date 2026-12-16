#pragma once

#include <vector>
#include <string>
#include <memory>
#include <stop_token>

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

std::unique_ptr<AudioClip> LoadAudioClipFromFile(const std::string& filePath,
                                                 std::stop_token cancelToken);