#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "gfx/color.h"
#include "gfx/d2d.h"

namespace ly::gfx {

class Image {
public:
    using Ptr = std::shared_ptr<Image>;

    static Ptr decode(std::string_view bytes, int max_side = 0);
    static Ptr load_file(const std::wstring& path);
    static Ptr from_pixels(int w, int h, std::vector<uint32_t> pbgra);
    static Ptr from_resource(const wchar_t* name, int size);

    int w() const { return w_; }
    int h() const { return h_; }
    const std::vector<uint32_t>& pixels() const { return px_; }

    Ptr resized(int w, int h) const;
    Ptr square() const;
    Ptr inverted_rgb() const;
    std::optional<Color> vibrant() const;
    std::string png() const;
    bool save_png(const std::wstring& path) const;

    ID2D1Bitmap* device_bitmap(ID2D1RenderTarget* rt, int gen) const;

private:
    int w_ = 0, h_ = 0;
    std::vector<uint32_t> px_;
    mutable ComPtr<ID2D1Bitmap> dev_[2];
    mutable int dev_gen_[2] = {-1, -1};
    mutable int dev_next_ = 0;
};

Image::Ptr render_offscreen(int w, int h, float dpi_scale, const std::function<void(Canvas&)>& paint);

}
