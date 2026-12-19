#pragma once
#include <functional>
#include <string>
#include <vector>

#include "lyrics/lrc.h"
#include "ui/widget.h"

namespace ly::app {

class LyricsView : public ui::Widget {
public:
    static constexpr double FREE_S = 4.0;
    LyricsView(float height, std::function<void(double)> on_seek);

    void set_lyrics(LyricsPtr data, const std::string& note);
    void update_pos(double t_ms);
    ~LyricsView() override;
    bool step();
    void recenter();
    std::function<Color()> marker_color;

    void layout(ui::RectF r) override;
    void paint(ui::Canvas& c) override;
    bool wants_mouse() const override { return true; }
    ui::Cursor cursor() const override { return hover_ >= 0 ? ui::Cursor::Hand : ui::Cursor::Arrow; }
    void on_move(const ui::MouseEv& e) override;
    void on_leave() override;
    void on_up(const ui::MouseEv& e, bool inside) override;
    bool on_wheel(float delta, const ui::MouseEv&) override;

private:
    struct Line {
        gfx::TextLayout tl;
        float top = 0, h = 0;
    };
    std::function<void(double)> on_seek_;
    bool shimmer_ = false;
    LyricsPtr data_;
    std::string note_;
    std::vector<Line> lines_;
    int cur_ = -2;
    float off_ = 0, target_ = 0;
    bool gliding_ = false;
    double last_ = 0;
    void kick();
    bool glide();
    double free_until_ = 0;
    float laid_w_ = -1;
    float glow_ = 1;
    int hover_ = -1;
    void build();
    float center(int i) const;
    int line_at(float y) const;
};

}
