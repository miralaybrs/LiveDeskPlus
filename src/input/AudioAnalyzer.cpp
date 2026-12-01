#include "input/AudioAnalyzer.h"

#include <windows.h>
#include <audioclient.h>
#include <avrt.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace lse {

namespace {

constexpr float kPi = 3.14159265358979323846f;

// Local standard WAVEFORMATEXTENSIBLE subformat GUIDs to avoid extra link dependencies
constexpr GUID kSubFormatPcm = {
    0x00000001, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 }
};

constexpr GUID kSubFormatIeeeFloat = {
    0x00000003, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 }
};

bool IsIeeeFloatFormat(const WAVEFORMATEX* fmt) {
    if (!fmt) return false;
    if (fmt->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) {
        return true;
    }
    if (fmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE && fmt->cbSize >= 22) {
        const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(fmt);
        return std::memcmp(&ext->SubFormat, &kSubFormatIeeeFloat, sizeof(GUID)) == 0;
    }
    return false;
}

bool IsPcmFormat(const WAVEFORMATEX* fmt) {
    if (!fmt) return false;
    if (fmt->wFormatTag == WAVE_FORMAT_PCM) {
        return true;
    }
    if (fmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE && fmt->cbSize >= 22) {
        const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(fmt);
        return std::memcmp(&ext->SubFormat, &kSubFormatPcm, sizeof(GUID)) == 0;
    }
    return false;
}

} // namespace

AudioAnalyzer::AudioAnalyzer() {
    for (size_t i = 0; i < kFftSize; ++i) {
        hannWindow_[i] = 0.5f * (1.0f - std::cos(2.0f * kPi * static_cast<float>(i) / static_cast<float>(kFftSize - 1)));
    }
}

AudioAnalyzer::~AudioAnalyzer() {
    Stop();
}

void AudioAnalyzer::Start() {
    if (running_.exchange(true)) {
        return;
    }
    worker_ = std::thread(&AudioAnalyzer::CaptureThreadMain, this);
}

void AudioAnalyzer::Stop() {
    if (!running_.exchange(false)) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(pauseMutex_);
        paused_.store(false, std::memory_order_relaxed);
    }
    pauseCv_.notify_all();

    if (worker_.joinable()) {
        worker_.join();
    }
}

void AudioAnalyzer::SetPaused(bool paused) {
    const bool prev = paused_.exchange(paused, std::memory_order_relaxed);
    if (prev != paused) {
        std::lock_guard<std::mutex> lock(pauseMutex_);
        pauseCv_.notify_all();
    }
}

AudioData AudioAnalyzer::GetAudioData() const {
    std::lock_guard<std::mutex> lock(dataMutex_);
    return latestData_;
}

void AudioAnalyzer::DecayToZero() {
    for (float& b : smoothedBands_) {
        b *= 0.85f;
        if (b < 0.0005f) b = 0.0f;
    }
    for (float& e : smoothedEnergy_) {
        e *= 0.85f;
        if (e < 0.0005f) e = 0.0f;
    }

    std::lock_guard<std::mutex> lock(dataMutex_);
    latestData_.bands = smoothedBands_;
    latestData_.energy = smoothedEnergy_;
}

void AudioAnalyzer::Radix2Fft(std::array<float, kFftSize>& real, std::array<float, kFftSize>& imag) {
    // Bit-reversal permutation
    size_t j = 0;
    for (size_t i = 1; i < kFftSize; ++i) {
        size_t bit = kFftSize >> 1;
        for (; j & bit; bit >>= 1) {
            j ^= bit;
        }
        j ^= bit;
        if (i < j) {
            std::swap(real[i], real[j]);
            std::swap(imag[i], imag[j]);
        }
    }

    // Iterative Cooley-Tukey butterfly stages
    for (size_t len = 2; len <= kFftSize; len <<= 1) {
        const float angle = -2.0f * kPi / static_cast<float>(len);
        const float wLenR = std::cos(angle);
        const float wLenI = std::sin(angle);
        const size_t halfLen = len >> 1;

        for (size_t i = 0; i < kFftSize; i += len) {
            float wR = 1.0f;
            float wI = 0.0f;
            for (size_t k = 0; k < halfLen; ++k) {
                const size_t uIdx = i + k;
                const size_t vIdx = uIdx + halfLen;

                const float uR = real[uIdx];
                const float uI = imag[uIdx];
                const float vR = real[vIdx] * wR - imag[vIdx] * wI;
                const float vI = real[vIdx] * wI + imag[vIdx] * wR;

                real[uIdx] = uR + vR;
                imag[uIdx] = uI + vI;
                real[vIdx] = uR - vR;
                imag[vIdx] = uI - vI;

                const float nextWR = wR * wLenR - wI * wLenI;
                wI = wR * wLenI + wI * wLenR;
                wR = nextWR;
            }
        }
    }
}

