#pragma once
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>

namespace ly::ui {

class Sub {
public:
    Sub() = default;
    Sub(std::function<void()> undo) : undo_(std::move(undo)) {}
    Sub(Sub&& o) noexcept : undo_(std::move(o.undo_)) { o.undo_ = nullptr; }
    Sub& operator=(Sub&& o) noexcept {
        if (this != &o) {
            reset();
            undo_ = std::move(o.undo_);
            o.undo_ = nullptr;
        }
        return *this;
    }
    Sub(const Sub&) = delete;
    Sub& operator=(const Sub&) = delete;
    ~Sub() { reset(); }
    void reset() {
        if (undo_) {
            auto u = std::move(undo_);
            undo_ = nullptr;
            u();
        }
    }

private:
    std::function<void()> undo_;
};

template <class T>
class Var {
public:
    Var() = default;
    explicit Var(T v) : v_(std::move(v)) {}
    Var(const Var&) = delete;
    Var& operator=(const Var&) = delete;

    const T& get() const { return v_; }
    void set(T v) {
        v_ = std::move(v);
        auto copy = *list_;
        for (auto& [id, fn] : copy)
            if (list_->count(id)) fn();
    }
    void set_quiet(T v) { v_ = std::move(v); }

    [[nodiscard]] Sub watch(std::function<void()> fn) {
        int id = ++next_;
        (*list_)[id] = std::move(fn);
        std::weak_ptr<List> w = list_;
        return Sub([w, id] {
            if (auto l = w.lock()) l->erase(id);
        });
    }
    void watch_forever(std::function<void()> fn) { (*list_)[++next_] = std::move(fn); }

private:
    using List = std::map<int, std::function<void()>>;
    T v_{};
    std::shared_ptr<List> list_ = std::make_shared<List>();
    int next_ = 0;
};

using BoolVar = Var<bool>;
using StrVar = Var<std::string>;

}
