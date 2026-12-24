#include "App.h"

#include "imgui.h"
#include "imgui_internal.h"
#include <SDL3/SDL.h>
#include <SDL3_mixer/SDL_mixer.h>

#include <algorithm>
#include <mutex>
#include <optional>
#include <string>
#include <format>
#include <array>
#include <span>

#include "Logging.h"
#include "AudioClip.h"
#include "Spectrogram.h"

struct OpenFileRequest {
    std::mutex mutex;
    std::optional<std::string> path;
};

static OpenFileRequest openFileRequest;

static void SDLCALL OpenFileCallback(void* userdata,
                                     const char* const* filelist, int filter) {
    if (!filelist) {
        LogSDLError("OpenFileCallback");
        return;
    }

    if (filelist[0] != nullptr) {
        std::lock_guard<std::mutex> lock(openFileRequest.mutex);
        openFileRequest.path = filelist[0];
    }
    // else: no file selected, ignore
}

static std::string GetProgressPercentSuffix(const ProgressTracker& progress) {
    uint64_t done = progress.GetDone();
    uint64_t total = progress.GetTotal();
    if (total > 0) {
        float p = std::clamp(static_cast<float>(done) / total, 0.0f, 1.0f);
        return std::format(" {}%", static_cast<int>(p * 100.0f));
    }
    return "";
}

static float SamplesToMs(int n, int sampleRate) {
    return 1000.0f / sampleRate * n;
}

static std::vector<std::string> SamplesToLabels(std::span<const int> samples,
                                                int sampleRate) {
    std::vector<std::string> labels(samples.size());
    for (std::size_t i = 0; i < samples.size(); i++) {
        int n = samples[i];
        if (sampleRate > 0) {
            labels[i] =
                std::format("{} ({:.2g} ms)", n, SamplesToMs(n, sampleRate));
        } else {
            labels[i] = std::to_string(n);
        }
    }
    return labels;
}

static bool FFTSizeCombo(const char* comboLabel, int* idx,
                         std::span<const int> samples, int sampleRate) {
    std::vector<std::string> itemLabels = SamplesToLabels(samples, sampleRate);
    static auto labelGetter = [](void* data, int i) -> const char* {
        auto* labels = static_cast<std::vector<std::string>*>(data);
        return (*labels)[i].c_str();
    };
    return ImGui::Combo(comboLabel, idx, labelGetter, &itemLabels,
                        itemLabels.size());
}

static std::string TimeToString(double seconds) {
    int h = static_cast<int>(seconds / 3600.0);
    int m = static_cast<int>(std::fmod(seconds, 3600.0) / 60.0);
    double s = std::fmod(seconds, 60.0);
    if (h != 0) {
        return std::format("{}:{:02}:{:06.3f}", h, m, s);
    } else {
        return std::format("{}:{:06.3f}", m, s);
    }
}

App::App(SDL_Window* window) : window(window) {}

App::~App() {
    // Cancel any active jobs
    if (audioLoadThread.joinable()) {
        audioLoadThread.request_stop();
        audioLoadThread.join();
    }
    if (analysisThread.joinable()) {
        analysisThread.request_stop();
        analysisThread.join();
    }
}

