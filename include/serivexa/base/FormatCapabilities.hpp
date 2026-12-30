#pragma once
// 포맷별 기능 조회(FormatCapabilities) 및 안전한 포맷 자동 감지 (Base 모듈, v1.0.0).
//
// - 모듈 그래프 규칙상 포맷 모듈 간 의존 없이 Base에서 공통 메타데이터를 제공한다.
// - detectFormat()은 모호하거나 손상된 입력(예: 깨진 SVXB 헤더)을 다른 포맷으로 오인하지 않고 Unknown을 반환한다.

#include <span>
#include <string_view>

#include <serivexa/base/Types.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE {

enum class FormatKind : u8 {
    Unknown = 0,
    Json,
    Svxb,
    Cbor,
    Csv,
};

struct FormatCapabilities {
    FormatKind format = FormatKind::Unknown;
    std::string_view name = "unknown";
    bool isBinary = false;
    bool supportsBinaryValue = false;
    bool supportsNonFiniteFloat = false;
    bool supportsComments = false;
    bool supportsStreaming = false;
    bool supportsDataVersion = false;
    bool preservesKeyOrder = true;
};

[[nodiscard]] constexpr FormatCapabilities formatCapabilities(FormatKind kind) noexcept {
    switch (kind) {
    case FormatKind::Json:
        return {FormatKind::Json, "json", false, false, false, true, true, false, true};
    case FormatKind::Svxb:
        return {FormatKind::Svxb, "svxb", true, true, true, false, true, true, true};
    case FormatKind::Cbor:
        return {FormatKind::Cbor, "cbor", true, true, true, false, false, false, true};
    case FormatKind::Csv:
        return {FormatKind::Csv, "csv", false, false, false, false, true, false, true};
    case FormatKind::Unknown:
    default:
        return {};
    }
}

/// 입력 바이트열의 선두 시그니처를 검사해 명확한 포맷만 판별한다.
/// 모호하거나 손상된 SVXB 헤더는 Unknown을 반환해 명시적 포맷 선택을 요구한다.
[[nodiscard]] constexpr FormatKind detectFormat(std::span<const u8> bytes) noexcept {
    if (bytes.empty()) {
        return FormatKind::Unknown;
    }

    // 1. SVXB 매직("SVXB") 검사 — 앞 3바이트가 "SVX"인데 4바이트가 'B'가 아니면 손상된 SVXB로 간주(Unknown)
    if (bytes.size() >= 3 && bytes[0] == 'S' && bytes[1] == 'V' && bytes[2] == 'X') {
        if (bytes.size() >= 4 && bytes[3] == 'B') {
            return FormatKind::Svxb;
        }
        return FormatKind::Unknown;
    }

    // 2. UTF-8 BOM 건너뛰기 후 공백 제거
    usize i = 0;
    if (bytes.size() >= 3 && bytes[0] == 0xEFu && bytes[1] == 0xBBu && bytes[2] == 0xBFu) {
        i = 3;
    }
    while (i < bytes.size() && (bytes[i] == ' ' || bytes[i] == '\t' || bytes[i] == '\r' || bytes[i] == '\n')) {
        ++i;
    }
    if (i >= bytes.size()) {
        return FormatKind::Unknown;
    }

    // 3. JSON 객체/배열 시작 문자
    if (bytes[i] == '{' || bytes[i] == '[') {
        return FormatKind::Json;
    }

    // 4. CBOR Self-Described Tag (55799 = 0xD9 0xD9 0xF7, RFC 8949 Section 3.4.6)
    if (bytes.size() >= 3 && bytes[0] == 0xD9u && bytes[1] == 0xD9u && bytes[2] == 0xF7u) {
        return FormatKind::Cbor;
    }

    // 그 외(일반 CBOR 바이트, CSV, 평문 등)는 모호하므로 Unknown 반환
    return FormatKind::Unknown;
}

} // namespace serivexa
