#include "Spectrogram.h"
#include "fftw3.h"
#include <memory>
#include <cmath>
#include <numbers>
#include <algorithm>
#include <numeric>

struct AnalyzeDeleter {
    void operator()(void* p) const { fftwf_free(p); }
};

struct PlanDeleter {
    void operator()(fftwf_plan plan) const {
        if (plan != NULL) {
            fftwf_destroy_plan(plan);
        }
    }
};

static std::vector<float> MakeHannWindow(size_t N) {
    std::vector<float> ret(N);
    for (size_t i = 0; i < N; i++) {
        ret[i] =
            0.5f * (1.0f - std::cosf(2.0f * std::numbers::pi_v<float> * i / N));
    }
    return ret;
}

static std::vector<float> MakeClipMono(const AudioClip& clip) {
    std::vector<float> ret(clip.GetSampleCount());
    for (size_t i = 0; i < ret.size(); i++) {
        size_t start = i * static_cast<size_t>(clip.channels);
        float accum = 0.0f;
        for (size_t j = start; j < start + clip.channels; j++) {
            accum += clip.samples[j];
        }
        ret[i] = accum / clip.channels;
    }
    return ret;
}

AnalysisResult AnalyzeAudioClip(const AudioClip& clip,
                                std::stop_token stopToken,
                                ProgressTracker& progress) {
    size_t numFrames = clip.GetSampleCount();
    if (numFrames == 0) {
        return {AnalysisResultStatus::Failure, nullptr, "Audio clip is empty"};
    }

    constexpr int N = 2048;
    constexpr int hopSize = 512;
    constexpr int numBins = N / 2 + 1;
    std::unique_ptr<float[], AnalyzeDeleter> in(fftwf_alloc_real(N));
    std::unique_ptr<fftwf_complex[], AnalyzeDeleter> out(
        fftwf_alloc_complex(numBins));
    if (in == nullptr || out == nullptr) {
        return {AnalysisResultStatus::Failure, nullptr, "Out of memory"};
    }

    std::unique_ptr<fftwf_plan_s, PlanDeleter> plan(
        fftwf_plan_dft_r2c_1d(N, in.get(), out.get(), FFTW_ESTIMATE));
    if (plan == NULL) {
        return {AnalysisResultStatus::Failure, nullptr,
                "FFTW plan could not be created"};
    }

    std::vector<float> monoClip = MakeClipMono(clip);
    std::vector<float> hann = MakeHannWindow(N);
    float windowSum = std::accumulate(hann.begin(), hann.end(), 0.0f);

    size_t numCols =
        (numFrames - 1) / hopSize + 1;  // ceil(numFrames / hopSize)
    progress.SetTotal(numCols);

    std::unique_ptr<Spectrogram> spectrogram = std::make_unique<Spectrogram>();
    spectrogram->fftSize = N;
    spectrogram->hopSize = hopSize;
    spectrogram->bins = numBins;
    spectrogram->columns = numCols;
    spectrogram->sampleRate = clip.sampleRate;
    spectrogram->values.resize(numCols * numBins);

    for (size_t col = 0; col < numCols; col++) {
        if (stopToken.stop_requested()) {
            return {AnalysisResultStatus::Cancelled, nullptr, {}};
        }

        std::int64_t center = static_cast<std::int64_t>(col) * hopSize;
        // Window is in [start, end)
        std::int64_t start = center - N / 2;  // inclusive
        std::int64_t end = start + N;         // exclusive
        // Zero-padding
        std::fill(in.get(), in.get() + N, 0.0f);
        // Populate window with samples from source
        std::int64_t first = std::max<std::int64_t>(start, 0);
        std::int64_t last = std::min<std::int64_t>(end, clip.GetSampleCount());
        for (std::int64_t clipIdx = first; clipIdx < last; clipIdx++) {
            std::int64_t windowIdx = clipIdx - start;
            in[windowIdx] = monoClip[clipIdx] * hann[windowIdx];
        }

        fftwf_execute(plan.get());

        // Store magnitudes in spectrogram
        for (size_t i = 0; i < numBins; i++) {
            float re = out[i][0];
            float im = out[i][1];
            float normFac =
                i == 0 || (N % 2 == 0 && i == numBins - 1)  // DC or Nyquist
                    ? 1.0f / windowSum
                    : 2.0 / windowSum;
            float amp = std::sqrt(re * re + im * im) * normFac;
            size_t idx = col * static_cast<size_t>(numBins) + i;
            spectrogram->values[idx] = amp;
        }

        progress.AddToDone(1);
    }

    if (stopToken.stop_requested()) {
        return {AnalysisResultStatus::Cancelled, nullptr, {}};
    }

    return {AnalysisResultStatus::Success, std::move(spectrogram), {}};
}