void App::OnFrame() {
    ImGuiIO& io = ImGui::GetIO();

    // if (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED)
    // {
    //     SDL_Delay(10);
    //     return;
    // }

    std::string openFileRequestPath = "";
    {
        std::lock_guard<std::mutex> lock(openFileRequest.mutex);
        if (openFileRequest.path.has_value()) {
            openFileRequestPath = openFileRequest.path.value();
            openFileRequest.path = std::nullopt;
        }
    }
    if (!openFileRequestPath.empty()) {
        OpenFile(openFileRequestPath);
    }

    // Receive audio loading result if done loading
    std::optional<AudioLoadResult> audioLoadResult;
    {
        std::lock_guard<std::mutex> lock(pendingAudioLoadResultMutex);
        audioLoadResult = std::move(pendingAudioLoadResult);
        pendingAudioLoadResult.reset();
    }
    if (audioLoadResult.has_value()) {
        auto& result = audioLoadResult.value();
        if (audioLoadThread.joinable()) {
            audioLoadThread.join();
        }
        if (result.status == AudioLoadResultStatus::Success) {
            audioLoadState = AudioLoadState::Ready;
            audioClip = std::move(result.clip);
            // Begin computing the spectrogram
            StartAnalysis();

            // We can set some spectrogram defaults now since these values
            // only rely on audioClip.
            // Setting this here instead of after analysis means that
            // the view position is retained after re-analyzing the same
            // audio clip.
            // Reset spectrogram view
            spectrogramViewRange = {0.0, audioClip->GetDurationSeconds()};
            // Clamp spectrogram display's max frequency to Nyquist
            spectrogramOptions.maxFreq =
                std::min(spectrogramOptions.maxFreq,
                         static_cast<float>(audioClip->sampleRate) * 0.5f);
            spectrogramOptions.minFreq = std::min(spectrogramOptions.minFreq,
                                                  spectrogramOptions.maxFreq);
        } else if (result.status == AudioLoadResultStatus::Failure) {
            audioLoadState = AudioLoadState::Failed;
            audioLoadError = "Error: " + result.error;
        }
        // NOTE: if status is Cancelled, this can only happen if a new
        // loading job has superseded it -> the audioLoadState should
        // still be Loading, so we don't need to do anything.
    }

    // Receive spectrogram result if done analyzing
    std::optional<AnalysisResult> analysisResult;
    {
        std::lock_guard<std::mutex> lock(pendingAnalysisResultMutex);
        analysisResult = std::move(pendingAnalysisResult);
        pendingAnalysisResult.reset();
    }
    if (analysisResult.has_value()) {
        auto& result = analysisResult.value();
        if (analysisThread.joinable()) {
            analysisThread.join();
        }
        if (result.status == AnalysisResultStatus::Success) {
            spectrogram = std::move(result.spectrogram);
            shouldRedrawSpectrogram = true;
        } else if (result.status == AnalysisResultStatus::Failure) {
            analysisError = "Error: " + result.error;
        }
    }

    std::string statusBarText;
    if (audioLoadState == AudioLoadState::Ready) {
        if (spectrogram) {
            statusBarText = "Ready";
        } else if (!analysisError.empty()) {
            statusBarText = analysisError;
        } else {
            statusBarText = "Analyzing audio..." +
                            GetProgressPercentSuffix(analysisProgress);
        }
    } else if (audioLoadState == AudioLoadState::Failed) {
        statusBarText = audioLoadError;
    } else if (audioLoadState == AudioLoadState::Loading) {
        statusBarText =
            "Loading audio..." + GetProgressPercentSuffix(audioLoadProgress);
    } else {  // Idle
        statusBarText = "No file loaded";
    }

    // Start the Dear ImGui frame
    ImGui::NewFrame();
    ImGui::DockSpaceOverViewport();

    // Default empty, will later be filled in by widget windows as needed
    rightStatusText.clear();

    // Menu bar
    if (ImGui::BeginMainMenuBar()) {
        if (ImGui::BeginMenu("File")) {
            if (ImGui::MenuItem("Open...")) {
                static const SDL_DialogFileFilter filters[] = {
                    {"Audio files", "wav;ogg;mp3;flac;opus"},
                    {"All files", "*"}};
                SDL_ShowOpenFileDialog(OpenFileCallback, nullptr, window,
                                       filters, SDL_arraysize(filters), nullptr,
                                       false);
            }
            if (ImGui::MenuItem("Quit")) {
                SDL_Event event;
                event.type = SDL_EVENT_QUIT;
                SDL_PushEvent(&event);
            }
            ImGui::EndMenu();
        }
        ImGui::EndMainMenuBar();
    }

    {
        ImGui::Begin("Audio Clip Info");
        if (audioClip) {
            ImGui::Text("File: %s", audioClip->filePath.c_str());
            ImGui::Text("Sample Rate: %d Hz", audioClip->sampleRate);
            ImGui::Text("Channels: %d", audioClip->channels);
            ImGui::Text("Sample Count: %zu", audioClip->GetSampleCount());
            ImGui::Text("Duration: %.2f seconds",
                        audioClip->GetDurationSeconds());
            if (spectrogram) {
                ImGui::Text("Spectrogram: %zu columns, %d bins",
                            spectrogram->columns, spectrogram->bins);
            }
        } else {
            ImGui::Text("No audio clip loaded.");
        }
        ImGui::End();
    }

    RenderSpectrogramWindow();
    RenderSpectrogramOptionsWindow();

    // 1. Show the big demo window (Most of the sample code is in
    // ImGui::ShowDemoWindow()! You can browse its code to learn more about Dear
    // ImGui!).
    if (showDemoWindow) ImGui::ShowDemoWindow(&showDemoWindow);

    // 2. Show a simple window that we create ourselves. We use a Begin/End pair
    // to create a named window.
    {
        static float f = 0.0f;
        static int counter = 0;

        ImGui::Begin("Hello, world!");  // Create a window called "Hello,
                                        // world!" and append into it.

        ImGui::Text("This is some useful text.");  // Display some text (you can
                                                   // use format strings too)
        ImGui::Checkbox(
            "Demo Window",
            &showDemoWindow);  // Edit bools storing our window open/close state
        ImGui::Checkbox("Another Window", &showAnotherWindow);

        ImGui::SliderFloat(
            "float", &f, 0.0f,
            1.0f);  // Edit 1 float using a slider from 0.0f to 1.0f
        ImGui::ColorEdit3(
            "clear color",
            (float*)&clearColor);  // Edit 3 floats representing a color

        if (ImGui::Button(
                "Button"))  // Buttons return true when clicked (most
                            // widgets return true when edited/activated)
            counter++;
        ImGui::SameLine();
        ImGui::Text("counter = %d", counter);

        ImGui::Text("Application average %.3f ms/frame (%.1f FPS)",
                    1000.0f / io.Framerate, io.Framerate);
        ImGui::End();
    }

    // 3. Show another simple window.
    if (showAnotherWindow) {
        ImGui::Begin(
            "Another Window",
            &showAnotherWindow);  // Pass a pointer to our bool variable
                                  // (the window will have a closing button
                                  // that will clear the bool when clicked)
        ImGui::Text("Hello from another window!");
        if (ImGui::Button("Close Me")) showAnotherWindow = false;
        ImGui::End();
    }

    // Status bar
    float height = ImGui::GetFrameHeight();
    ImGuiWindowFlags statusBarWindowFlags = ImGuiWindowFlags_NoScrollbar |
                                            ImGuiWindowFlags_NoSavedSettings |
                                            ImGuiWindowFlags_MenuBar;
    if (ImGui::BeginViewportSideBar("##StatusBar", NULL, ImGuiDir_Down, height,
                                    statusBarWindowFlags)) {
        if (ImGui::BeginMenuBar()) {
            ImGui::TextUnformatted(statusBarText.c_str());

            float rightTextWidth =
                ImGui::CalcTextSize(rightStatusText.c_str()).x;
            ImGui::SameLine();
            ImGui::SetCursorPosX(ImGui::GetCursorScreenPos().x +
                                 ImGui::GetContentRegionAvail().x -
                                 rightTextWidth);
            ImGui::TextUnformatted(rightStatusText.c_str());

            ImGui::EndMenuBar();
        }
        ImGui::End();
    }

    ImGui::Render();
}