void AudioAnalyzer::ProcessFft(uint32_t sampleRate) {
    std::array<float, kFftSize> real{};
    std::array<float, kFftSize> imag{};

    // Copy ring buffer in chronological order with Hann window applied
    for (size_t i = 0; i < kFftSize; ++i) {
        const size_t idx = (ringWritePos_ + i) % kFftSize;
        real[i] = ringBuffer_[idx] * hannWindow_[i];
        imag[i] = 0.0f;
    }

    Radix2Fft(real, imag);

    const size_t halfN = kFftSize / 2;
    const float sr = static_cast<float>(sampleRate > 0 ? sampleRate : 48000);
    const float binHz = sr / static_cast<float>(kFftSize);

    // Precompute normalized magnitudes for positive frequencies
    std::array<float, kFftSize / 2> mag{};
    for (size_t i = 0; i < halfN; ++i) {
        const float m = std::sqrt(real[i] * real[i] + imag[i] * imag[i]) / (static_cast<float>(kFftSize) * 0.25f);
        mag[i] = m;
    }

    // Map bins logarithmically from 20 Hz to min(16000 Hz, 0.45 * sampleRate) into 64 bands
    const float minFreq = 20.0f;
    const float maxFreq = std::min(16000.0f, sr * 0.45f);
    const float logRatio = std::log(maxFreq / minFreq);

    for (size_t b = 0; b < 64; ++b) {
        const float t0 = static_cast<float>(b) / 64.0f;
        const float t1 = static_cast<float>(b + 1) / 64.0f;
        const float f0 = minFreq * std::exp(logRatio * t0);
        const float f1 = minFreq * std::exp(logRatio * t1);

        size_t binStart = static_cast<size_t>(std::floor(f0 / binHz));
        size_t binEnd = static_cast<size_t>(std::ceil(f1 / binHz));
        binStart = std::clamp<size_t>(binStart, 1, halfN - 1);
        binEnd = std::clamp<size_t>(binEnd, binStart, halfN - 1);

        float peak = 0.0f;
        for (size_t k = binStart; k <= binEnd; ++k) {
            if (mag[k] > peak) {
                peak = mag[k];
            }
        }

        // Gentle high-frequency tilt compensation + perceptual compression into [0, 1]
        const float freqBoost = 1.0f + 1.8f * t0;
        const float shaped = std::clamp(std::log1p(peak * 6.0f * freqBoost) / std::log1p(6.0f), 0.0f, 1.0f);

        // Fast attack, smooth decay
        const float alpha = (shaped > smoothedBands_[b]) ? 0.55f : 0.18f;
        smoothedBands_[b] += (shaped - smoothedBands_[b]) * alpha;
    }

    // Compute bass (20-250 Hz), mid (250-2000 Hz), treble (2000-16000 Hz), and overall energy
    auto bandRangeAvg = [&](size_t startIdx, size_t endIdx) -> float {
        float sum = 0.0f;
        size_t count = 0;
        for (size_t i = startIdx; i < endIdx && i < 64; ++i) {
            sum += smoothedBands_[i];
            ++count;
        }
        return count > 0 ? (sum / static_cast<float>(count)) : 0.0f;
    };

    // With 64 log bands over 20..16000 Hz:
    // ~0..23 -> 20..250 Hz (bass), ~23..44 -> 250..2000 Hz (mid), ~44..64 -> 2000..16000 Hz (treble)
    const float bass = std::clamp(bandRangeAvg(0, 23) * 1.25f, 0.0f, 1.0f);
    const float mid = std::clamp(bandRangeAvg(23, 44) * 1.15f, 0.0f, 1.0f);
    const float treble = std::clamp(bandRangeAvg(44, 64) * 1.15f, 0.0f, 1.0f);
    const float overall = std::clamp(bass * 0.45f + mid * 0.35f + treble * 0.20f, 0.0f, 1.0f);

    const float rawEnergy[4] = { bass, mid, treble, overall };
    for (int i = 0; i < 4; ++i) {
        const float alpha = (rawEnergy[i] > smoothedEnergy_[i]) ? 0.50f : 0.15f;
        smoothedEnergy_[i] += (rawEnergy[i] - smoothedEnergy_[i]) * alpha;
    }

    std::lock_guard<std::mutex> lock(dataMutex_);
    latestData_.bands = smoothedBands_;
    latestData_.energy = smoothedEnergy_;
}

