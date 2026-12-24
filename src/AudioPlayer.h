#pragma once

#include <string>
#include <cstdint>

#include "AudioClip.h"

struct MIX_Mixer;
struct MIX_Track;
struct MIX_Audio;

class AudioPlayer {
   public:
    AudioPlayer();
    ~AudioPlayer();
    AudioPlayer(const AudioPlayer&) = delete;
    AudioPlayer& operator=(const AudioPlayer&) = delete;

    bool SetAudioClip(const AudioClip& clip, std::string& error);
    void ClearAudioClip();
    bool HasAudioClip();

    void Play();
    void Stop();

    void SetStartFrame(std::int64_t start);
    void SetStartPosition(double startSeconds);

    std::int64_t GetStartFrame();
    double GetStartPosition();
    std::int64_t GetCurrentFrame();
    double GetCurrentPosition();
    bool IsPlaying();

   private:
    MIX_Mixer* mixer = nullptr;
    MIX_Track* track = nullptr;
    MIX_Audio* audio = nullptr;

    std::int64_t startFrame = 0;
    int sampleRate = 44100;
    std::int64_t durationFrames = 0;

    double FrameToSeconds(std::int64_t frame);
    std::int64_t SecondsToFrame(double seconds);
};