void App::OpenFile(const std::string& path) {
    // Analysis job should be stopped first since it requies the audio clip
    // to continue existing
    StopAnalysisJob();
    StopAudioLoadJob();

    audioLoadState = AudioLoadState::Loading;
    // Start new job
    audioLoadThread = std::jthread([this, path](std::stop_token stopToken) {
        AudioLoadResult result;
        try {
            result = LoadAudioClipFromFile(path, stopToken, audioLoadProgress);
        } catch (const std::exception& e) {
            // Catch OOM
            result = {AudioLoadResultStatus::Failure, nullptr, e.what()};
        }

        {
            std::lock_guard<std::mutex> lock(pendingAudioLoadResultMutex);
            pendingAudioLoadResult = std::move(result);
        }
    });
}

void App::StopAudioLoadJob() {
    // Stop the thread
    if (audioLoadThread.joinable()) {
        audioLoadThread.request_stop();
        audioLoadThread.join();
    }
    // The thread will give a cancelled pending result after stopping.
    // This pending result must be cleared before starting a new job, or else
    // the main loop can pick up on the stale result and try to join the
    // new job as a result
    {
        std::lock_guard<std::mutex> lock(pendingAudioLoadResultMutex);
        pendingAudioLoadResult.reset();
    }
    audioClip.reset();
    audioLoadError.clear();
    audioLoadProgress.SetDone(0);
    audioLoadProgress.SetTotal(0);
    audioLoadState = AudioLoadState::Idle;
}

