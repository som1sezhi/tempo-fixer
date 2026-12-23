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
            StartAnalysis();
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
            spectrogramViewRange = {0.0, audioClip->GetDurationSeconds()};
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
            ImGui::EndMenuBar();
        }
        ImGui::End();
    }

    ImGui::Render();
}

void App::OpenFile(const std::string& path) {
    // Cancel old jobs
    if (audioLoadThread.joinable()) {
        audioLoadThread.request_stop();
        audioLoadThread.join();
    }
    if (analysisThread.joinable()) {
        analysisThread.request_stop();
        analysisThread.join();
    }
    // Don't try to load anything in the meantime.
    // Also, if the old job was cancelled, this clears the old cancelled
    // load result, so we don't need to handle that case elsewhere.
    {
        std::lock_guard<std::mutex> lock(pendingAudioLoadResultMutex);
        pendingAudioLoadResult.reset();
    }
    {
        std::lock_guard<std::mutex> lock(pendingAnalysisResultMutex);
        pendingAnalysisResult.reset();
    }
    // Clear old data
    audioClip.reset();
    audioLoadError.clear();
    spectrogram.reset();
    analysisError.clear();
    // Reset progress
    audioLoadProgress.SetDone(0);
    audioLoadProgress.SetTotal(0);
    audioLoadState = AudioLoadState::Loading;
    analysisProgress.SetDone(0);
    analysisProgress.SetTotal(0);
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

void App::StartAnalysis() {
    // These are already reset in OpenFile(), but just in case we'd like to
    // re-run analysis separately, we reset the analysis-related state
    spectrogram.reset();
    analysisError.clear();
    analysisProgress.SetDone(0);
    analysisProgress.SetTotal(0);

    const AudioClip* clip = audioClip.get();
    analysisThread = std::jthread([this, clip](std::stop_token stopToken) {
        AnalysisResult result;
        try {
            result = AnalyzeAudioClip(*clip, stopToken, analysisProgress);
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
        ImGuiIO& io = ImGui::GetIO();
        double duration = audioClip->GetDurationSeconds();
        double newStart = spectrogramViewRange.start;
        double newViewSize = spectrogramViewRange.Length();
        // Zoom with mouse wheel
        if (ImGui::IsItemHovered() && io.MouseWheel != 0.0f) {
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
        if (ImGui::IsItemActive() && io.MouseDelta.x != 0.0f) {
            double timeDelta =
                static_cast<double>(io.MouseDelta.x) / dims.x * newViewSize;
            newStart -= timeDelta;
            shouldRedrawSpectrogram = true;
        }
        // Clamp view to audio clip
        newStart =
            std::clamp(newStart, 0.0, std::max(0.0, duration - newViewSize));
        spectrogramViewRange = {newStart, newStart + newViewSize};

        // Handle rendering ===================

        // Mark spectrogram image as dirty if a resize just happened
        if (spectrogramImage && (viewW != spectrogramImage->GetWidth() ||
                                 viewH != spectrogramImage->GetHeight())) {
            shouldRedrawSpectrogram = true;
        }

        // Re-render spectrogram if dirty
        if (shouldRedrawSpectrogram) {
            DrawSpectrogram(*spectrogram, viewW, viewH, spectrogramViewRange,
                            spectrogramImageData);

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
