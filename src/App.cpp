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

App::App(SDL_Window* window) : window(window) {}

App::~App() {
    // Cancel any active jobs
    if (audioLoadThread.joinable()) {
        audioLoadThread.request_stop();
        audioLoadThread.join();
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
            // TODO: start FFT job here
            statusBarText = "Ready";
        } else if (result.status == AudioLoadResultStatus::Failure) {
            audioLoadState = AudioLoadState::Failed;
            statusBarText = "Error: " + result.error;
        }
        // NOTE: if status is Cancelled, this can only happen if a new
        // loading job has superseded it -> the audioLoadState should
        // still be Loading, so we don't need to do anything.
    }

    // Update status bar while loading
    if (audioLoadState == AudioLoadState::Loading) {
        statusBarText = "Loading audio...";
        uint64_t done = audioLoadProgress.done.load(std::memory_order_relaxed);
        uint64_t total =
            audioLoadProgress.total.load(std::memory_order_relaxed);
        if (total > 0) {
            float progress =
                std::clamp(static_cast<float>(done) / total, 0.0f, 1.0f);
            statusBarText +=
                std::format(" {}%", static_cast<int>(progress * 100.0f));
        }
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
        } else {
            ImGui::Text("No audio clip loaded.");
        }
        ImGui::End();
    }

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
    // Cancel old job
    if (audioLoadThread.joinable()) {
        audioLoadThread.request_stop();
        audioLoadThread.join();
    }
    // Don't try to load anything in the meantime.
    // Also, if the old job was cancelled, this clears the old cancelled
    // load result, so we don't need to handle that case elsewhere.
    {
        std::lock_guard<std::mutex> lock(pendingAudioLoadResultMutex);
        pendingAudioLoadResult.reset();
    }
    // Clear old data
    audioClip.reset();
    // Reset progress
    audioLoadProgress.done.store(0);
    audioLoadProgress.total.store(0);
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
