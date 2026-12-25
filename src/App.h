#pragma once

#include "imgui.h"
#include <SDL3/SDL.h>
#include <memory>
#include <thread>
#include <mutex>
#include <optional>
#include <cstdint>

#include "AudioClip.h"
#include "Spectrogram.h"
#include "Utils.h"
#include "Image.h"
#include "AudioPlayer.h"
#include "TimingData.h"

enum class AudioLoadState { Idle, Loading, Ready, Failed };

class App {
   public:
    App(SDL_Window* window);
    ~App();

    void OnFrame();

   private:
    SDL_Window* window = nullptr;

    AudioPlayer player;

    std::unique_ptr<AudioClip> audioClip;
    std::unique_ptr<Spectrogram> spectrogram;
    TimingData timingData;

    AnalysisOptions analysisOptions;
    SpectrogramDisplayOptions spectrogramOptions;

    std::unique_ptr<Image> spectrogramImage;
    std::vector<std::uint8_t> spectrogramImageData;
    bool shouldRedrawSpectrogram = false;
    TimeRange spectrogramViewRange;

    bool showDemoWindow = true;
    bool showAnotherWindow = false;
    ImVec4 clearColor = ImVec4(0.45f, 0.55f, 1.00f, 1.00f);

    bool followPlayhead = true;

    AudioLoadState audioLoadState = AudioLoadState::Idle;
    // Once finished loading (either successfully or unsuccessfully), this will
    // contain the result until acknowledged by the main thread
    std::optional<AudioLoadResult> pendingAudioLoadResult;
    std::mutex pendingAudioLoadResultMutex;
    std::jthread audioLoadThread;
    ProgressTracker audioLoadProgress;
    std::string audioLoadError = "";

    std::optional<AnalysisResult> pendingAnalysisResult;
    std::mutex pendingAnalysisResultMutex;
    std::jthread analysisThread;
    ProgressTracker analysisProgress;
    std::string analysisError = "";

    std::string rightStatusText = "";

    void OpenFile(const std::string& path);
    void StartAnalysis();

    void StopAudioLoadJob();
    void StopAnalysisJob();

    void RenderSpectrogramWindow();
    void RenderSpectrogramOptionsWindow();
    void RenderTempoMapWindow();
};