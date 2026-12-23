#include "core/system/retrace_clock.h"

namespace protocoss::system {

void RetraceClock::Advance(std::uint64_t retraces) {
    if (retraces == 0) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        retraces_ += retraces;
    }
    cv_.notify_all();
}

void RetraceClock::RequestQuit() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        quit_ = true;
    }
    cv_.notify_all();
}

void RetraceClock::WaitRetrace() {
    if (presenter_) {
        presenter_();
    }
    {
        std::unique_lock<std::mutex> lock(mutex_);
        if (quit_) {
            throw QuitRequested();
        }
        if (auto_advance_) {
            ++retraces_;
        } else {
            const std::uint64_t seen = retraces_;
            cv_.wait(lock, [&] { return quit_ || retraces_ > seen; });
            if (quit_) {
                throw QuitRequested();
            }
        }
    }
    const std::uint32_t now = BiosTicks();
    while (ticks_seen_ != now) {
        ++ticks_seen_;
        if (tick_hook_) {
            tick_hook_();
        }
    }
}

void RetraceClock::DelayTicks(int ticks) {
    const std::uint32_t start = BiosTicks();
    while (static_cast<std::int32_t>(BiosTicks() - start) < ticks) {
        WaitRetrace();
    }
}

std::uint64_t RetraceClock::Retraces() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return retraces_;
}

std::uint32_t RetraceClock::BiosTicks() const {
    return static_cast<std::uint32_t>(static_cast<double>(Retraces()) * kBiosTickHz / kVgaRefreshHz);
}

bool RetraceClock::QuitPending() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return quit_;
}

}  // namespace protocoss::system
