#include "app/wrapped_parts.h"
#include "app/wrapped_ui.h"
#include "core/paths.h"
#include "core/text.h"
#include "discord/api.h"
#include "platform/win.h"

namespace ly::app {

namespace {

fs::path save_root() { return downloads_folder(L" Discord"); }

std::string safe_file(const std::string& s) {
    std::string o;
    for (char c : s) o += (c == '\\' || c == '/' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' ||
                           c == '>' || c == '|' || static_cast<unsigned char>(c) < 32)
                              ? '_'
                              : c;
    return o.empty() ? "user" : o;
}

bool all_digits(const std::string& s) {
    if (s.size() < 15 || s.size() > 21) return false;
    for (char c : s)
        if (c < '0' || c > '9') return false;
    return true;
}

}

void WrappedUi::page_save(Box* p) {
    app.header(p, "wr_save", "Save profile", "Their profile picture and banner, saved as files. GIFs stay animated.");
    Card* q = p->add<Card>();
    app.eyebrow(q, "Whose profile");
    Box* qr = ui::row(q, 10);
    qr->margin.t = 10;
    auto* fld = qr->add<Field>(&app.v_dc_save);
    fld->placeholder = "User ID";
    fld->flex = 1;
    fld->fixed_w = -1;
    fld->on_enter_key = [this] { save_profile(app.v_dc_save.get()); };
    qr->add<Button>("Save", [this] { save_profile(app.v_dc_save.get()); }, Button::Primary, "\xEE\xA2\x96", 38);
    app.label(q, "Right-click someone in Discord and pick Copy User ID (Developer Mode must be on).", F().small,
              Ink(&Theme::faint), true)
        ->margin.t = 8;
    d->save_box = col(p);
    fill_save();
}

void WrappedUi::fill_save() {
    Box* b = d->save_box;
    if (!b) return;
    b->clear();
    if (d->save_busy) {
        Card* c = b->add<Card>();
        c->margin.t = 14;
        app.label(c, "Getting their profile\xE2\x80\xA6", F().body, Ink(&Theme::muted));
    } else if (!d->save_err.empty()) {
        Card* c = b->add<Card>();
        c->margin.t = 14;
        app.label(c, d->save_err, F().body, Ink(&Theme::muted), true);
    } else if (!d->save_files.empty() || !d->save_name.empty()) {
        Card* c = b->add<Card>(0);
        c->margin.t = 14;
        auto av = d->save_av, bn = d->save_bn;
        Color bc = d->save_color.empty() ? T().card2 : Color::hex(d->save_color.c_str());
        auto* pv = c->add<Painter>(0, 230, [av, bn, bc](Canvas& cv, RectF r) {
            RectF ban{r.x, r.y, r.w, 150};
            cv.push_clip(ban);
            if (bn && bn->w() > 0) {
                float h = r.w * bn->h() / static_cast<float>(bn->w());
                cv.image(*bn, {r.x, r.y + (150 - h) / 2, r.w, h});
            } else {
                cv.fill_rect(ban, bc);
            }
            cv.pop_clip();
            RectF ring{r.x + 24, r.y + 96, 112, 112};
            cv.fill_rrect(ring, 56, T().card);
            RectF pic = ring.inset(6, 6, 6, 6);
            if (av) cv.image(*av, pic, 1.0f, 50);
            else cv.fill_rrect(pic, 50, T().card2);
        });
        pv->fixed_w = -1;
        Box* in = col(c);
        in->pad = Pad(20, 0, 20, 20);
        app.label(in, d->save_name, F().h2);
        if (d->save_files.empty())
            app.label(in, "Nothing to save.", F().small, Ink(&Theme::muted))->margin.t = 4;
        for (auto& [what, path] : d->save_files) {
            Box* r = ui::row(in, 10);
            r->cross = Align::Center;
            r->margin.t = 10;
            Box* t = col(r);
            t->flex = 1;
            app.label(t, what, F().bodyb);
            app.label(t, path, F().small, Ink(&Theme::muted), true);
            std::wstring wp = widen(path);
            r->add<Button>("Open", [wp] { platform::open_url(wp); }, Button::Secondary, nullptr, 32);
        }
        if (!d->save_dir.empty()) {
            std::wstring dir = widen(d->save_dir);
            auto* ob = in->add<Button>("Open folder", [dir] { platform::open_folder(dir); }, Button::Ghost,
                                       glyph::FOLDER, 32);
            ob->margin.t = 14;
        }
    }
    app.relayout();
}

void WrappedUi::save_profile(std::string uid) {
    uid = trim(uid);
    if (d->save_busy) return;
    if (!all_digits(uid)) {
        d->save_err = "That doesn't look like a user ID. It's a long number, like 80351110224678912.";
        d->save_files.clear();
        d->save_name.clear();
        fill_save();
        return;
    }
    d->save_busy = true;
    d->save_err.clear();
    fill_save();
    std::string tok = token();
    App* a = &app;
    app.bg([this, a, tok, uid] {
        struct Out {
            std::string err, name, dir, color;
            std::vector<std::pair<std::string, std::string>> files;
            std::string av_bytes, bn_bytes;
        };
        auto out = std::make_shared<Out>();
        try {
            Json user, prof;
            try {
                prof = discord_api(tok, "/users/" + uid + "/profile");
                user = prof["user"];
            } catch (const AuthError&) {
                throw;
            } catch (...) {
            }
            if (user["id"].str().empty()) user = discord_api(tok, "/users/" + uid);
            if (user["id"].str().empty()) throw std::runtime_error("Discord doesn't know that ID.");
            std::string uname = user["username"].str();
            std::string gname = user["global_name"].str();
            out->name = gname.empty() ? uname : gname + "  (@" + uname + ")";
            std::string bcol = user["banner_color"].str();
            if (bcol.empty() && prof["user_profile"]["accent_color"].is_int()) {
                char hx[8];
                std::snprintf(hx, sizeof hx, "#%06llx",
                              static_cast<unsigned long long>(prof["user_profile"]["accent_color"].as_int()));
                bcol = hx;
            }
            out->color = bcol;
            fs::path dir = save_root() / widen(safe_file(uname.empty() ? uid : uname));
            std::error_code ec;
            fs::create_directories(dir, ec);
            out->dir = narrow(dir.wstring());
            auto grab = [&](const char* kind, const char* folder, const std::string& hash, std::string& keep) {
                if (hash.empty()) return;
                bool anim = hash.rfind("a_", 0) == 0;
                std::string ext = anim ? "gif" : "png";
                std::string url = std::string("https://cdn.discordapp.com/") + folder + "/" + uid + "/" + hash + "." +
                                  ext + "?size=4096";
                std::string bytes = fetch_cdn(url);
                if (bytes.empty()) bytes = fetch_cdn(url.substr(0, url.find('?')));
                if (bytes.empty()) return;
                fs::path f = dir / widen(std::string(kind) + "_" + hash + "." + ext);
                if (write_file(f, bytes)) {
                    out->files.emplace_back(std::string(kind == std::string("avatar") ? "Profile picture" : "Banner") +
                                                (anim ? " (GIF)" : " (PNG)"),
                                            narrow(f.wstring()));
                    keep = std::move(bytes);
                }
            };
            grab("avatar", "avatars", user["avatar"].str(), out->av_bytes);
            std::string banner = user["banner"].str();
            if (banner.empty()) banner = prof["user_profile"]["banner"].str();
            grab("banner", "banners", banner, out->bn_bytes);
            if (user["avatar"].str().empty()) {
                uint64_t n = std::strtoull(uid.c_str(), nullptr, 10);
                out->av_bytes = fetch_cdn("https://cdn.discordapp.com/embed/avatars/" + std::to_string((n >> 22) % 6) + ".png");
            }
        } catch (const AuthError&) {
            out->err = "Discord didn't accept your sign-in. Log in again (click Yoizentra, top left).";
        } catch (const std::exception& e) {
            out->err = e.what();
        }
        a->post([this, out] {
            d->save_busy = false;
            d->save_err = out->err;
            d->save_name = out->name;
            d->save_dir = out->dir;
            d->save_color = out->color;
            d->save_files = out->files;
            d->save_av = out->av_bytes.empty() ? nullptr : gfx::Image::decode(out->av_bytes, 256);
            d->save_bn = out->bn_bytes.empty() ? nullptr : gfx::Image::decode(out->bn_bytes, 1200);
            fill_save();
            if (out->err.empty() && !out->files.empty())
                app.toast("Saved " + std::to_string(out->files.size()) +
                              (out->files.size() == 1 ? " file" : " files") + " to Downloads\\Yoizentra Discord.",
                          glyph::CHECK);
        });
    });
}

}
