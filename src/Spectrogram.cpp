#include "Spectrogram.h"
#include "fftw3.h"
#include <memory>
#include <cmath>
#include <numbers>
#include <algorithm>
#include <numeric>
#include <cstring>
#include <execution>
#include <ranges>

#include "Colormap.h"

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
                                const AnalysisOptions opts,
                                std::stop_token stopToken,
                                ProgressTracker& progress) {
    size_t numFrames = clip.GetSampleCount();
    if (numFrames == 0) {
        return {AnalysisResultStatus::Failure, nullptr, "Audio clip is empty"};
    }

    const int N = opts.fftSize;
    const int windowSize = opts.windowSize;
    const int hopSize = opts.hopSize;
    const std::size_t numBins = N / 2 + 1;

    if (windowSize > N) {
        return {AnalysisResultStatus::Failure, nullptr,
                "Window size must not be larger than FFT size"};
    }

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
    std::vector<float> hann = MakeHannWindow(windowSize);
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
        std::int64_t start = center - windowSize / 2;  // inclusive
        std::int64_t end = start + windowSize;         // exclusive
        std::int64_t fftStart = center - N / 2;        // inclusive
        // Zero-padding
        std::fill(in.get(), in.get() + N, 0.0f);
        // Populate window with samples from source
        std::int64_t first = std::max<std::int64_t>(start, 0);
        std::int64_t last = std::min<std::int64_t>(end, clip.GetSampleCount());
        for (std::int64_t clipIdx = first; clipIdx < last; clipIdx++) {
            std::int64_t windowIdx = clipIdx - start;
            std::int64_t fftIdx = clipIdx - fftStart;
            in[fftIdx] = monoClip[clipIdx] * hann[windowIdx];
        }

        fftwf_execute(plan.get());

        // Store amplitudes in spectrogram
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

void DrawSpectrogram(const Spectrogram& spec, std::uint32_t width,
                     std::uint32_t height, const TimeRange& viewRange,
                     const SpectrogramDisplayOptions opts,
                     std::vector<std::uint8_t>& out) {
    const float logRatio = opts.maxFreq / opts.minFreq;

    out.resize(static_cast<std::size_t>(width) * height * 4);

    // Precompute row frequencies (the pow() may be expensive)
    std::vector<float> rowFreqs(height);
    for (std::size_t y = 0; y < height; y++) {
        float v = static_cast<float>(y) / height;
        float freq;
        if (opts.logScale) {
            freq = opts.minFreq * std::pow(logRatio, 1.0f - v);
        } else {
            freq = std::lerp(opts.minFreq, opts.maxFreq, 1.0f - v);
        }
        rowFreqs[y] = freq;
    }

    // TODO: better parallelization strategy?
    auto colRange = std::views::iota(0u, width);
    std::for_each(
        std::execution::par_unseq, colRange.begin(), colRange.end(),
        [&](std::uint32_t x) noexcept {
            double u = static_cast<double>(x) / width;
            double time = viewRange.Lerp(u);
            double col = spec.TimeToColumn(time);

            for (std::size_t y = 0; y < height; y++) {
                float bin = spec.FreqToBin(rowFreqs[y]);

                float amp = spec.GetValue(col, bin, opts.doBilinear);
                float dB = 20.0f * std::log10(std::max(1e-7f, amp));

                float t = 0.0f;
                if (opts.maxDb - opts.minDb != 0.0f) {  // Prevent division by 0
                    t = std::clamp(dB, opts.minDb, opts.maxDb);
                    t = (t - opts.minDb) / (opts.maxDb - opts.minDb);
                }
                std::uint8_t val = std::round(t * 255);
                RGBA8Color color = GetColorFromLUT(val);

                size_t baseIdx = (y * width + x) * 4;
                std::memcpy(out.data() + baseIdx, &color, sizeof(RGBA8Color));
            }
        });
}

float Spectrogram::GetValue(double column, float bin, bool doBilinear) const {
    column = std::clamp(column, 0.0, static_cast<double>(columns - 1));
    bin = std::clamp(bin, 0.0f, static_cast<float>(bins - 1));
    if (doBilinear) {
        double colInt;
        double colFrac = std::modf(column, &colInt);
        float binInt;
        float binFrac = std::modf(bin, &binInt);
        std::size_t col1 = static_cast<std::size_t>(colInt);
        std::size_t col2 = std::min(col1 + 1, columns - 1);
        std::size_t bin1 = static_cast<std::size_t>(binInt);
        std::size_t bin2 =
            std::min(bin1 + 1, static_cast<std::size_t>(bins - 1));
        float y1 = std::lerp(values[col1 * bins + bin1],
                             values[col2 * bins + bin1], colFrac);
        float y2 = std::lerp(values[col1 * bins + bin2],
                             values[col2 * bins + bin2], colFrac);
        return std::lerp(y1, y2, binFrac);
    } else {
        std::size_t colIdx = static_cast<std::size_t>(std::round(column));
        std::size_t binIdx = static_cast<std::size_t>(std::round(bin));
        return values[colIdx * bins + binIdx];
    }
}
