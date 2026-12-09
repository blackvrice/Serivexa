#pragma once
// Base64 (RFC 4648 4장, 표준 알파벳, 패딩 필수) — Binary 값을 텍스트 포맷에 명시적으로 싣는 변환 정책용 (Base 모듈).
// 엄격한 디코딩: 공백 · 줄바꿈 · URL 알파벳 · 패딩 누락 · 0 이 아닌 남는 비트를 거절한다 (같은 바이트 = 같은 문자열).
//
//   std::string s = serivexa::encodeBase64(bytes);
//   auto back = serivexa::decodeBase64(s);   // SerializationResult<std::vector<u8>>

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <serivexa/base/Error.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE {

[[nodiscard]] std::string encodeBase64(std::span<const u8> bytes);
void appendBase64(std::string& out, std::span<const u8> bytes);
[[nodiscard]] SerializationResult<std::vector<u8>> decodeBase64(std::string_view text);

} // namespace serivexa