void AudioAnalyzer::CaptureThreadMain() {
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    DWORD taskIndex = 0;
    HANDLE mmcssHandle = AvSetMmThreadCharacteristicsW(L"Audio", &taskIndex);

    while (running_.load(std::memory_order_relaxed)) {
        // Wait cleanly when paused
        if (paused_.load(std::memory_order_relaxed)) {
            DecayToZero();
            std::unique_lock<std::mutex> lock(pauseMutex_);
            pauseCv_.wait(lock, [this]() {
                return !running_.load(std::memory_order_relaxed) ||
                       !paused_.load(std::memory_order_relaxed);
            });
            continue;
        }

        Microsoft::WRL::ComPtr<IMMDeviceEnumerator> enumerator;
        HRESULT hr = CoCreateInstance(
            __uuidof(MMDeviceEnumerator),
            nullptr,
            CLSCTX_ALL,
            __uuidof(IMMDeviceEnumerator),
            reinterpret_cast<void**>(enumerator.GetAddressOf())
        );

        Microsoft::WRL::ComPtr<IMMDevice> device;
        if (SUCCEEDED(hr)) {
            hr = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device);
        }

        Microsoft::WRL::ComPtr<IAudioClient> audioClient;
        if (SUCCEEDED(hr)) {
            hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                  reinterpret_cast<void**>(audioClient.GetAddressOf()));
        }

        WAVEFORMATEX* mixFormat = nullptr;
        if (SUCCEEDED(hr)) {
            hr = audioClient->GetMixFormat(&mixFormat);
        }

        if (SUCCEEDED(hr) && mixFormat) {
            constexpr REFERENCE_TIME kBufferDuration = 500000; // 50 ms
            hr = audioClient->Initialize(
                AUDCLNT_SHAREMODE_SHARED,
                AUDCLNT_STREAMFLAGS_LOOPBACK,
                kBufferDuration,
                0,
                mixFormat,
                nullptr
            );
        }

        Microsoft::WRL::ComPtr<IAudioCaptureClient> captureClient;
        if (SUCCEEDED(hr)) {
            hr = audioClient->GetService(
                __uuidof(IAudioCaptureClient),
                reinterpret_cast<void**>(captureClient.GetAddressOf())
            );
        }

        if (SUCCEEDED(hr)) {
            hr = audioClient->Start();
        }

        if (FAILED(hr) || !mixFormat || !captureClient) {
            if (mixFormat) {
                CoTaskMemFree(mixFormat);
            }
            DecayToZero();
            // Retry gracefully after a short sleep (e.g. no audio device connected)
            for (int i = 0; i < 20 && running_.load(std::memory_order_relaxed); ++i) {
                if (paused_.load(std::memory_order_relaxed)) break;
                Sleep(100);
            }
            continue;
        }

        const uint32_t sampleRate = mixFormat->nSamplesPerSec;
        const uint16_t channels = std::max<uint16_t>(1, mixFormat->nChannels);
        const uint16_t bitsPerSample = mixFormat->wBitsPerSample;
        const bool isFloat = IsIeeeFloatFormat(mixFormat);
        const bool isPcm = IsPcmFormat(mixFormat);

        while (running_.load(std::memory_order_relaxed) && !paused_.load(std::memory_order_relaxed)) {
            UINT32 packetLength = 0;
            hr = captureClient->GetNextPacketSize(&packetLength);
            if (FAILED(hr)) {
                break; // Device invalidated or disconnected -> reinitialize
            }

            bool gotAudio = false;
            while (packetLength > 0) {
                BYTE* data = nullptr;
                UINT32 numFrames = 0;
                DWORD flags = 0;

                hr = captureClient->GetBuffer(&data, &numFrames, &flags, nullptr, nullptr);
                if (FAILED(hr)) {
                    break;
                }

                const bool isSilent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0 || data == nullptr;
                for (UINT32 f = 0; f < numFrames; ++f) {
                    float mono = 0.0f;
                    if (!isSilent) {
                        if (isFloat && bitsPerSample == 32) {
                            const auto* samples = reinterpret_cast<const float*>(data) + f * channels;
                            for (uint16_t c = 0; c < channels; ++c) {
                                mono += samples[c];
                            }
                            mono /= static_cast<float>(channels);
                        } else if (isPcm && bitsPerSample == 16) {
                            const auto* samples = reinterpret_cast<const int16_t*>(data) + f * channels;
                            for (uint16_t c = 0; c < channels; ++c) {
                                mono += static_cast<float>(samples[c]) / 32768.0f;
                            }
                            mono /= static_cast<float>(channels);
                        } else if (isPcm && bitsPerSample == 32) {
                            const auto* samples = reinterpret_cast<const int32_t*>(data) + f * channels;
                            for (uint16_t c = 0; c < channels; ++c) {
                                mono += static_cast<float>(samples[c]) / 2147483648.0f;
                            }
                            mono /= static_cast<float>(channels);
                        }
                    }

                    ringBuffer_[ringWritePos_] = mono;
                    ringWritePos_ = (ringWritePos_ + 1) % kFftSize;
                }

                captureClient->ReleaseBuffer(numFrames);
                gotAudio = true;

                hr = captureClient->GetNextPacketSize(&packetLength);
                if (FAILED(hr)) {
                    break;
                }
            }

            if (FAILED(hr)) {
                break;
            }

            if (gotAudio) {
                ProcessFft(sampleRate);
            } else {
                // WASAPI loopback delivers no packets when audio stream is completely silent
                DecayToZero();
            }

            Sleep(12); // ~80 Hz capture cadence, negligible CPU usage
        }

        audioClient->Stop();
        CoTaskMemFree(mixFormat);
    }

    if (mmcssHandle) {
        AvRevertMmThreadCharacteristics(mmcssHandle);
    }
    if (SUCCEEDED(comHr)) {
        CoUninitialize();
    }
}

} // namespace lse
