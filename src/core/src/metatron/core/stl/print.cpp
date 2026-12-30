#include <metatron/core/stl/print.hpp>
#include <sys/ioctl.h>
#include <unistd.h>
#include <cstdio>
#include <string>

namespace mttr::core {

progress::progress(usize total) noexcept
: total(total) {}

auto progress::operator+(usize size) noexcept -> void {
    if (total == 0) return;
    auto count = atomic_count.fetch_add(size) + size;
    auto percent = usize(100.f * count / total);

    auto last = atomic_percent.load();
    if (percent > last && atomic_percent.compare_exchange_weak(last, percent)) {
        auto [ms, s, mi] = timer.ts<usize, milliseconds, seconds, minutes>();
        auto total_s = ms * 100 / percent / 1000;
        std::print("\rprogress: {}% time: [{:02d}:{:02d}/{:02d}:{:02d}]", percent, mi, s % 60, total_s / 60, total_s % 60);
        std::fflush(stdout);
    }
}

auto progress::operator++() noexcept -> void { *this + 1; }
auto progress::operator~() noexcept -> void { std::println(); }

tty::tty(usize total) noexcept
: total(total), interactive(isatty(STDOUT_FILENO) != 0) {}

tty::~tty() noexcept {
    finish();
}

auto tty::update(std::string_view text) noexcept -> void {
    auto lock = std::scoped_lock{mu};
    auto line = total > 0 ? std::format("[{}/{}] {}", ++done, total, text) : std::string{text};
    if (interactive) {
        auto ws = winsize{};
        auto cols = ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 ? usize(ws.ws_col) : 0uz;
        if (cols > 4 && line.size() >= cols) line = line.substr(0, cols - 4) + "...";
        std::print("\r\x1b[2K{}", line);
        active = true;
    } else {
        std::println("{}", line);
    }
    std::fflush(stdout);
}

auto tty::finish() noexcept -> void {
    auto lock = std::scoped_lock{mu};
    if (!active) return;
    std::println("");
    std::fflush(stdout);
    active = false;
}

}
