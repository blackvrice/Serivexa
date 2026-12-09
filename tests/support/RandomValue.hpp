#pragma once
// 테스트 전용: 결정적 난수 Value 생성기 (시드가 같으면 같은 문서). 속성 테스트 · 상호 운용 · 퍼저가 함께 쓴다.

#include <serivexa/datamodel/Value.hpp>

#include <bit>
#include <string>

namespace serivexa::test {

// SplitMix64 — 플랫폼과 표준 라이브러리 구현에 무관한 결정적 난수
class Rng {
public:
    explicit Rng(u64 seed) noexcept : m_state(seed) {}
    u64 next() noexcept {
        u64 z = (m_state += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    u64 below(u64 n) noexcept { return n == 0 ? 0 : next() % n; }
    bool chance(u64 percent) noexcept { return below(100) < percent; }

private:
    u64 m_state;
};

struct RandomValueOptions {
    usize maxDepth = 5;
    usize maxWidth = 6;
    bool binary = true;    // Binary 값 포함 (JSON 에는 없다)
    bool nonFinite = false; // NaN · Inf 포함
};

inline f64 randomDouble(Rng& rng, bool nonFinite) {
    switch (rng.below(6)) {
    case 0:
        return static_cast<f64>(static_cast<i64>(rng.below(2000)) - 1000) / 8.0;
    case 1:
        return static_cast<f64>(rng.next() >> 11) * 0x1.0p-53;
    case 2:
        return static_cast<f64>(static_cast<f32>(static_cast<f64>(rng.next() >> 40) / 1000.0));
    default: {
        const f64 v = std::bit_cast<f64>(rng.next());
        if (!nonFinite && (v != v || v - v != 0.0)) {
            return 0.5;
        }
        return v;
    }
    }
}

inline std::string randomString(Rng& rng) {
    static constexpr const char* kPieces[] = {"a", "Z", "0", " ", "\"", "\\", "/", "\n", "\t", "\x01", "\x7f",
                                              "\xc3\xa9", "\xed\x95\x9c", "\xf0\x9f\x98\x80", "~", "key"};
    std::string s;
    const u64 n = rng.below(8);
    for (u64 i = 0; i < n; ++i) {
        s += kPieces[rng.below(std::size(kPieces))];
    }
    return s;
}

inline Value randomValue(Rng& rng, const RandomValueOptions& o = {}, usize depth = 0) {
    const u64 kinds = depth >= o.maxDepth ? 6 : 8;
    switch (rng.below(kinds)) {
    case 0:
        return Value();
    case 1:
        return Value(rng.chance(50));
    case 2: {
        const u64 r = rng.next();
        switch (rng.below(3)) {
        case 0:
            return Value(static_cast<i64>(r % 2001) - 1000);
        case 1:
            return Value(static_cast<i64>(r));
        default:
            return Value(r);
        }
    }
    case 3:
        return Value(randomDouble(rng, o.nonFinite));
    case 4:
        return Value(randomString(rng));
    case 5: {
        if (!o.binary) {
            return Value(randomString(rng));
        }
        Bytes b(rng.below(6));
        for (u8& x : b) {
            x = static_cast<u8>(rng.next());
        }
        return Value::binary(std::move(b));
    }
    case 6: {
        Array a;
        const u64 n = rng.below(o.maxWidth);
        for (u64 i = 0; i < n; ++i) {
            a.push_back(randomValue(rng, o, depth + 1));
        }
        return Value(std::move(a));
    }
    default: {
        Object obj;
        const u64 n = rng.below(o.maxWidth);
        for (u64 i = 0; i < n; ++i) {
            std::string key = randomString(rng) + std::to_string(i); // 유일한 키
            obj.appendUnchecked(std::move(key), randomValue(rng, o, depth + 1));
        }
        return Value(std::move(obj));
    }
    }
}

} // namespace serivexa::test
