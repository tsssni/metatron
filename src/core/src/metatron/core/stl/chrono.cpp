#include <metatron/core/stl/chrono.hpp>
#include <metatron/core/stl/print.hpp>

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

}
