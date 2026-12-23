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

    double ColumnToTime(std::size_t col) const {
        return static_cast<double>(col) * hopSize / sampleRate;
    }

    double TimeToColumn(double seconds) const {
        return seconds * sampleRate / hopSize;
    }

    float BinToFreq(int bin) const {
        return static_cast<float>(bin) * sampleRate / fftSize;
    }

    float FreqToBin(float hertz) const { return hertz * fftSize / sampleRate; }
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

void DrawSpectrogram(const Spectrogram& spec, std::uint32_t width,
                     std::uint32_t height, const TimeRange& viewRange,
                     std::vector<std::uint8_t>& out);