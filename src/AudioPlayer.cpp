#include "AudioPlayer.h"
#include <SDL3_mixer/SDL_mixer.h>
#include <cmath>
#include <algorithm>

#include "Logging.h"

AudioPlayer::AudioPlayer() {
    mixer = MIX_CreateMixerDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, NULL);
    if (!mixer) {
        LogSDLError("MIX_CreateMixerDevice");
        return;
    }
    track = MIX_CreateTrack(mixer);
    if (!track) {
        LogSDLError("MIX_CreateTrack");
        return;
    }
}

AudioPlayer::~AudioPlayer() {
    MIX_DestroyAudio(audio);  // legal no-op if NULL
    MIX_DestroyTrack(track);  // legal no-op if NULL
    if (mixer) MIX_DestroyMixer(mixer);
}

bool AudioPlayer::SetAudioClip(const AudioClip& clip, std::string& error) {
    if (!track) {
        error = "Audio player could not be initialized";
        return false;
    }

    ClearAudioClip();  // in case there's an audio clip already loaded
    startFrame = 0;

    SDL_AudioSpec spec;
    spec.format = SDL_AUDIO_F32;
    spec.channels = clip.channels;
    spec.freq = clip.sampleRate;
    audio = MIX_LoadRawAudioNoCopy(mixer, clip.samples.data(),
                                   clip.samples.size() * sizeof(float), &spec,
                                   false);
    if (!audio) {
        LogSDLError("MIX_LoadRawAudioNoCopy");
        error = SDL_GetError();
        return false;
    }

    if (!MIX_SetTrackAudio(track, audio)) {
        LogSDLError("MIX_SetTrackAudio");
        error = SDL_GetError();
        MIX_DestroyAudio(audio);
        audio = nullptr;
        return false;
    }

    sampleRate = clip.sampleRate;
    durationFrames = static_cast<std::int64_t>(clip.GetSampleCount());

    return true;
}

void AudioPlayer::ClearAudioClip() {
    // Reset playback state
    startFrame = 0;
    durationFrames = 0;

    if (!track || !audio) return;

    Stop();
    if (!MIX_SetTrackAudio(track, NULL)) {
        LogSDLError("MIX_SetTrackAudio");
    }
    MIX_DestroyAudio(audio);
    audio = nullptr;
}

bool AudioPlayer::HasAudioClip() { return audio != nullptr; }

void AudioPlayer::Play() {
    if (!track || !audio) return;

    SDL_PropertiesID props = SDL_CreateProperties();
    if (props == 0) {
        LogSDLError("SDL_CreateProperties");
        return;
    }
    if (!SDL_SetNumberProperty(props, MIX_PROP_PLAY_START_FRAME_NUMBER,
                               startFrame)) {
        LogSDLError("SDL_SetNumberProperty");
        SDL_DestroyProperties(props);
        return;
    }
    if (!MIX_PlayTrack(track, props)) {
        LogSDLError("MIX_PlayTrack");
    }
    SDL_DestroyProperties(props);
}

void AudioPlayer::Stop() {
    if (!track) return;

    if (!MIX_StopTrack(track, 0)) {
        LogSDLError("MIX_StopTrack");
    }
}

void AudioPlayer::SetStartFrame(std::int64_t start) {
    if (durationFrames <= 0) {  // in case there is no clip loaded
        startFrame = 0;
        return;
    }
    startFrame = std::clamp(start, std::int64_t{0}, durationFrames - 1);
}

void AudioPlayer::SetStartPosition(double startSeconds) {
    SetStartFrame(SecondsToFrame(startSeconds));
}

std::int64_t AudioPlayer::GetStartFrame() { return startFrame; }

double AudioPlayer::GetStartPosition() {
    return FrameToSeconds(GetStartFrame());
}

std::int64_t AudioPlayer::GetCurrentFrame() {
    if (IsPlaying()) {
        std::int64_t pos = MIX_GetTrackPlaybackPosition(track);
        if (pos == -1) {
            LogSDLError("MIX_GetTrackPlaybackPosition");
            return startFrame;
        } else {
            return std::clamp(pos, std::int64_t{0}, durationFrames);
        }
    }
    return startFrame;  // If stopped
}

double AudioPlayer::GetCurrentPosition() {
    return FrameToSeconds(GetCurrentFrame());
}

bool AudioPlayer::IsPlaying() {
    // Note: this returns false if track is null
    return MIX_TrackPlaying(track);
}

double AudioPlayer::FrameToSeconds(std::int64_t frame) {
    return static_cast<double>(frame) / sampleRate;
}

std::int64_t AudioPlayer::SecondsToFrame(double seconds) {
    return static_cast<std::int64_t>(std::round(seconds * sampleRate));
}