#pragma once

namespace mttr::core {

auto constexpr gcd(usize a, usize b) noexcept -> usize {
    if (b == 0) return a;
    return gcd(b, a % b);
}

auto constexpr extended_gcd(i64 a, i64 b) noexcept -> std::tuple<i64, i64, i64> {
    if (b == 0) return {a, 1uz, 0uz};
    auto [gcd, x, y] = extended_gcd(b, a % b);
    // b * x + (a % b) * y = gcd
    // b * x + (a - a / b * b) * y = gcd
    // a * y + b * (x - a / b * y) = gcd
    return {gcd, y, x - (a / b) * y};
}

auto constexpr multiplicative_inverse(usize a, usize b) noexcept -> usize {
    auto [g, x, y] = extended_gcd(i64(a), i64(b));
    return usize(pmod(x, i64(b)));
}

template<usize n>
auto constexpr chinese_remainder_theorem(vector<usize, n> const& a, vector<usize, n> const& b) noexcept -> usize {
    // M = prod(b)
    // m_i = M / b_i
    // c_i = m_i * m_i^(-1)
    // x = sum(a_i * c_i)

    // i != j, m_j ≡ 0 (mod b_i)
    // c_i ≡ 1 (mod b_i)
    // x ≡ sum(a_i * c_i) (mod b_i)
    //   ≡ a_i * c_i (mod b_i)
    //   ≡ a_i (mod b_i)

    auto M = prod(b);
    auto x = 0uz;
    for (auto i = 0uz; i < n; ++i) {
        auto m = M / b[i];
        auto c = m * multiplicative_inverse(m, b[i]);
        x += a[i] * c;
    }
    return x % M;
}

}
