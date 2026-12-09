#pragma once
// 고정 폭 정수 · ZigZag · varint 크기 (Binary 모듈). 플랫폼 엔디안과 무관하게 바이트 순서를 명시한다.
//
// Axiontela ByteWriter/ByteReader 는 리틀 엔디안만 쓴다 (★ 동결 — Genesyra 와이어). 빅 엔디안 고정 폭은 여기서 제공한다.
// [Axiontela 개선 요구] ByteWriter/ByteReader 의 빅 엔디안 고정 폭 · zigzag 단독 함수 — docs/DEPENDENCIES.md 4장.
//
//   u8 buf[4]; serivexa::binary::storeBE<u32>(buf, 0x01020304);   // 01 02 03 04
//   u32 v = serivexa::binary::loadLE<u32>(buf);                    // 0x04030201

#include <concepts>
#include <type_traits>

#include <serivexa/base/Options.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE::binary {

template <std::unsigned_integral T>
constexpr void storeLE(u8* out, T v) noexcept {
    for (usize i = 0; i < sizeof(T); ++i) {
        out[i] = static_cast<u8>(v >> (8 * i));
    }
}
template <std::unsigned_integral T>
constexpr void storeBE(u8* out, T v) noexcept {
    for (usize i = 0; i < sizeof(T); ++i) {
        out[i] = static_cast<u8>(v >> (8 * (sizeof(T) - 1 - i)));
    }
}
template <std::unsigned_integral T>
[[nodiscard]] constexpr T loadLE(const u8* in) noexcept {
    T v = 0;
    for (usize i = 0; i < sizeof(T); ++i) {
        v = static_cast<T>(v | (static_cast<T>(in[i]) << (8 * i)));
    }
    return v;
}
template <std::unsigned_integral T>
[[nodiscard]] constexpr T loadBE(const u8* in) noexcept {
    T v = 0;
    for (usize i = 0; i < sizeof(T); ++i) {
        v = static_cast<T>((v << 8) | static_cast<T>(in[i]));
    }
    return v;
}
template <std::unsigned_integral T>
constexpr void store(u8* out, T v, Endian e) noexcept {
    e == Endian::Little ? storeLE(out, v) : storeBE(out, v);
}
template <std::unsigned_integral T>
[[nodiscard]] constexpr T load(const u8* in, Endian e) noexcept {
    return e == Endian::Little ? loadLE<T>(in) : loadBE<T>(in);
}

// ZigZag (Axiontela ByteWriter::varI 와 같은 사상: 0,-1,1,-2 → 0,1,2,3)
[[nodiscard]] constexpr u64 zigzagEncode(i64 v) noexcept {
    return (static_cast<u64>(v) << 1) ^ static_cast<u64>(v >> 63);
}
[[nodiscard]] constexpr i64 zigzagDecode(u64 z) noexcept {
    return static_cast<i64>(z >> 1) ^ -static_cast<i64>(z & 1);
}

// LEB128 로 썼을 때의 바이트 수 (1 ~ 10) — 비정규 (과잉 길이) 인코딩 검사용
[[nodiscard]] constexpr usize varintSize(u64 v) noexcept {
    usize n = 1;
    while (v >= 0x80) {
        v >>= 7;
        ++n;
    }
    return n;
}

} // namespace serivexa::binary
