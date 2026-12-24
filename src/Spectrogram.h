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

    float GetValue(double column, float bin, bool doBilinear) const;
};

struct AnalysisOptions {
    int fftSize = 512;
    int windowSize = 512;
    int hopSize = 64;
};

enum class AnalysisResultStatus { Success, Failure, Cancelled };

struct AnalysisResult {
    AnalysisResultStatus status = AnalysisResultStatus::Failure;
    std::unique_ptr<Spectrogram> spectrogram;
    std::string error;
};

AnalysisResult AnalyzeAudioClip(const AudioClip& clip,
                                const AnalysisOptions opts,
                                std::stop_token stopToken,
                                ProgressTracker& progress);

struct SpectrogramDisplayOptions {
    float minFreq = 30.0f;
    float maxFreq = 20000.0f;
    float minDb = -80.0f;
    float maxDb = 0.0f;
    bool logScale = true;
    bool doBilinear = true;
};

void DrawSpectrogram(const Spectrogram& spec, std::uint32_t width,
                     std::uint32_t height, const TimeRange& viewRange,
                     const SpectrogramDisplayOptions opts,
                     std::vector<std::uint8_t>& out);