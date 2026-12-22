#pragma once

#include <vector>
#include <stop_token>
#include <memory>
#include <string>
#include <cstddef>

#include "AudioClip.h"
#include "Utils.h"

struct Spectrogram {
    int fftSize;
    int hopSize;
    std::size_t columns;
    int bins;
    int sampleRate;
    // Amplitude values stored in column-major order (col * bins + bin)
    std::vector<float> values;
};

enum class AnalysisResultStatus { Success, Failure, Cancelled };

struct AnalysisResult {
    AnalysisResultStatus status = AnalysisResultStatus::Failure;
    std::unique_ptr<Spectrogram> spectrogram;
    std::string error;
};

AnalysisResult AnalyzeAudioClip(const AudioClip& clip,
                                std::stop_token stopToken,
                                ProgressTracker& progress);