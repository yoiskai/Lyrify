#include "media/smtc.h"

#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <stdexcept>
#include <vector>

#include "core/sync.h"
#include "core/text.h"

namespace ly {

using namespace winrt;
using namespace winrt::Windows::Media::Control;
using namespace winrt::Windows::Storage::Streams;

struct ThumbRef {
    IRandomAccessStreamReference ref{nullptr};
};

struct Smtc::Impl {
    GlobalSystemMediaTransportControlsSessionManager mgr{nullptr};

    GlobalSystemMediaTransportControlsSession spotify() {
        if (!mgr)
            mgr = GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
        for (auto const& s : mgr.GetSessions()) {
            if (contains(lower(narrow(s.SourceAppUserModelId())), "spotify")) return s;
        }
        return nullptr;
    }
};

Smtc::Smtc() : impl_(std::make_unique<Impl>()) {
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
    } catch (...) {
    }
}

Smtc::~Smtc() = default;

static double secs(winrt::Windows::Foundation::TimeSpan t) { return std::chrono::duration<double>(t).count(); }

static bool fake_play(Snap& out) {
    static const std::vector<std::string> spec = [] {
        const char* e = std::getenv("YOIZENTRA_FAKE_PLAY");
        return e ? split(e, "|") : std::vector<std::string>{};
    }();
    if (spec.size() < 3) return false;
    static const auto t0 = std::chrono::steady_clock::now();
    out.artist = spec[0];
    out.title = spec[1];
    out.dur = std::max(1.0, std::atof(spec[2].c_str()));
    double from = spec.size() > 3 ? std::atof(spec[3].c_str()) : 0.0;
    out.pos = std::fmod(from + std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(), out.dur);
    out.playing = true;
    return true;
}

std::optional<Snap> Smtc::snapshot() {
    if (Snap fake; fake_play(fake)) return fake;
    try {
        auto s = impl_->spotify();
        if (!s) return std::nullopt;
        auto props = s.TryGetMediaPropertiesAsync().get();
        auto info = s.GetPlaybackInfo();
        auto tl = s.GetTimelineProperties();
        Snap out;
        out.playing = info.PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
        out.pos = secs(tl.Position());
        out.dur = std::max(0.0, secs(tl.EndTime() - tl.StartTime()));
        if (out.playing) {
            auto last = tl.LastUpdatedTime();
            auto now = winrt::clock::now();
            out.pos += std::max(0.0, std::chrono::duration<double>(now - last).count());
        }
        if (out.dur > 0) out.pos = std::min(out.pos, out.dur);
        out.title = narrow(props.Title());
        out.artist = narrow(props.Artist());
        out.album = narrow(props.AlbumTitle());
        if (auto th = props.Thumbnail()) {
            out.thumb = std::make_shared<ThumbRef>();
            out.thumb->ref = th;
        }
        return out;
    } catch (const winrt::hresult_error& e) {
        impl_->mgr = nullptr;
        throw std::runtime_error(narrow(e.message()));
    }
}

std::string Smtc::read_thumb(const Snap& snap) {
    if (!snap.thumb || !snap.thumb->ref) return {};
    try {
        auto stream = snap.thumb->ref.OpenReadAsync().get();
        uint64_t size = stream.Size();
        if (!size || size > 10'000'000) return {};
        DataReader reader(stream.GetInputStreamAt(0));
        reader.LoadAsync(static_cast<uint32_t>(size)).get();
        std::vector<uint8_t> buf(static_cast<size_t>(size));
        reader.ReadBytes(buf);
        return std::string(buf.begin(), buf.end());
    } catch (...) {
        return {};
    }
}

bool Smtc::control(const std::string& action, double arg) {
    try {
        auto s = impl_->spotify();
        if (!s) return false;
        if (action == "toggle") return s.TryTogglePlayPauseAsync().get();
        if (action == "play") return s.TryPlayAsync().get();
        if (action == "pause") return s.TryPauseAsync().get();
        if (action == "next") return s.TrySkipNextAsync().get();
        if (action == "prev") return s.TrySkipPreviousAsync().get();
        if (action == "seek")
            return s.TryChangePlaybackPositionAsync(static_cast<int64_t>(std::max(0.0, arg) * 10'000'000)).get();
    } catch (...) {
        impl_->mgr = nullptr;
    }
    return false;
}

MediaThread::MediaThread(Done done) : done_(std::move(done)) {
    th_ = std::thread([this] {
        name_thread("media keys");
        Smtc smtc;
        while (true) {
            Cmd c = q_.get();
            bool ok = false;
            try {
                ok = smtc.control(c.action, c.arg);
            } catch (...) {
                ok = false;
            }
            if (done_) done_(c.action, ok);
        }
    });
    th_.detach();
}

}