void App::StartAnalysis() {
    StopAnalysisJob();

    // Make copies so they don't change under us during execution
    const AudioClip* clip = audioClip.get();
    const AnalysisOptions opts = analysisOptions;

    analysisThread =
        std::jthread([this, clip, opts](std::stop_token stopToken) {
            AnalysisResult result;
            try {
                result =
                    AnalyzeAudioClip(*clip, opts, stopToken, analysisProgress);
            } catch (const std::exception& e) {
                // Catch OOM
                result = {AnalysisResultStatus::Failure, nullptr, e.what()};
            }

            {
                std::lock_guard<std::mutex> lock(pendingAnalysisResultMutex);
                pendingAnalysisResult = std::move(result);
            }
        });
}

void App::StopAnalysisJob() {
    // Stop the thread
    if (analysisThread.joinable()) {
        analysisThread.request_stop();
        analysisThread.join();
    }
    // The thread will give a cancelled pending result after stopping.
    // This pending result must be cleared before starting a new job, or else
    // the main loop can pick up on the stale result and try to join the
    // new job as a result
    {
        std::lock_guard<std::mutex> lock(pendingAnalysisResultMutex);
        pendingAnalysisResult.reset();
    }
    spectrogram.reset();
    analysisError.clear();
    analysisProgress.SetDone(0);
    analysisProgress.SetTotal(0);
}

