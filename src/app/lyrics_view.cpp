#include "app/lyrics_view.h"

#include <algorithm>
#include <cmath>

#include "core/app_info.h"
#include "core/text.h"
#include "core/timeutil.h"
#include "ui/controls.h"

namespace ly::app {

using namespace ui;

LyricsView::LyricsView(float height, std::function<void(double)> on_seek) : on_seek_(std::move(on_seek)) {
    fixed_h = height;
}

LyricsView::~LyricsView() { anim().cancel(akey_of("glide")); }

void LyricsView::kick() {
    if (gliding_) return;
    gliding_ = true;
    last_ = mono();
    anim().every_frame(akey_of("glide"), [this] { return glide(); });
}

bool LyricsView::glide() {
    double now = mono();
    float dt = static_cast<float>(std::clamp(now - last_, 0.0, 0.1));
    last_ = now;
    float d = target_ - off_;
    if (std::fabs(d) < 0.35f || !anim().enabled) {
        off_ = target_;
        gliding_ = false;
        invalidate();
        return false;
    }
    off_ += d * (1.0f - std::exp(-dt * 11.0f));
    invalidate();
    return true;
}

void LyricsView::set_lyrics(LyricsPtr data, const std::string& note) {
    if (data == data_ && note == note_) return;
    data_ = std::move(data);
    note_ = note;
    laid_w_ = -1;
    build();
    invalidate();
}

void LyricsView::layout(RectF r) {
    rect = r;
    if (r.w != laid_w_) build();
}

void LyricsView::build() {
    lines_.clear();
    cur_ = -2;
    hover_ = -1;
    laid_w_ = rect.w;
    if (rect.w < 10) return;
    if (!data_ || data_->texts.empty()) {
        off_ = target_ = 0;
        return;
    }
    float y = 0, gap = 9, left = 16;
    float w = std::max(20.0f, rect.w - left - 16);
    lines_.resize(data_->texts.size());
    for (size_t i = 0; i < data_->texts.size(); ++i) {
        std::string tx = trim(data_->texts[i]);
        if (tx.empty()) tx = NOTE;
        lines_[i].tl.set(tx, F().lyric_l, w, true);
        lines_[i].top = y;
        lines_[i].h = std::ceil(lines_[i].tl.size().h);
        y += lines_[i].h + gap;
    }
    target_ = center(-1);
    off_ = target_;
}

float LyricsView::center(int i) const {
    float H = rect.h;
    if (lines_.empty()) return 0;
    if (i < 0) return lines_[0].top - H * 0.4f;
    const Line& l = lines_[std::min<size_t>(static_cast<size_t>(i), lines_.size() - 1)];
    return l.top + l.h / 2 - H * 0.42f;
}

void LyricsView::update_pos(double t_ms) {
    if (!data_ || lines_.empty()) return;
    int i = static_cast<int>(std::upper_bound(data_->starts.begin(), data_->starts.end(), t_ms) - data_->starts.begin()) - 1;
    if (i != cur_) {
        cur_ = i;
        if (i >= 0 && i < static_cast<int>(lines_.size())) {
            glow_ = 0;
            animate("lyr_glow", 320, [this](double k) {
                glow_ = static_cast<float>(k);
                invalidate();
            });
        }
        invalidate();
    }
    if (mono() >= free_until_) {
        float t = center(i);
        if (t != target_) {
            target_ = t;
            kick();
        }
    }
}

bool LyricsView::step() {
    if (target_ != off_) kick();
    return gliding_;
}

bool LyricsView::on_wheel(float delta, const MouseEv&) {
    if (lines_.empty()) return false;
    float lo = center(-1), hi = lines_.back().top - rect.h * 0.4f;
    target_ = std::clamp(target_ - delta / 120 * 64, lo, std::max(lo, hi));
    free_until_ = mono() + FREE_S;
    kick();
    return true;
}

void LyricsView::recenter() {
    free_until_ = 0;
    target_ = center(cur_);
    kick();
}

int LyricsView::line_at(float y) const {
    float cy = y - rect.y + off_;
    for (size_t i = 0; i < lines_.size(); ++i)
        if (cy >= lines_[i].top && cy < lines_[i].top + lines_[i].h) return static_cast<int>(i);
    return -1;
}

void LyricsView::on_move(const MouseEv& e) {
    int h = line_at(e.y);
    if (h != hover_) hover_ = h;
}

void LyricsView::on_leave() { hover_ = -1; }

void LyricsView::on_up(const MouseEv& e, bool inside) {
    if (!inside || e.button || !data_) return;
    int i = line_at(e.y);
    if (i >= 0 && i < static_cast<int>(data_->starts.size())) {
        free_until_ = 0;
        on_seek_(data_->starts[i]);
    }
}

void LyricsView::paint(Canvas& c) {
    const Theme& t = T();
    if (lines_.empty()) {
        if (note_.rfind("Loading", 0) == 0) {
            static const float ws[] = {0.62f, 0.48f, 0.7f, 0.55f, 0.4f, 0.66f};
            float lh = 34, top = rect.y + std::max(10.0f, (rect.h - 6 * lh) / 2);
            bool more = paint_shimmer(c, rect, [&](Color col) {
                for (int i = 0; i < 6; ++i)
                    c.fill_rrect({rect.x + 16, top + i * lh, (rect.w - 32) * ws[i], i == 2 ? 18.0f : 14.0f}, 3, col);
            });
            if (more && !shimmer_) {
                shimmer_ = true;
                loop("lyrskel", [this] {
                    if (!note_.starts_with("Loading") || !lines_.empty()) {
                        shimmer_ = false;
                        return false;
                    }
                    if (worth_a_frame()) invalidate();
                    return true;
                });
            }
            return;
        }
        c.text(note_, F().body, rect.inset(20, 0, 20, 0), t.muted, HAlign::Center, VAlign::Middle, true);
        return;
    }
    c.push_clip(rect);
    float base = rect.y - off_;
    for (size_t j = 0; j < lines_.size(); ++j) {
        const Line& l = lines_[j];
        float y = base + l.top;
        if (y + l.h < rect.y || y > rect.b()) continue;
        Color col = static_cast<int>(j) > cur_ ? t.muted : t.faint;
        if (static_cast<int>(j) == cur_) col = mix(t.muted, t.text, glow_);
        c.layout(l.tl, rect.x + 16, y, col);
    }
    if (cur_ >= 0 && cur_ < static_cast<int>(lines_.size())) {
        const Line& l = lines_[cur_];
        float y = base + l.top;
        c.fill_rect({rect.x, y + 3, 3, l.h - 6}, marker_color ? marker_color() : t.accent);
    }
    c.pop_clip();
}

}
