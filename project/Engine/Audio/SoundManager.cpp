#include "SoundManager.h"
#include <cassert>
#include <cstring>
#include <algorithm> // ★追加：リストからの削除用
#include <atomic>

namespace cg2Engine {

// ------------------------------
// 再生終了を検知するコールバック
// ------------------------------
class VoiceCallback final : public IXAudio2VoiceCallback {
public:
    // ボイスの寿命をコールバック自身にまとめ、破棄漏れを防ぐ。
    ~VoiceCallback() { DestroyVoice(); }

    // 生成直後のボイスだけを関連付け、外部からの直接書き換えを禁止する。
    void AttachVoice(IXAudio2SourceVoice* voice) {
        assert(voice && !voice_);
        voice_ = voice;
    }

    // 終了通知は音声スレッドから届くので、アトミック変数を通して読む。
    bool IsFinished() const { return isFinished_.load(); }

    // メインスレッドから破棄し、音声側の処理が終わってから所有を解除する。
    void DestroyVoice() {
        if (voice_) {
            voice_->DestroyVoice();
            voice_ = nullptr;
        }
    }

    void __stdcall OnBufferEnd(void*) override {}

    // ストリーム終了
    void __stdcall OnStreamEnd() override {
        // ★XAudio2の別スレッド内なので、ここでは消さずにフラグを立てるだけ！
        isFinished_.store(true);
    }

    // エラー時
    void __stdcall OnVoiceError(void*, HRESULT) override {
        // ★同じくフラグを立てるだけ
        isFinished_.store(true);
    }

    void __stdcall OnVoiceProcessingPassStart(UINT32) override {}
    void __stdcall OnVoiceProcessingPassEnd() override {}
    void __stdcall OnBufferStart(void*) override {}
    void __stdcall OnLoopEnd(void*) override {}

private:
    // 内部状態は公開せず、終了確認と寿命管理の操作だけを提供する。
    IXAudio2SourceVoice* voice_ = nullptr;
    std::atomic_bool isFinished_{ false };
};

SoundManager::SoundManager() = default;

LoopingSound::~LoopingSound() {
    // 再生を止めてから、XAudio2が参照しているPCMバッファを破棄する
    if (voice_) {
        voice_->Stop();
        voice_->DestroyVoice();
    }
}

void LoopingSound::SetVolume(float volume) {
    if (voice_) {
        voice_->SetVolume(std::clamp(volume, 0.0f, 1.0f));
    }
}

std::unique_ptr<LoopingSound> SoundManager::CreateLoopingSound(const SoundData& soundData) {
    if (!xAudio2_ || soundData.buffer.empty()) {
        return nullptr;
    }
    // 生成キーを渡し、ループ音を unique_ptr で所有する。
    auto sound = std::make_unique<LoopingSound>(LoopingSound::ConstructionKey{});
    sound->buffer_ = soundData.buffer;
    if (FAILED(xAudio2_->CreateSourceVoice(&sound->voice_, &soundData.wfex))) {
        return nullptr;
    }
    // ループ音は別の発電機や他シーンの効果音とは独立して停止できる
    XAUDIO2_BUFFER buffer{};
    buffer.pAudioData = sound->buffer_.data();
    buffer.AudioBytes = static_cast<UINT32>(sound->buffer_.size());
    buffer.Flags = XAUDIO2_END_OF_STREAM;
    buffer.LoopCount = XAUDIO2_LOOP_INFINITE;
    sound->voice_->SetVolume(0.0f);
    if (FAILED(sound->voice_->SubmitSourceBuffer(&buffer)) || FAILED(sound->voice_->Start())) {
        return nullptr;
    }
    return sound;
}

SoundManager::~SoundManager() {
    Finalize();
}

bool SoundManager::Initialize() {
    // ---- Media Foundation ----
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(hr)) {
        return false;
    }

    hr = MFStartup(MF_VERSION);
    if (FAILED(hr)) {
        CoUninitialize();
        return false;
    }
    mfInitialized_ = true;

    // ---- XAudio2 ----
    hr = XAudio2Create(&xAudio2_, 0, XAUDIO2_DEFAULT_PROCESSOR);
    if (FAILED(hr)) {
        Finalize();
        return false;
    }
    hr = xAudio2_->CreateMasteringVoice(&masteringVoice_);
    if (FAILED(hr)) {
        Finalize();
        return false;
    }

    return true;
}

// ★追加：毎フレーム呼んで、終わったボイスを安全にお掃除する
void SoundManager::Update() {
    for (auto it = activeVoices_.begin(); it != activeVoices_.end(); ) {
        VoiceCallback* cb = it->get();
        if (cb->IsFinished()) {
            // 削除時のデストラクタでボイスも解放する。
            it = activeVoices_.erase(it);
        } else {
            ++it;
        }
    }
}

