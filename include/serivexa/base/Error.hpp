#pragma once
// 직렬화 오류 (Base 모듈). docs/API.md "Base".
//
// - 모든 입력은 신뢰할 수 없다. 형식 오류 · 한도 초과 · 타입 불일치는 SerializationResult<T> 로 돌려준다 (예외 없음).
// - SerializationError 는 위치 정보를 담는다: 출처 (파일 경로 등), 바이트 오프셋, 줄 · 열 (텍스트 포맷), 필드 경로
//   (JSON Pointer 형식 "/players/0/name").
// - Axiontela 의 Error · Result 와 오가는 변환이 있다: toAxiontelaError() (코드는 가장 가까운 axiontela::ErrorCode 로,
//   위치는 context 문자열로) — 다른 Axiontela 기반 코드와 오류를 한 체계로 묶을 수 있다.
//
// 스레드 안전: 값 타입.
//
//   serivexa::SerializationResult<int> f() {
//       return serivexa::makeError(serivexa::SerializationErrorCode::OutOfRange, "too big");
//   }

#include <expected>
#include <string>
#include <string_view>

#include <axiontela/base/Error.hpp>

#include <serivexa/base/Types.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE {

// ★ 값은 바꾸거나 재사용하지 않는다 — 끝에 추가만 한다 (오류 코드를 숫자로 싣는 프로토콜이 있을 수 있다).
enum class SerializationErrorCode : u16 {
    Unknown = 0,
    InvalidArgument,  // 호출 인자가 잘못됨 (API 오용)
    UnexpectedEnd,    // 입력이 중간에 끝남 (잘린 데이터)
    InvalidSyntax,    // 문법 오류 (JSON 토큰 등)
    InvalidUtf8,      // 잘못된 UTF-8 · 짝이 없는 서로게이트
    InvalidEscape,    // 잘못된 이스케이프 시퀀스
    InvalidNumber,    // 숫자 표기 오류
    TypeMismatch,     // 기대한 타입이 아님
    OutOfRange,       // 값이 대상 타입의 범위를 넘음
    PrecisionLoss,    // 변환하면 정밀도가 사라짐 (64 비트 정수 → double 등)
    NonFiniteNumber,  // NaN · 무한대를 표현할 수 없는 포맷
    LimitExceeded,    // SerializationLimits 초과 (크기 · 깊이 · 개수 · 메모리)
    DuplicateKey,     // 객체 키 중복
    MissingField,     // 필수 필드 없음
    UnknownField,     // 알 수 없는 필드
    InvalidHeader,    // magic · 헤더 형식 오류
    ChecksumMismatch, // 체크섬 불일치
    VersionMismatch,  // 지원하지 않는 포맷 · 데이터 버전
    TrailingData,     // 값 뒤에 남은 데이터
    InvalidValue,     // 형식은 맞지만 값이 규칙 위반 (bool 바이트 2, 비정규 varint 등)
    Unsupported,      // 지원하지 않는 기능 · 표현할 수 없는 데이터
    NotFound,         // JSON Pointer 등의 대상 없음
    TestFailed,       // JSON Patch "test" 연산 실패
    Cancelled,        // 취소 요청(CancelToken)으로 작업 중단
    ValidationFailed, // 필드 · 스키마 유효성 검사 실패
    MigrationFailed,  // 스키마 마이그레이션 단계 누락 · 변환 실패
    IoError,          // 스트림 읽기 · 쓰기 I/O 오류
};
inline constexpr SerializationErrorCode kLastSerializationErrorCode = SerializationErrorCode::IoError;

[[nodiscard]] std::string_view errorCodeName(SerializationErrorCode code) noexcept;

inline constexpr u64 kNoOffset = ~u64{0};

struct SerializationError {
    SerializationErrorCode code = SerializationErrorCode::Unknown;
    std::string message;   // 사람이 읽는 원인
    std::string fieldPath; // JSON Pointer 형식 ("/a/0/b"). 루트 = "" (없음과 구분하지 않는다)
    std::string source;    // 출처 (파일 경로 등). 없으면 빈 문자열
    std::string context;   // 추가 문맥 정보 (예: "migrating v1 -> v2", "range [1, 100]"). 없으면 빈 문자열
    u64 byteOffset = kNoOffset; // 입력 안의 바이트 오프셋 (0 부터). 모르면 kNoOffset
    u32 line = 0;               // 1 부터. 0 = 모름 (바이너리 포맷)
    u32 column = 0;             // 1 부터 (바이트 단위). 0 = 모름

    // "TypeMismatch: expected integer [config.json:3:7, offset 21, at /level]"
    [[nodiscard]] std::string describe() const;
    // 위치 부분만 ("config.json:3:7, offset 21, at /level"). 없으면 빈 문자열
    [[nodiscard]] std::string location() const;
    // Axiontela Error 로 (code 대응: docs/API.md, context = location())
    [[nodiscard]] axiontela::Error toAxiontelaError() const;

    // 체인 빌더 헬퍼 (오류에 위치 · 문맥 정보를 덧붙일 때 사용)
    SerializationError& withPath(std::string path) {
        fieldPath = std::move(path);
        return *this;
    }
    SerializationError& withSource(std::string src) {
        source = std::move(src);
        return *this;
    }
    SerializationError& withContext(std::string ctx) {
        context = std::move(ctx);
        return *this;
    }
    SerializationError& withOffset(u64 offset) noexcept {
        byteOffset = offset;
        return *this;
    }
    SerializationError& withLineColumn(u32 ln, u32 col) noexcept {
        line = ln;
        column = col;
        return *this;
    }
};

template <class T>
using SerializationResult = std::expected<T, SerializationError>;

// 값이 없는 성공/실패
using Status = SerializationResult<void>;

[[nodiscard]] inline std::unexpected<SerializationError> makeError(SerializationErrorCode code, std::string message) {
    SerializationError e;
    e.code = code;
    e.message = std::move(message);
    return std::unexpected<SerializationError>(std::move(e));
}

[[nodiscard]] inline std::unexpected<SerializationError> makeErrorAt(SerializationErrorCode code, std::string message,
                                                                     u64 byteOffset) {
    SerializationError e;
    e.code = code;
    e.message = std::move(message);
    e.byteOffset = byteOffset;
    return std::unexpected<SerializationError>(std::move(e));
}

[[nodiscard]] inline std::unexpected<SerializationError> makeErrorAt(SerializationErrorCode code, std::string message,
                                                                     u64 byteOffset, u32 line, u32 column) {
    SerializationError e;
    e.code = code;
    e.message = std::move(message);
    e.byteOffset = byteOffset;
    e.line = line;
    e.column = column;
    return std::unexpected<SerializationError>(std::move(e));
}

// SerializationErrorCode → 가장 가까운 axiontela::ErrorCode
[[nodiscard]] axiontela::ErrorCode toAxiontelaCode(SerializationErrorCode code) noexcept;

// SerializationResult<T> → axiontela::Result<T>
template <class T>
[[nodiscard]] axiontela::Result<T> toAxiontelaResult(SerializationResult<T>&& r) {
    if (!r) {
        return std::unexpected<axiontela::Error>(r.error().toAxiontelaError());
    }
    if constexpr (std::is_void_v<T>) {
        return {};
    } else {
        return std::move(*r);
    }
}

} // namespace serivexa
