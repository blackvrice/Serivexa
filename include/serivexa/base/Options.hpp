#pragma once
// 공통 옵션 · 한도 · 식별 타입 (Base 모듈). docs/API.md "Base", docs/SECURITY.md.
//
// SerializationLimits 의 기본값은 **신뢰할 수 없는 입력** 을 전제로 한다 (네트워크 · 사용자 파일). 신뢰하는 대용량 입력은
// 한도를 명시적으로 늘린다. 한도를 넘으면 LimitExceeded — 잘라내거나 무시하지 않는다.
//
//   serivexa::SerializationLimits lim;            // 기본 (보수적)
//   lim.maxDepth = 32;                            // 더 엄격하게
//   auto big = serivexa::SerializationLimits::trusted();  // 신뢰하는 입력

#include <atomic>
#include <compare>
#include <concepts>
#include <limits>
#include <string_view>

#include <axiontela/utility/Fnv1a.hpp>

#include <serivexa/base/Types.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE {

// 경량 비소유 취소 토큰.
// Axiontela::CancellationToken, std::atomic<bool> 등 임의의 취소 소스를 힙 할당 없이 연동할 수 있다.
// 수명 규칙: CancelToken 이 참조하는 원본 플래그 · 토큰은 직렬화/역직렬화 호출이 끝날 때까지 살아 있어야 한다.
struct CancelToken {
    using CheckFn = bool (*)(const void*) noexcept;

    CheckFn check = nullptr;
    const void* state = nullptr;

    [[nodiscard]] bool isCancelled() const noexcept { return check != nullptr && check(state); }
    [[nodiscard]] bool canBeCancelled() const noexcept { return check != nullptr; }

    // std::atomic<bool> 에서 생성
    [[nodiscard]] static CancelToken fromFlag(const std::atomic<bool>& flag) noexcept {
        return CancelToken{
            [](const void* p) noexcept -> bool {
                return static_cast<const std::atomic<bool>*>(p)->load(std::memory_order_acquire);
            },
            &flag,
        };
    }

    // isCancelled() 멤버 함수를 가진 임의 타입(예: axiontela::CancellationToken)에서 생성
    template <class T>
        requires requires(const T& t) {
            { t.isCancelled() } -> std::convertible_to<bool>;
        }
    [[nodiscard]] static CancelToken from(const T& token) noexcept {
        return CancelToken{
            [](const void* p) noexcept -> bool { return static_cast<const T*>(p)->isCancelled(); },
            &token,
        };
    }
};

struct SerializationLimits {
    usize maxInputBytes = usize{64} << 20;       // 입력 전체 (64 MiB)
    usize maxDepth = 128;                        // 배열 · 객체 · 구조체 중첩 깊이
    usize maxStringBytes = usize{16} << 20;      // 문자열 하나 (UTF-8 바이트)
    usize maxBinaryBytes = usize{16} << 20;      // Binary 값 하나
    usize maxArrayElements = usize{1} << 20;     // 배열 하나의 원소 수
    usize maxObjectMembers = usize{1} << 20;     // 객체 하나의 필드 수
    usize maxTotalAllocation = usize{256} << 20; // 디코딩으로 만드는 데이터 모델의 추정 메모리 합
    usize maxOutputBytes = usize{256} << 20;     // 직렬화 출력 전체

    // 신뢰하는 입력용 — 사실상 한도 없음 (깊이는 스택 보호를 위해 남긴다)
    [[nodiscard]] static constexpr SerializationLimits trusted() noexcept {
        constexpr usize kMax = std::numeric_limits<usize>::max();
        SerializationLimits l;
        l.maxInputBytes = kMax;
        l.maxDepth = 1024;
        l.maxStringBytes = kMax;
        l.maxBinaryBytes = kMax;
        l.maxArrayElements = kMax;
        l.maxObjectMembers = kMax;
        l.maxTotalAllocation = kMax;
        l.maxOutputBytes = kMax;
        return l;
    }
};

// 포맷 식별. 값은 끝에 추가만 한다.
enum class FormatType : u8 {
    Unknown = 0,
    Binary,       // Serivexa Binary Format (SVXB) — docs/FORMAT_SPECIFICATION.md
    LegacyBinary, // Genesyra BinaryCodec 호환 (헤더 없음 · 위치 기반) — 동결
    Json,
    Jsonc, // JSON + 주석 · 끝 쉼표 (선택 모드)
    Xml,         // [계획] v0.3
    Yaml,        // [계획] v0.3
    Toml,        // [계획] v0.3
    Csv,         // [계획] v0.3
    MessagePack, // [계획] v0.4
    Cbor,        // RFC 8949 CBOR (v0.3.0)
    BitPack,     // 비트 패킹 와이어 포맷 (v0.3.0)
};
[[nodiscard]] std::string_view formatName(FormatType format) noexcept;

enum class Encoding : u8 { Utf8 = 0, Utf16LE, Utf16BE };

enum class Endian : u8 { Little = 0, Big };

// 응용 데이터 버전 (Migration 이 쓴다 — [계획] v0.2). 단순 증가 정수.
struct DataVersion {
    u32 value = 0;
    friend constexpr auto operator<=>(DataVersion, DataVersion) noexcept = default;
};

// 필드 식별자 (태그 기반 포맷 · Reflection). 0 = 없음
struct FieldId {
    u32 value = 0;
    [[nodiscard]] constexpr bool valid() const noexcept { return value != 0; }
    friend constexpr auto operator<=>(FieldId, FieldId) noexcept = default;
};

// 타입 식별자 — 안정적인 타입 이름의 FNV-1a 64 (Axiontela). 플랫폼 · 컴파일러와 무관하게 같다.
struct TypeId {
    u64 value = 0;
    [[nodiscard]] static constexpr TypeId fromName(std::string_view stableName) noexcept {
        return TypeId{axiontela::fnv1a64(stableName)};
    }
    [[nodiscard]] constexpr bool valid() const noexcept { return value != 0; }
    friend constexpr auto operator<=>(TypeId, TypeId) noexcept = default;
};

// 읽을 때 구조체에 없는 필드 (입력에만 있는 키)
enum class UnknownFieldPolicy : u8 { Error = 0, Ignore };
// 읽을 때 입력에 없는 필드 (구조체에만 있는 필드)
enum class MissingFieldPolicy : u8 { Error = 0, KeepDefault };

struct SerializationOptions {
    SerializationLimits limits{};
    // 결정론 모드: 같은 입력 · 옵션 → 같은 바이트. 순서가 없는 컨테이너 (unordered_map) 는 항상 키 정렬로 쓴다 — 이
    // 플래그는 데이터 모델 객체의 키 정렬 (sortKeys) 까지 강제한다.
    bool deterministic = false;
    UnknownFieldPolicy unknownFields = UnknownFieldPolicy::Error;
    MissingFieldPolicy missingFields = MissingFieldPolicy::Error;
    std::string_view source{}; // 오류 메시지의 출처 (파일 경로 등) — 호출 동안만 유효하면 된다
    CancelToken cancel{};      // 취소 요청 확인 (선택 — 호출 동안 유효해야 한다)
};

} // namespace serivexa
