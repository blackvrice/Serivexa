#pragma once
// JSON 파서 (Json 모듈) — RFC 8259. DOM (Value) 과 스트리밍 (SAX 이벤트) 두 가지. docs/API.md "Json",
// docs/FORMAT_SPECIFICATION.md 5장 (정책).
//
//   auto v = serivexa::json::parse(R"({"name": "Player", "level": 10})");   // SerializationResult<Value>
//   if (!v) { std::println("{}", v.error().describe()); }                    // 줄 · 열 · 오프셋 포함
//
// 정책 (기본 = 엄격)
//   - 문법: RFC 8259 그대로. 주석 · 끝 쉼표 · NaN/Infinity · 작은따옴표 · 앞의 0 · 앞의 '+' 거절. 값 뒤의 데이터 = TrailingData.
//     JSONC 모드 (allowComments · allowTrailingCommas) 는 선택이다. JSON5 는 [계획].
//   - 문자열: 올바른 UTF-8 만, 제어 문자 (U+0000~001F) 는 이스케이프로만, 짝이 없는 \uD800 계열 = InvalidUtf8.
//   - 정수 (소수점 · 지수 없음): 0 이상 → UInt (u64), 음수 → Int (i64). 범위를 넘으면 OutOfRange
//     (bigIntegers = AsDouble 이면 Float 으로 — 명시적 손실 허용).
//   - 실수: 올바르게 반올림한 double (std::from_chars). 크기가 double 을 넘으면 (1e400) NonFiniteNumber,
//     너무 작으면 (1e-400) ±0.0.
//   - 중복 키: 기본 DuplicateKey 오류. FirstWins · LastWins (nlohmann 은 LastWins) 는 선택. SAX 는 키를 그대로 전달한다.
//   - 한도: SerializationLimits (입력 크기 · 깊이 · 문자열 · 배열 · 객체 · 메모리).
//   - BOM (EF BB BF): 기본 거절 (RFC 8259 — 보내는 쪽은 넣지 않는다). allowByteOrderMark 로 무시.

#include <string_view>

#include <serivexa/datamodel/Value.hpp>
#include <serivexa/base/Options.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE::json {

enum class DuplicateKeyPolicy : u8 { Error = 0, FirstWins, LastWins };
enum class BigIntegerPolicy : u8 { Error = 0, AsDouble };

struct ParseOptions {
    SerializationOptions serialization{}; // limits · source (오류 메시지의 파일 이름) · 필드 정책 (deserialize)
    DuplicateKeyPolicy duplicateKeys = DuplicateKeyPolicy::Error;
    BigIntegerPolicy bigIntegers = BigIntegerPolicy::Error;
    bool allowComments = false;       // JSONC: // … 와 /* … */
    bool allowTrailingCommas = false; // JSONC: [1, 2,]  {"a": 1,}
    bool allowByteOrderMark = false;
    bool acceptBase64Binary = false;  // deserialize: ByteBuffer 필드에 base64 문자열을 받는다

    [[nodiscard]] static ParseOptions jsonc() {
        ParseOptions o;
        o.allowComments = true;
        o.allowTrailingCommas = true;
        return o;
    }
};

// 스트리밍 파서의 이벤트. 실패를 돌려주면 파싱이 멈추고 그 오류 (위치 정보가 붙는다) 가 결과가 된다.
// 문자열 · 키 뷰는 콜백 동안만 유효하다 (입력을 직접 가리키거나 내부 버퍼).
class JsonHandler {
public:
    JsonHandler() = default;
    JsonHandler(const JsonHandler&) = default;
    JsonHandler& operator=(const JsonHandler&) = default;
    JsonHandler(JsonHandler&&) = default;
    JsonHandler& operator=(JsonHandler&&) = default;
    virtual ~JsonHandler() = default;

    virtual Status onNull() = 0;
    virtual Status onBool(bool value) = 0;
    virtual Status onInt(i64 value) = 0;  // 음의 정수
    virtual Status onUInt(u64 value) = 0; // 0 이상의 정수
    virtual Status onDouble(f64 value) = 0;
    virtual Status onString(std::string_view value) = 0;
    virtual Status onBeginObject() = 0;
    virtual Status onKey(std::string_view key) = 0;
    virtual Status onEndObject(usize memberCount) = 0;
    virtual Status onBeginArray() = 0;
    virtual Status onEndArray(usize elementCount) = 0;
};

// 스트리밍 파싱 (DOM 을 만들지 않는다). 한도 · 문법 · UTF-8 검사는 DOM 과 같다 (중복 키 검사만 없다)
[[nodiscard]] Status parse(std::string_view text, JsonHandler& handler, const ParseOptions& options = {});

// DOM 파싱
[[nodiscard]] SerializationResult<Value> parse(std::string_view text, const ParseOptions& options = {});

} // namespace serivexa::json
