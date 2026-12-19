#include "app/intro_sound.h"

#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <shlwapi.h>
#include <wrl/client.h>
#include <xaudio2.h>

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace ly::app {

using Microsoft::WRL::ComPtr;

namespace {
constexpr float BASE = 0.7f;
}

struct IntroSound::Impl {
    std::vector<BYTE> pcm;
    WAVEFORMATEX fmt{};
    ComPtr<IXAudio2> xa;
    IXAudio2MasteringVoice* master = nullptr;
    IXAudio2SourceVoice* voice = nullptr;
    bool mf = false;
    ~Impl() {
        if (voice) {
            voice->Stop();
            voice->DestroyVoice();
        }
        if (master) master->DestroyVoice();
        xa.Reset();
        if (mf) MFShutdown();
    }
};

static bool decode(IntroSound::Impl& d) {
    HRSRC rs = FindResourceW(nullptr, L"INTRO_SOUND", MAKEINTRESOURCEW(10)  );
    if (!rs) return false;
    HGLOBAL h = LoadResource(nullptr, rs);
    const BYTE* data = h ? static_cast<const BYTE*>(LockResource(h)) : nullptr;
    DWORD size = SizeofResource(nullptr, rs);
    if (!data || !size) return false;
    if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_LITE))) return false;
    d.mf = true;
    ComPtr<IStream> st;
    st.Attach(SHCreateMemStream(data, size));
    if (!st) return false;
    ComPtr<IMFByteStream> bs;
    if (FAILED(MFCreateMFByteStreamOnStream(st.Get(), &bs))) return false;
    ComPtr<IMFAttributes> ba;
    if (SUCCEEDED(bs.As(&ba))) ba->SetString(MF_BYTESTREAM_CONTENT_TYPE, L"audio/mpeg");
    ComPtr<IMFSourceReader> r;
    if (FAILED(MFCreateSourceReaderFromByteStream(bs.Get(), nullptr, &r))) return false;
    ComPtr<IMFMediaType> want;
    MFCreateMediaType(&want);
    want->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    want->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
    want->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    if (FAILED(r->SetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, want.Get()))) return false;
    ComPtr<IMFMediaType> got;
    if (FAILED(r->GetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, &got))) return false;
    UINT32 ch = 0, rate = 0;
    got->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &ch);
    got->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate);
    if (!ch || !rate) return false;
    d.fmt.wFormatTag = WAVE_FORMAT_PCM;
    d.fmt.nChannels = static_cast<WORD>(ch);
    d.fmt.nSamplesPerSec = rate;
    d.fmt.wBitsPerSample = 16;
    d.fmt.nBlockAlign = static_cast<WORD>(ch * 2);
    d.fmt.nAvgBytesPerSec = rate * ch * 2;
    for (;;) {
        DWORD flags = 0;
        ComPtr<IMFSample> s;
        if (FAILED(r->ReadSample(MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, nullptr, &flags, nullptr, &s))) return false;
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
        if (!s) continue;
        ComPtr<IMFMediaBuffer> b;
        if (FAILED(s->ConvertToContiguousBuffer(&b))) continue;
        BYTE* p = nullptr;
        DWORD n = 0;
        if (SUCCEEDED(b->Lock(&p, nullptr, &n))) {
            d.pcm.insert(d.pcm.end(), p, p + n);
            b->Unlock();
        }
        if (d.pcm.size() > 8u * 1024 * 1024) break;
    }
    return !d.pcm.empty();
}

std::unique_ptr<IntroSound> IntroSound::load(double lead_ms) {
    std::unique_ptr<IntroSound> s(new IntroSound());
    s->d = std::make_unique<Impl>();
    Impl& d = *s->d;
    if (!decode(d)) return nullptr;
    d.pcm.insert(d.pcm.begin(), static_cast<size_t>(lead_ms / 1000 * d.fmt.nSamplesPerSec) * d.fmt.nBlockAlign, 0);
    if (const char* f = std::getenv("YOIZENTRA_SOUND_DUMP"))
        if (FILE* o = std::fopen(f, "wb")) {
            std::fwrite(d.pcm.data(), 1, d.pcm.size(), o);
            std::fclose(o);
        }
    if (FAILED(XAudio2Create(&d.xa, 0, XAUDIO2_DEFAULT_PROCESSOR))) return nullptr;
    if (FAILED(d.xa->CreateMasteringVoice(&d.master))) return nullptr;
    if (FAILED(d.xa->CreateSourceVoice(&d.voice, &d.fmt))) return nullptr;
    XAUDIO2_BUFFER buf{};
    buf.AudioBytes = static_cast<UINT32>(d.pcm.size());
    buf.pAudioData = d.pcm.data();
    buf.Flags = XAUDIO2_END_OF_STREAM;
    if (FAILED(d.voice->SubmitSourceBuffer(&buf))) return nullptr;
    d.voice->SetVolume(BASE);
    return s;
}

IntroSound::~IntroSound() = default;

void IntroSound::play() {
    if (d->voice) d->voice->Start();
}

void IntroSound::pause(bool p) {
    if (!d->voice) return;
    if (p) d->voice->Stop();
    else d->voice->Start();
}

void IntroSound::volume(float v) {
    if (d->voice) d->voice->SetVolume(BASE * (v < 0 ? 0 : v > 1 ? 1 : v));
}

bool IntroSound::done() const {
    if (!d->voice) return true;
    XAUDIO2_VOICE_STATE st{};
    d->voice->GetState(&st, XAUDIO2_VOICE_NOSAMPLESPLAYED);
    return st.BuffersQueued == 0;
}

}
