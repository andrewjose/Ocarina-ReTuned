#include "ship/audio/SDLAudioPlayer.h"
#include <spdlog/spdlog.h>
#include <chrono>
#include <cstdio>
#include <cstring>
#include "ship/audio/retuned_output_gain.h"
// The counters of the RETUNED_AUDIO line, where the frame statistics are applied.
#if __has_include("fast/renderer3ds/retuned_frame_stats.h")
#include "fast/renderer3ds/retuned_frame_stats.h"
#define RETUNED_AUDIO_STATS 1
#endif

namespace Ship {
SDLAudioPlayer::~SDLAudioPlayer() {
    DoClose();
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
}
void SDLAudioPlayer::DoClose() {
    if (mDevice) {
        SDL_PauseAudioDevice(mDevice, 1);
        SDL_CloseAudioDevice(mDevice);
        mDevice = 0;
    }
}
bool SDLAudioPlayer::DoInit() {
    if (SDL_Init(SDL_INIT_AUDIO) != 0) return false;
    mNumChannels = GetNumOutputChannels();
    mPcm.Configure(GetSampleRate(), mNumChannels, std::max(1, GetDesiredBuffered()));
    SDL_AudioSpec want{}, have{};
    want.freq = GetSampleRate();
    want.format = AUDIO_S16SYS;
    want.channels = mNumChannels;
    want.samples = 512;
    want.userdata = this;
    want.callback = [](void* userdata, Uint8* bytes, int length) {
        auto& player = *static_cast<SDLAudioPlayer*>(userdata);
        std::memset(bytes, 0, length);
        auto output=std::span<int16_t>{reinterpret_cast<int16_t*>(bytes), size_t(length) / sizeof(int16_t)};
        player.mPcm.Render(output);
        Retuned::ApplyOutputGain(output,Retuned::OutputVolume.load(),Retuned::OutputMuted.load());
#ifdef RETUNED_AUDIO_STATS
        // Neither allocates nor waits: a clock read and relaxed atomic stores.
        const int64_t frames = length / int64_t(sizeof(int16_t) * std::max(1, player.mNumChannels));
        Retuned::AudioOutputStats.Callback(
            std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(),
            frames * 1000000000LL / std::max(1, player.GetSampleRate()));
        Retuned::AudioOutputStats.Ring(player.mPcm.Overflows(), player.mPcm.DroppedFrames(), player.mPcm.PushedFrames(),
                                       player.mPcm.RenderedFrames(), player.mPcm.ClippedSamples());
#endif
    };
    mDevice = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (!mDevice) {
        SPDLOG_ERROR("SDL_OpenAudio error: {}", SDL_GetError());
        return false;
    }
    SPDLOG_INFO("SDL Audio: {} channels, {} Hz, {} callback frames, {} prebuffer frames",
                mNumChannels, want.freq, have.samples, GetDesiredBuffered());
    // Which Android output path this is decides how much lateness the device forgives.
    const char* driver = SDL_GetCurrentAudioDriver();
    std::fprintf(stderr, "RETUNED_AUDIO_DEVICE driver=%s hz=%d channels=%d callback_frames=%d prebuffer_frames=%d\n",
                 driver ? driver : "unknown", have.freq, static_cast<int>(have.channels), static_cast<int>(have.samples),
                 static_cast<int>(GetDesiredBuffered()));
#ifdef RETUNED_AUDIO_STATS
    Retuned::AudioOutputStats.Restart();
#endif
    SDL_PauseAudioDevice(mDevice, 0);
    return true;
}
int SDLAudioPlayer::Buffered() {
    if (!mDevice) return 0;
    SDL_LockAudioDevice(mDevice);
    const auto count = mPcm.Buffered();
    SDL_UnlockAudioDevice(mDevice);
    return static_cast<int>(count);
}
uint64_t SDLAudioPlayer::OutputUnderruns() const {
    if (!mDevice) return 0;
    SDL_LockAudioDevice(mDevice);
    const auto count = mPcm.Underruns();
    SDL_UnlockAudioDevice(mDevice);
    return count;
}
void SDLAudioPlayer::DoPlay(const uint8_t* bytes, size_t length) {
    if (!mDevice) return;
    SDL_LockAudioDevice(mDevice);
    mPcm.Push({reinterpret_cast<const int16_t*>(bytes), length / sizeof(int16_t)});
    SDL_UnlockAudioDevice(mDevice);
}
void SDLAudioPlayer::DoFlush() {
    if (!mDevice) return;
    SDL_LockAudioDevice(mDevice);
    mPcm.Flush();
    SDL_UnlockAudioDevice(mDevice);
}
}
