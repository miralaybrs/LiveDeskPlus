#pragma once

#include <array>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace lse {

struct AudioData {
    std::array<float, 64> bands{};   // 64 logarithmic frequency bands [0.0, 1.0]
    std::array<float, 4> energy{};   // x=bass, y=mid, z=treble, w=overall [0.0, 1.0]
};

class AudioAnalyzer {
public:
    AudioAnalyzer();
    ~AudioAnalyzer();

    AudioAnalyzer(const AudioAnalyzer&) = delete;
    AudioAnalyzer& operator=(const AudioAnalyzer&) = delete;

    void Start();
    void Stop();

    // Pauses/resumes WASAPI capture thread (e.g. during Smart Pause).
    void SetPaused(bool paused);

    // Thread-safe copy of the latest smoothed FFT bands and energy values.
    AudioData GetAudioData() const;

private:
    static constexpr size_t kFftSize = 1024;

    void CaptureThreadMain();
    void ProcessFft(uint32_t sampleRate);
    void DecayToZero();
    static void Radix2Fft(std::array<float, kFftSize>& real, std::array<float, kFftSize>& imag);

    std::thread worker_;
    std::atomic<bool> running_{ false };
    std::atomic<bool> paused_{ false };

    std::mutex pauseMutex_;
    std::condition_variable pauseCv_;

    mutable std::mutex dataMutex_;
    AudioData latestData_{};

    // Worker-thread-only DSP state
    std::array<float, kFftSize> hannWindow_{};
    std::array<float, kFftSize> ringBuffer_{};
    size_t ringWritePos_ = 0;
    std::array<float, 64> smoothedBands_{};
    std::array<float, 4> smoothedEnergy_{};
};

} // namespace lse
