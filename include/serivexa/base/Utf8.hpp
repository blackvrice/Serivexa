#pragma once
// 엄격한 UTF-8 검사 (Base 모듈). 디코딩은 Axiontela Text (utf8::decodeNext) 를 쓴다 — 여기서는 "대체 문자로 바꾸지 않고
// 거절" 하는 판정만 더한다 (과잉 길이 · 서로게이트 · 0x10FFFF 초과 · 잘린 시퀀스 = 잘못됨).
//
// [Axiontela 개선 요구] utf8::validate() — docs/DEPENDENCIES.md 4장. 생기면 이 함수는 그것을 부른다.

#include <string_view>

#include <axiontela/text/Utf8.hpp>

#include <serivexa/base/Types.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE {

inline constexpr usize kUtf8Valid = static_cast<usize>(-1);

// 처음 잘못된 바이트의 위치, 모두 올바르면 kUtf8Valid
[[nodiscard]] inline usize findInvalidUtf8(std::string_view s) noexcept {
    usize pos = 0;
    while (pos < s.size()) {
        if (static_cast<unsigned char>(s[pos]) < 0x80) {
            ++pos;
            continue;
        }
        const usize start = pos;
        const char32_t cp = axiontela::utf8::decodeNext(s, pos);
        // decodeNext 는 잘못된 시퀀스에서 1 바이트만 소비하고 U+FFFD 를 돌려준다. 진짜 U+FFFD (EF BF BD) 는 3 바이트.
        if (cp == axiontela::utf8::kReplacement && pos - start != 3) {
            return start;
        }
    }
    return kUtf8Valid;
}

[[nodiscard]] inline bool isValidUtf8(std::string_view s) noexcept { return findInvalidUtf8(s) == kUtf8Valid; }

} // namespace serivexa