void App::RenderSpectrogramWindow() {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGuiWindowFlags windowFlags =
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    ImGui::Begin("Spectrogram", nullptr, windowFlags);
    if (spectrogram) {
        ImVec2 dims = ImGui::GetContentRegionAvail();
        ImVec2 windowPos = ImGui::GetCursorScreenPos();
        // Integer dimensions for image data
        std::uint32_t viewW = static_cast<std::uint32_t>(dims.x);
        std::uint32_t viewH = static_cast<std::uint32_t>(dims.y);
        if (viewW == 0 || viewH == 0) {
            ImGui::End();
            ImGui::PopStyleVar();
            return;
        }

        // Handle interactivity ================

        ImGui::InvisibleButton("##SpectrogramImage", dims,
                               ImGuiButtonFlags_MouseButtonLeft |
                                   ImGuiButtonFlags_MouseButtonMiddle);
        bool isHovered = ImGui::IsItemHovered();
        bool isActive = ImGui::IsItemActive();
        ImGuiIO& io = ImGui::GetIO();
        double duration = audioClip->GetDurationSeconds();
        double newStart = spectrogramViewRange.start;
        double newViewSize = spectrogramViewRange.Length();
        // Zoom with mouse wheel
        if (isHovered && io.MouseWheel != 0.0f) {
            double t =
                std::clamp((io.MousePos.x - windowPos.x) / dims.x, 0.0f, 1.0f);
            double mouseTime = spectrogramViewRange.Lerp(t);
            // Minimum zoom level (16 columns)
            double minViewSize =
                std::min(16.0 * spectrogram->hopSize / spectrogram->sampleRate,
                         duration);
            double maxViewSize = duration;
            newViewSize = std::clamp(
                spectrogramViewRange.Length() * std::pow(0.9, io.MouseWheel),
                minViewSize, maxViewSize);
            // Zoom from mouse position
            newStart = mouseTime - t * newViewSize;
            shouldRedrawSpectrogram = true;
        }
        // Pan with mouse
        if (isActive && io.MouseDelta.x != 0.0f) {
            double timeDelta =
                static_cast<double>(io.MouseDelta.x) / dims.x * newViewSize;
            newStart -= timeDelta;
            shouldRedrawSpectrogram = true;
        }
        // Clamp view to audio clip
        newStart =
            std::clamp(newStart, 0.0, std::max(0.0, duration - newViewSize));
        spectrogramViewRange = {newStart, newStart + newViewSize};

        // Set right status bar text
        if (isHovered) {
            double u =
                std::clamp((io.MousePos.x - windowPos.x) / dims.x, 0.0f, 1.0f);
            double v =
                std::clamp((io.MousePos.y - windowPos.y) / dims.y, 0.0f, 1.0f);
            double time = spectrogramViewRange.Lerp(u);
            float freq;
            if (spectrogramOptions.logScale) {
                float logRatio =
                    spectrogramOptions.maxFreq / spectrogramOptions.minFreq;
                freq =
                    spectrogramOptions.minFreq * std::pow(logRatio, 1.0f - v);
            } else {
                freq = std::lerp(spectrogramOptions.maxFreq,
                                 spectrogramOptions.minFreq, v);
            }
            rightStatusText =
                std::format("{}, {:.0f} Hz", TimeToString(time), freq);
        }

        // Handle rendering ===================

        // Mark spectrogram image as dirty if a resize just happened
        if (spectrogramImage && (viewW != spectrogramImage->GetWidth() ||
                                 viewH != spectrogramImage->GetHeight())) {
            shouldRedrawSpectrogram = true;
        }

        // Re-render spectrogram if dirty
        if (shouldRedrawSpectrogram) {
            DrawSpectrogram(*spectrogram, viewW, viewH, spectrogramViewRange,
                            spectrogramOptions, spectrogramImageData);

            if (!spectrogramImage) {
                // Create image if it doens't exist yet
                spectrogramImage = std::make_unique<Image>(
                    viewW, viewH, spectrogramImageData.data());
            } else {
                spectrogramImage->SetData(viewW, viewH,
                                          spectrogramImageData.data());
            }

            shouldRedrawSpectrogram = false;
        }

        // Display image
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        drawList->AddImage(static_cast<ImTextureID>(spectrogramImage->GetID()),
                           windowPos,
                           {windowPos.x + dims.x, windowPos.y + dims.y});
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

void App::RenderSpectrogramOptionsWindow() {
    ImGui::Begin("Spectrogram Options");
    bool changed = false;

    float freqUpperBound =
        audioClip ? static_cast<float>(audioClip->sampleRate) * 0.5f : 20000.0f;
    float freqFlags =
        ImGuiSliderFlags_AlwaysClamp |
        (spectrogramOptions.logScale
             ? ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_NoRoundToFormat
             : 0);
    changed |=
        ImGui::DragFloat("Min Freq", &spectrogramOptions.minFreq, 9.0f, 1.0f,
                         spectrogramOptions.maxFreq, "%.0f Hz", freqFlags);
    changed |= ImGui::DragFloat("Max Freq", &spectrogramOptions.maxFreq, 9.0f,
                                spectrogramOptions.minFreq, freqUpperBound,
                                "%.0f Hz", freqFlags);
    changed |= ImGui::DragFloat("Min dB", &spectrogramOptions.minDb, 1.0f,
                                -FLT_MAX, spectrogramOptions.maxDb, "%.1f dB",
                                ImGuiSliderFlags_AlwaysClamp);
    changed |= ImGui::DragFloat("Max dB", &spectrogramOptions.maxDb, 1.0f,
                                spectrogramOptions.minDb, FLT_MAX, "%.1f dB",
                                ImGuiSliderFlags_AlwaysClamp);
    changed |= ImGui::Checkbox("Use log scale", &spectrogramOptions.logScale);

    shouldRedrawSpectrogram |= changed;

    ImGui::SeparatorText("FFT Options");

    if (audioClip) {
        ImGui::TextWrapped(
            "You must re-analyze for changes here to take effect.");
    }

    int sampleRate = audioClip ? audioClip->sampleRate : -1;

    static int fftSizeIdx = 1;
    constexpr std::array<int, 4> fftSizes = {256, 512, 1024, 2048};
    if (FFTSizeCombo("FFT Size", &fftSizeIdx, fftSizes, sampleRate)) {
        analysisOptions.fftSize = fftSizes[fftSizeIdx];
        // For now, just have fft size and window size be the same
        analysisOptions.windowSize = fftSizes[fftSizeIdx];
    }
    static int hopSizeIdx = 1;
    constexpr std::array<int, 5> hopSizes = {32, 64, 128, 256, 512};
    if (FFTSizeCombo("Hop Size", &hopSizeIdx, hopSizes, sampleRate)) {
        analysisOptions.hopSize = hopSizes[hopSizeIdx];
    }

    if (audioClip && ImGui::Button("Re-analyze")) {
        StartAnalysis();
    }

    ImGui::End();
}