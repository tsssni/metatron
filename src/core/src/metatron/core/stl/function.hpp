#pragma once
#include <metatron/core/infra/type.hpp>
#include <metatron/core/stl/concept.hpp>
#include <array>
#include <functional>
#include <memory>
#include <type_traits>

namespace mttr::core {

using erasure = std::unique_ptr<void, auto (*)(void*)->void>;

template<typename T, typename... Args>
auto make_erasure(Args&&... args) noexcept -> erasure {
    return erasure{
        std::make_unique<T>(std::forward<Args>(args)...).release(),
        +[](void* p) { std::default_delete<T>{}((T*)p); },
    };
}

template<typename Signature>
struct function;

template<typename R, typename... Args>
struct function<R(Args...) noexcept> final {
    function() noexcept = default;
    ~function() noexcept;

    template<typename E, typename F = std::decay_t<E>>
    function(E&& f) noexcept requires(std::same_as<F, std::decay_t<E>> && !std::same_as<F, function> && std::is_nothrow_invocable_r_v<R, F&, Args...>);
    auto operator()(Args... args) const noexcept -> R;
    explicit operator bool() const noexcept;

    function(function&& rhs) noexcept;
    function(function const&) = delete;
    auto operator=(function const&) -> function& = delete;
    auto operator=(function&& rhs) noexcept -> function&;

private:
    auto static constexpr sbo_align = alignof(uptr);
    auto static constexpr sbo_size = 24uz;
    template<typename F>
    auto static constexpr local = sizeof(F) <= sbo_size && alignof(F) <= sbo_align;

    template<typename F>
    auto call(this function const& self, Args... args) noexcept -> R;
    template<typename F>
    auto move(this function& self, function& dst) noexcept -> void;
    template<typename F>
    auto destroy(this function& self) noexcept -> void;

    struct dispatch final {
        auto (*caller)(function const& self, Args... args) -> R = nullptr;
        auto (*mover)(function& self, function& dst) -> void = nullptr;
        auto (*destroyer)(function& self) -> void = nullptr;
        bool heaped = false;

        template<typename F>
        consteval dispatch(std::type_identity<F>) noexcept;
    };

    union storage {
        alignas(sbo_align) std::array<std::byte, sbo_size> local;
        erasure heap;

        storage() noexcept : local{} {}
        ~storage() noexcept {}
    };

    template<typename F>
    static constexpr dispatch vtable{std::type_identity<F>{}};
    mutable storage buffer;
    dispatch const* table = nullptr;
};

template<typename R, typename... Args>
function<R(Args...) noexcept>::~function() noexcept {
    if (!table) return;
    if (table->heaped) std::destroy_at(&buffer.heap);
    else if (table->destroyer) table->destroyer(*this);
}

template<typename R, typename... Args>
template<typename E, typename F>
function<R(Args...) noexcept>::function(E&& f) noexcept requires(std::same_as<F, std::decay_t<E>> && !std::same_as<F, function> && std::is_nothrow_invocable_r_v<R, F&, Args...>) {
    if constexpr (local<F>) {
        std::construct_at((F*)buffer.local.data(), std::forward<E>(f));
    } else {
        std::construct_at(&buffer.heap, make_erasure<F>(std::forward<E>(f)));
    }
    table = &vtable<F>;
}

template<typename R, typename... Args>
auto function<R(Args...) noexcept>::operator()(Args... args) const noexcept -> R { return table->caller(*this, std::forward<Args>(args)...); }
template<typename R, typename... Args>
function<R(Args...) noexcept>::operator bool() const noexcept { return table; }
template<typename R, typename... Args>
function<R(Args...) noexcept>::function(function&& rhs) noexcept { *this = std::move(rhs); }

template<typename R, typename... Args>
auto function<R(Args...) noexcept>::operator=(function&& rhs) noexcept -> function& {
    if (this == &rhs) return *this;
    if (table) {
        if (table->heaped) std::destroy_at(&buffer.heap);
        else if (table->destroyer) table->destroyer(*this);
    }
    if (rhs.table) {
        if (rhs.table->heaped) {
            std::construct_at(&buffer.heap, std::move(rhs.buffer.heap));
            std::destroy_at(&rhs.buffer.heap);
        } else if (rhs.table->mover) {
            std::construct_at(&buffer.local);
            rhs.table->mover(rhs, *this);
        } else {
            std::construct_at(&buffer.local, rhs.buffer.local);
        }
    }
    table = rhs.table;
    rhs.table = nullptr;
    return *this;
}

template<typename R, typename... Args>
template<typename F>
auto function<R(Args...) noexcept>::call(this function const& self, Args... args) noexcept -> R {
    if constexpr (local<F>) return std::invoke(*(F*)self.buffer.local.data(), std::forward<Args>(args)...);
    else return std::invoke(*(F*)self.buffer.heap.get(), std::forward<Args>(args)...);
}

template<typename R, typename... Args>
template<typename F>
auto function<R(Args...) noexcept>::move(this function& self, function& dst) noexcept -> void {
    std::construct_at((F*)dst.buffer.local.data(), std::move(*(F*)self.buffer.local.data()));
    std::destroy_at((F*)self.buffer.local.data());
}

template<typename R, typename... Args>
template<typename F>
auto function<R(Args...) noexcept>::destroy(this function& self) noexcept -> void {
    std::destroy_at((F*)self.buffer.local.data());
}

template<typename R, typename... Args>
template<typename F>
consteval function<R(Args...) noexcept>::dispatch::dispatch(std::type_identity<F>) noexcept {
    caller = &function::call<F>;
    heaped = !local<F>;
    if constexpr (local<F> && !(std::is_trivially_move_constructible_v<F> && std::is_trivially_destructible_v<F>))
        mover = &function::move<F>;
    if constexpr (local<F> && !std::is_trivially_destructible_v<F>)
        destroyer = &function::destroy<F>;
}

}
