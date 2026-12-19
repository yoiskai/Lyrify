#pragma once
#include <functional>
#include <string>
#include <unordered_map>

namespace ly::ui {

class Anim {
public:
    using Fn = std::function<void(double)>;
    using Done = std::function<void()>;
    using Ease = double (*)(double);

    void run(const std::string& key, int ms, Fn fn, Done done = nullptr, Ease ease = nullptr);
    void cancel(const std::string& key);
    bool running(const std::string& key) const { return jobs_.count(key) != 0; }

    void every_frame(const std::string& key, std::function<bool()> fn);

    bool enabled = true;

    void tick();

private:
    struct Job {
        double start;
        int ms;
        Fn fn;
        Done done;
        Ease ease;
        int serial;
    };
    std::unordered_map<std::string, Job> jobs_;
    std::unordered_map<std::string, std::function<bool()>> frames_;
    int serial_ = 0;
    bool running_ = false;
    void ensure_running();
};

Anim& anim();
std::string akey(const char* kind, const void* who);

}