void SoundManager::Finalize() {
    // マスターボイスを破棄する前に、所有する再生ボイスをすべて解放する。
    activeVoices_.clear();

    // XAudio2
    if (masteringVoice_) {
        masteringVoice_->DestroyVoice();
        masteringVoice_ = nullptr;
    }
    xAudio2_.Reset();

    // Media Foundation
    if (mfInitialized_) {
        MFShutdown();
        mfInitialized_ = false;
    }

    // COM
    CoUninitialize();
}

SoundData SoundManager::SoundLoad(const wchar_t* filename) {
    // （元のコードから変更なしのため、中略・そのままコピペでお使いください）
    assert(mfInitialized_ && "SoundManager::Initialize()でMFStartupしてから呼んでください");

    Microsoft::WRL::ComPtr<IMFSourceReader> reader;
    HRESULT hr = MFCreateSourceReaderFromURL(filename, nullptr, &reader);
    assert(SUCCEEDED(hr));

    Microsoft::WRL::ComPtr<IMFMediaType> outType;
    hr = MFCreateMediaType(&outType);
    assert(SUCCEEDED(hr));

    hr = outType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    assert(SUCCEEDED(hr));
    hr = outType->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
    assert(SUCCEEDED(hr));

    hr = reader->SetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, outType.Get());
    assert(SUCCEEDED(hr));

    Microsoft::WRL::ComPtr<IMFMediaType> currentType;
    hr = reader->GetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, &currentType);
    assert(SUCCEEDED(hr));

    WAVEFORMATEX* wfexTemp = nullptr;
    UINT32 wfexSize = 0;
    hr = MFCreateWaveFormatExFromMFMediaType(currentType.Get(), &wfexTemp, &wfexSize);
    assert(SUCCEEDED(hr));

    SoundData sound{};
    sound.wfex = *wfexTemp;              // 値コピー
    CoTaskMemFree(wfexTemp);             // MFが確保したので解放

    while (true) {
        DWORD streamIndex = 0;
        DWORD flags = 0;
        LONGLONG timestamp = 0;
        Microsoft::WRL::ComPtr<IMFSample> sample;

        hr = reader->ReadSample(
            (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM,
            0,
            &streamIndex,
            &flags,
            &timestamp,
            &sample
        );
        assert(SUCCEEDED(hr));

        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
            break;
        }
        if (!sample) {
            continue;
        }

        Microsoft::WRL::ComPtr<IMFMediaBuffer> mediaBuffer;
        hr = sample->ConvertToContiguousBuffer(&mediaBuffer);
        assert(SUCCEEDED(hr));

        BYTE* data = nullptr;
        DWORD maxLen = 0;
        DWORD curLen = 0;
        hr = mediaBuffer->Lock(&data, &maxLen, &curLen);
        assert(SUCCEEDED(hr));

        size_t oldSize = sound.buffer.size();
        sound.buffer.resize(oldSize + curLen);
        std::memcpy(sound.buffer.data() + oldSize, data, curLen);

        hr = mediaBuffer->Unlock();
        assert(SUCCEEDED(hr));
    }

    return sound;
}

void SoundManager::SoundUnload(SoundData* soundData) {
    if (!soundData) { return; }
    soundData->buffer.clear();
    soundData->buffer.shrink_to_fit();
    soundData->wfex = {};
}

void SoundManager::SoundPlayWave(const SoundData& soundData) {
    assert(xAudio2_);
    assert(!soundData.buffer.empty());

    auto callback = std::make_unique<VoiceCallback>();

    IXAudio2SourceVoice* sourceVoice = nullptr;
    HRESULT hr = xAudio2_->CreateSourceVoice(
        &sourceVoice,
        &soundData.wfex,
        0,
        XAUDIO2_DEFAULT_FREQ_RATIO,
		callback.get()
    );
    assert(SUCCEEDED(hr));

    callback->AttachVoice(sourceVoice);

    XAUDIO2_BUFFER buf{};
    buf.pAudioData = soundData.buffer.data();
    buf.AudioBytes = (UINT32)soundData.buffer.size();
    buf.Flags = XAUDIO2_END_OF_STREAM;

    hr = sourceVoice->SubmitSourceBuffer(&buf);
    assert(SUCCEEDED(hr));

    hr = sourceVoice->Start();
    assert(SUCCEEDED(hr));

    // ★追加：破棄リストに登録して管理下に置く
    activeVoices_.push_back(std::move(callback));
}

} // cg2Engine 名前空間の終わり
