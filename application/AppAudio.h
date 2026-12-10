#pragma once
#include "audio/AudioSystem.h"

#include <string>

class AppAudio {
public:
    bool Initialize();
    void Finalize();
    void Update();

    ge3::audio::SoundHandle LoadSound(const std::string& path);
    ge3::audio::SoundHandle LoadWave(const std::string& path);
    ge3::audio::SoundHandle CreateTone(
        const std::string& id,
        float frequencyHz,
        float durationSeconds,
        float amplitude = 0.5f);
    bool Play(ge3::audio::SoundHandle handle, float volume = 1.0f, bool loop = false);
    bool PlaySpatial(
        ge3::audio::SoundHandle handle,
        float volume,
        float pan,
        float pitch = 1.0f,
        bool loop = false);
    void Stop(ge3::audio::SoundHandle handle);
    void SetPlayback(ge3::audio::SoundHandle handle, float volume, float pitch = 1.0f);
    void SetPaused(ge3::audio::SoundHandle handle, bool paused);
    void Unload(ge3::audio::SoundHandle handle);

private:
    ge3::audio::AudioSystem audioSystem_;
};
