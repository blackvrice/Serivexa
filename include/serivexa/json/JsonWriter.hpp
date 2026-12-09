#pragma once
// JSON 출력 (Json 모듈) — Compact · Pretty, Value 와 스트리밍 (Archive Sink). docs/API.md "Json".
//
//   auto text = serivexa::json::write(value);                               // {"a":1,"b":[true,null]}
//   auto pretty = serivexa::json::write(value, {.indent = 2});
//
// 출력 규칙 (nlohmann::json 3.x 의 dump() · dump(n) 과 바이트 단위로 같다 — Genesyra 파일 호환, tests/compatibility)
//   - Compact: 공백 없음.  Pretty: "key": 값, 줄마다 indent 칸, 빈 컨테이너는 [] · {}.
//   - 문자열: " \ 와 \b \f \n \r \t 는 짧은 이스케이프, 그 밖 U+0000~001F 는 \u00xx (소문자), 나머지 UTF-8 그대로
//     (ensureAscii 면 \uxxxx · 서로게이트 쌍). 잘못된 UTF-8 은 InvalidUtf8 오류.
//   - 정수: 10 진수.  실수: 왕복이 보장되는 가장 짧은 10 진 표기. 정수 값은 ".0" 을 붙이고 (1.0), 10^-5 이하 ·
//     10^15 이상은 지수 표기 (1e+20, 1e-05).
//   - NaN · 무한대: 기본 NonFiniteNumber 오류 (JSON 에 없다). nonFinite = Null 이면 null (nlohmann 동작 — 손실).
//   - Binary: 기본 Unsupported 오류. binary = Base64String 이면 base64 문자열 (읽을 때 acceptBase64Binary 로 짝).
//   - 키 순서: 쓰는 순서. sortKeys (또는 serialization.deterministic) 면 바이트 순 정렬 — 결정론적 출력.
//
// 스레드 안전: JsonWriter 객체는 한 스레드가 쓴다.

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <serivexa/archive/Archive.hpp>
#include <serivexa/datamodel/Value.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE::json {

enum class NonFinitePolicy : u8 { Error = 0, Null };
enum class BinaryPolicy : u8 { Error = 0, Base64String };

// double 의 십진 자릿수. 두 방식 모두 왕복을 보장하고 표기 규칙 (지수 범위 · ".0" · e+XX) 은 같다.
//   Shortest           — std::to_chars 최단 표기 (기본)
//   NlohmannCompatible — nlohmann::json 의 Grisu2 와 같은 자릿수: Genesyra 기존 출력과 바이트 단위로 같아야 할 때
enum class DoubleFormat : u8 { Shortest = 0, NlohmannCompatible };

struct WriteOptions {
    int indent = -1;        // < 0 = Compact, 0 이상 = Pretty (줄바꿈 + indent 칸)
    char indentChar = ' ';
    bool sortKeys = false;
    bool ensureAscii = false;
    NonFinitePolicy nonFinite = NonFinitePolicy::Error;
    BinaryPolicy binary = BinaryPolicy::Error;
    DoubleFormat doubleFormat = DoubleFormat::Shortest;
    SerializationOptions serialization{};
};

// double 을 위 규칙의 텍스트로 (유한한 값만 — 그 밖은 아무것도 쓰지 않는다)
void appendDouble(std::string& out, f64 value, DoubleFormat format = DoubleFormat::Shortest);
// 따옴표를 포함한 JSON 문자열. 잘못된 UTF-8 이면 InvalidUtf8
[[nodiscard]] Status appendQuoted(std::string& out, std::string_view text, bool ensureAscii);

// 스트리밍 Writer (Archive Sink 프로토콜). 출력은 out 끝에 덧붙인다.
class JsonWriter {
public:
    static constexpr bool kNeedsFieldCount = false;

    JsonWriter(std::string& out, SerializationContext& context, const WriteOptions& options) noexcept
        : m_out(out), m_ctx(context), m_options(options) {}

    [[nodiscard]] SerializationContext& context() noexcept { return m_ctx; }

    [[nodiscard]] Status writeNull();
    [[nodiscard]] Status writeBool(bool v);
    [[nodiscard]] Status writeInt(i64 v);
    [[nodiscard]] Status writeUInt(u64 v);
    [[nodiscard]] Status writeF32(f32 v) { return writeF64(static_cast<f64>(v)); }
    [[nodiscard]] Status writeF64(f64 v);
    [[nodiscard]] Status writeString(std::string_view v);
    [[nodiscard]] Status writeBinary(std::span<const u8> v);
    [[nodiscard]] Status beginArray(usize n, ArrayKind kind);
    [[nodiscard]] Status endArray();
    [[nodiscard]] Status beginObject(usize n, ObjectKind kind);
    [[nodiscard]] Status writeKey(std::string_view key);
    [[nodiscard]] Status endObject();

    // 완전한 값 하나를 썼는가 (열린 컨테이너 없음)
    [[nodiscard]] bool complete() const noexcept { return m_stack.empty() && m_values > 0; }

private:
    struct Frame {
        bool object;
        usize count;
    };
    Status beforeValue();
    void newline(usize depth);
    Status checkOutput();

    std::string& m_out;
    SerializationContext& m_ctx;
    const WriteOptions& m_options;
    std::vector<Frame> m_stack;
    usize m_values = 0;
    bool m_afterKey = false;
};

[[nodiscard]] Status writeTo(std::string& out, const Value& value, const WriteOptions& options = {});
[[nodiscard]] SerializationResult<std::string> write(const Value& value, const WriteOptions& options = {});

} // namespace serivexa::json
