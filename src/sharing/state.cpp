#include "sharing/state.h"

namespace ly {

void put_art(SharedState& st, std::shared_ptr<const std::string> data) {
    std::lock_guard lk(st.m);
    bool same = (!data && !st.art) || (data && st.art && *data == *st.art);
    if (same) return;
    st.art = std::move(data);
    ++st.art_ver;
}

static bool same_lyrics(const LyricsPtr& a, const LyricsPtr& b) {
    if (a == b) return true;
    if (!a || !b) return false;
    return *a == *b;
}

void put_lyrics(SharedState& st, std::optional<TrackKey> key, LyricsPtr value, const std::string& src,
                const std::string& note) {
    if (st.lyr_key == key && same_lyrics(st.lyr, value) && st.lyr_note == note) return;
    st.lyr_key = std::move(key);
    st.lyr_src = value ? src : "";
    st.lyr = std::move(value);
    st.lyr_note = note;
}

}
