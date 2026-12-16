#pragma once

#include "imgui.h"
#include <SDL3/SDL.h>
#include <memory>

#include "AudioClip.h"

class App {
   public:
    App(SDL_Window* window);
    ~App();

    void OnFrame();

   private:
    SDL_Window* window = nullptr;

    std::unique_ptr<AudioClip> audioClip;

    bool showDemoWindow = true;
    bool showAnotherWindow = false;
    ImVec4 clearColor = ImVec4(0.45f, 0.55f, 1.00f, 1.00f);

    void OpenFile(const std::string& path);
};