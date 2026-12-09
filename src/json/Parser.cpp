// JSON 파서 — 재귀 하강, Handler 템플릿 (DOM 빌더는 가상 호출 없이, SAX 는 JsonHandler 가상 인터페이스로).
#include <serivexa/base/Context.hpp>
#include <serivexa/base/Utf8.hpp>
#include <serivexa/json/JsonReader.hpp>

#include <cerrno>
#include <charconv>
#include <cmath>
#include <format>
#include <string>
#include <unordered_map>
#include <vector>

#if defined(_LIBCPP_VERSION)
#include <cstdlib>
#include <locale.h>
#if defined(__APPLE__) || defined(__FreeBSD__)
#include <xlocale.h>
#endif
#endif

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE::json {

namespace {

// 올바르게 반올림한 문자열 → double. libc++ 는 (LLVM 19 까지) 실수 from_chars 가 없어 "C" 로캘 고정 strtod_l 로 대신한다
// (전역 로캘에 기대지 않는다). 결과 규약은 from_chars 와 같다: 오버플로 → result_out_of_range, 0 쪽 언더플로 → 0 / 비정규 수.
std::errc parseDouble(const char* first, const char* last, f64& out) {
#if defined(_LIBCPP_VERSION)
    static const locale_t cLocale = newlocale(LC_ALL_MASK, "C", locale_t{});
    const std::string text(first, last);
    char* end = nullptr;
    errno = 0;
    const f64 d = strtod_l(text.c_str(), &end, cLocale);
    if (end != text.c_str() + text.size()) {
        return std::errc::invalid_argument;
    }
    if (errno == ERANGE && std::isinf(d)) {
        return std::errc::result_out_of_range;
    }
    out = d;
    return std::errc{};
#else
    const auto r = std::from_chars(first, last, out);
    if (r.ec == std::errc{} && r.ptr != last) {
        return std::errc::invalid_argument;
    }
    return r.ec;
#endif
}

constexpr usize kHashedKeysThreshold = 16;

struct Location {
    u32 line = 1;
    u32 column = 1;
};

Location locate(std::string_view text, usize offset) {
    Location loc;
    const usize end = offset < text.size() ? offset : text.size();
    usize lineStart = 0;
    for (usize i = 0; i < end; ++i) {
        if (text[i] == '\n') {
            ++loc.line;
            lineStart = i + 1;
        }
    }
    loc.column = static_cast<u32>(end - lineStart + 1);
    return loc;
}

template <class Handler>
class Parser {
public:
    Parser(std::string_view text, Handler& handler, const ParseOptions& options, DeserializationContext& ctx)
        : m_text(text), m_handler(handler), m_options(options), m_ctx(ctx), m_limits(options.serialization.limits) {}

    Status run() {
        if (m_text.size() > m_limits.maxInputBytes) {
            return fail(SerializationErrorCode::LimitExceeded,
                        std::format("input of {} bytes exceeds maxInputBytes", m_text.size()), 0);
        }
        if (m_text.size() >= 3 && m_text.substr(0, 3) == "\xEF\xBB\xBF") {
            if (!m_options.allowByteOrderMark) {
                return fail(SerializationErrorCode::InvalidSyntax, "byte order mark is not allowed", 0);
            }
            m_pos = 3;
        }
        if (auto s = skipSpace(); !s) {
            return s;
        }
        if (m_pos >= m_text.size()) {
            return fail(SerializationErrorCode::UnexpectedEnd, "empty input", m_pos);
        }
        if (auto s = value(); !s) {
            return s;
        }
        if (auto s = skipSpace(); !s) {
            return s;
        }
        if (m_pos != m_text.size()) {
            return fail(SerializationErrorCode::TrailingData, "unexpected data after the JSON value", m_pos);
        }
        return {};
    }

private:
    std::unexpected<SerializationError> fail(SerializationErrorCode code, std::string message, usize at) const {
        SerializationError e;
        e.code = code;
        e.message = std::move(message);
        e.byteOffset = at;
        e.fieldPath = pointer();
        const Location loc = locate(m_text, at);
        e.line = loc.line;
        e.column = loc.column;
        return std::unexpected(m_ctx.annotate(std::move(e)));
    }

    // 핸들러 오류에 위치를 붙인다 (이미 있으면 그대로)
    Status located(Status s, usize at) const {
        if (!s) {
            SerializationError& e = s.error();
            if (e.fieldPath.empty()) {
                e.fieldPath = pointer();
            }
            if (e.byteOffset == kNoOffset) {
                e.byteOffset = at;
                const Location loc = locate(m_text, at);
                e.line = loc.line;
                e.column = loc.column;
            }
            s = std::unexpected(m_ctx.annotate(std::move(e)));
        }
        return s;
    }

    Status skipSpace() {
        while (m_pos < m_text.size()) {
            const char c = m_text[m_pos];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                ++m_pos;
            } else if (c == '/' && m_options.allowComments) {
                if (auto s = comment(); !s) {
                    return s;
                }
            } else {
                break;
            }
        }
        return {};
    }

    Status comment() {
        const usize start = m_pos;
        if (m_pos + 1 >= m_text.size()) {
            return fail(SerializationErrorCode::InvalidSyntax, "invalid comment", start);
        }
        if (m_text[m_pos + 1] == '/') {
            m_pos += 2;
            while (m_pos < m_text.size() && m_text[m_pos] != '\n') {
                ++m_pos;
            }
            return {};
        }
        if (m_text[m_pos + 1] == '*') {
            const usize end = m_text.find("*/", m_pos + 2);
            if (end == std::string_view::npos) {
                return fail(SerializationErrorCode::UnexpectedEnd, "unterminated block comment", start);
            }
            m_pos = end + 2;
            return {};
        }
        return fail(SerializationErrorCode::InvalidSyntax, "invalid comment", start);
    }

    Status value() {
        if (m_pos >= m_text.size()) {
            return fail(SerializationErrorCode::UnexpectedEnd, "unexpected end of input", m_pos);
        }
        const usize at = m_pos;
        switch (m_text[m_pos]) {
        case '{': return object();
        case '[': return array();
        case '"': {
            auto s = string(m_limits.maxStringBytes);
            if (!s) {
                return std::unexpected(std::move(s.error()));
            }
            return located(m_handler.onString(*s), at);
        }
        case 't': return literal("true", at, [&] { return m_handler.onBool(true); });
        case 'f': return literal("false", at, [&] { return m_handler.onBool(false); });
        case 'n': return literal("null", at, [&] { return m_handler.onNull(); });
        default: break;
        }
        const char c = m_text[m_pos];
        if (c == '-' || (c >= '0' && c <= '9')) {
            return number();
        }
        return fail(SerializationErrorCode::InvalidSyntax, std::format("unexpected character '{}'", printable(c)), at);
    }

    static std::string printable(char c) {
        const auto u = static_cast<unsigned char>(c);
        if (u >= 0x20 && u < 0x7F) {
            return std::string(1, c);
        }
        return std::format("\\x{:02x}", u);
    }

    template <class F>
    Status literal(std::string_view word, usize at, F&& emit) {
        if (m_text.substr(m_pos, word.size()) != word) {
            return fail(SerializationErrorCode::InvalidSyntax, "invalid literal", at);
        }
        m_pos += word.size();
        return located(emit(), at);
    }

    Status enter(usize at) {
        if (m_depth >= m_limits.maxDepth) {
            return fail(SerializationErrorCode::LimitExceeded,
                        std::format("nesting depth exceeds limit {}", m_limits.maxDepth), at);
        }
        ++m_depth;
        m_path.push_back(PathEntry{});
        return {};
    }

    // 오류 경로: 성공 경로에서는 위치만 기록하고, 오류일 때만 JSON Pointer 를 만든다
    struct PathEntry {
        bool object = false;
        bool active = false;
        usize at = 0; // object: 키의 여는 따옴표 위치, array: 원소 인덱스
    };

    std::string pointer() const {
        std::string out;
        for (const PathEntry& e : m_path) {
            if (!e.active) {
                break;
            }
            if (e.object) {
                out += '/';
                appendPointerToken(out, decodeKey(m_text, e.at));
            } else {
                out += '/';
                out += std::to_string(e.at);
            }
        }
        return out;
    }

    // 이미 한 번 검증된 키 문자열을 다시 풀어 쓴다 (오류 보고 전용)
    static std::string decodeKey(std::string_view text, usize open) {
        std::string key;
        usize i = open + 1;
        while (i < text.size() && text[i] != '"') {
            if (text[i] != '\\' || i + 1 >= text.size()) {
                key += text[i++];
                continue;
            }
            const char c = text[i + 1];
            i += 2;
            switch (c) {
            case 'b': key += '\b'; break;
            case 'f': key += '\f'; break;
            case 'n': key += '\n'; break;
            case 'r': key += '\r'; break;
            case 't': key += '\t'; break;
            case 'u': {
                auto hex4 = [&](usize p) -> i32 {
                    if (p + 4 > text.size()) {
                        return -1;
                    }
                    i32 v = 0;
                    for (usize k = 0; k < 4; ++k) {
                        const int h = hexValue(text[p + k]);
                        if (h < 0) {
                            return -1;
                        }
                        v = v * 16 + h;
                    }
                    return v;
                };
                i32 cp = hex4(i);
                if (cp < 0) {
                    return key;
                }
                i += 4;
                if (cp >= 0xD800 && cp <= 0xDBFF && i + 6 <= text.size() && text[i] == '\\' && text[i + 1] == 'u') {
                    const i32 lo = hex4(i + 2);
                    if (lo >= 0xDC00 && lo <= 0xDFFF) {
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        i += 6;
                    }
                }
                axiontela::utf8::append(key, static_cast<char32_t>(cp));
                break;
            }
            default: key += c; break;
            }
        }
        return key;
    }

    Status object() {
        const usize at = m_pos;
        if (auto s = enter(at); !s) {
            return s;
        }
        ++m_pos; // {
        if (auto s = located(m_handler.onBeginObject(), at); !s) {
            return s;
        }
        usize count = 0;
        if (auto s = skipSpace(); !s) {
            return s;
        }
        if (m_pos < m_text.size() && m_text[m_pos] == '}') {
            ++m_pos;
            --m_depth;
            m_path.pop_back();
            return located(m_handler.onEndObject(0), at);
        }
        while (true) {
            if (m_pos >= m_text.size()) {
                return fail(SerializationErrorCode::UnexpectedEnd, "unterminated object", m_pos);
            }
            if (m_text[m_pos] != '"') {
                return fail(SerializationErrorCode::InvalidSyntax, "expected a string key", m_pos);
            }
            if (count >= m_limits.maxObjectMembers) {
                return fail(SerializationErrorCode::LimitExceeded,
                            std::format("object exceeds {} members", m_limits.maxObjectMembers), m_pos);
            }
            const usize keyAt = m_pos;
            auto key = string(m_limits.maxStringBytes);
            if (!key) {
                return std::unexpected(std::move(key.error()));
            }
            m_path.back() = PathEntry{true, true, keyAt};
            if (auto s = located(m_handler.onKey(*key), keyAt); !s) {
                return s;
            }
            if (auto s = skipSpace(); !s) {
                return s;
            }
            if (m_pos >= m_text.size() || m_text[m_pos] != ':') {
                return fail(m_pos >= m_text.size() ? SerializationErrorCode::UnexpectedEnd
                                                   : SerializationErrorCode::InvalidSyntax,
                            "expected ':' after key", m_pos);
            }
            ++m_pos;
            if (auto s = skipSpace(); !s) {
                return s;
            }
            if (auto s = value(); !s) {
                return s;
            }
            ++count;
            m_path.back().active = false;
            if (auto s = skipSpace(); !s) {
                return s;
            }
            if (m_pos >= m_text.size()) {
                return fail(SerializationErrorCode::UnexpectedEnd, "unterminated object", m_pos);
            }
            if (m_text[m_pos] == ',') {
                ++m_pos;
                if (auto s = skipSpace(); !s) {
                    return s;
                }
                if (m_options.allowTrailingCommas && m_pos < m_text.size() && m_text[m_pos] == '}') {
                    ++m_pos;
                    break;
                }
                continue;
            }
            if (m_text[m_pos] == '}') {
                ++m_pos;
                break;
            }
            return fail(SerializationErrorCode::InvalidSyntax, "expected ',' or '}'", m_pos);
        }
        --m_depth;
            m_path.pop_back();
        return located(m_handler.onEndObject(count), at);
    }

    Status array() {
        const usize at = m_pos;
        if (auto s = enter(at); !s) {
            return s;
        }
        ++m_pos; // [
        if (auto s = located(m_handler.onBeginArray(), at); !s) {
            return s;
        }
        usize count = 0;
        if (auto s = skipSpace(); !s) {
            return s;
        }
        if (m_pos < m_text.size() && m_text[m_pos] == ']') {
            ++m_pos;
            --m_depth;
            m_path.pop_back();
            return located(m_handler.onEndArray(0), at);
        }
        while (true) {
            if (count >= m_limits.maxArrayElements) {
                return fail(SerializationErrorCode::LimitExceeded,
                            std::format("array exceeds {} elements", m_limits.maxArrayElements), m_pos);
            }
            m_path.back() = PathEntry{false, true, count};
            if (auto s = value(); !s) {
                return s;
            }
            ++count;
            m_path.back().active = false;
            if (auto s = skipSpace(); !s) {
                return s;
            }
            if (m_pos >= m_text.size()) {
                return fail(SerializationErrorCode::UnexpectedEnd, "unterminated array", m_pos);
            }
            if (m_text[m_pos] == ',') {
                ++m_pos;
                if (auto s = skipSpace(); !s) {
                    return s;
                }
                if (m_options.allowTrailingCommas && m_pos < m_text.size() && m_text[m_pos] == ']') {
                    ++m_pos;
                    break;
                }
                continue;
            }
            if (m_text[m_pos] == ']') {
                ++m_pos;
                break;
            }
            return fail(SerializationErrorCode::InvalidSyntax, "expected ',' or ']'", m_pos);
        }
        --m_depth;
            m_path.pop_back();
        return located(m_handler.onEndArray(count), at);
    }

    static int hexValue(char c) noexcept {
        if (c >= '0' && c <= '9') {
            return c - '0';
        }
        if (c >= 'a' && c <= 'f') {
            return c - 'a' + 10;
        }
        if (c >= 'A' && c <= 'F') {
            return c - 'A' + 10;
        }
        return -1;
    }

    SerializationResult<u32> hex4(usize at) {
        if (m_pos + 4 > m_text.size()) {
            return fail(SerializationErrorCode::UnexpectedEnd, "truncated \\u escape", at);
        }
        u32 v = 0;
        for (usize i = 0; i < 4; ++i) {
            const int h = hexValue(m_text[m_pos + i]);
            if (h < 0) {
                return fail(SerializationErrorCode::InvalidEscape, "invalid hex digit in \\u escape", at);
            }
            v = (v << 4) | static_cast<u32>(h);
        }
        m_pos += 4;
        return v;
    }

    // 문자열을 읽는다. 이스케이프가 없으면 입력을 직접 가리킨다 (복사 없음)
    SerializationResult<std::string_view> string(usize maxBytes) {
        const usize open = m_pos;
        ++m_pos; // "
        const usize start = m_pos;
        // 빠른 경로: 이스케이프 없는 구간
        while (m_pos < m_text.size()) {
            const auto c = static_cast<unsigned char>(m_text[m_pos]);
            if (c == '"' || c == '\\' || c < 0x20) {
                break;
            }
            ++m_pos;
        }
        if (m_pos >= m_text.size()) {
            return fail(SerializationErrorCode::UnexpectedEnd, "unterminated string", open);
        }
        const std::string_view raw = m_text.substr(start, m_pos - start);
        if (const usize bad = findInvalidUtf8(raw); bad != kUtf8Valid) {
            return fail(SerializationErrorCode::InvalidUtf8, "invalid UTF-8 in string", start + bad);
        }
        if (m_text[m_pos] == '"') {
            if (raw.size() > maxBytes) {
                return fail(SerializationErrorCode::LimitExceeded,
                            std::format("string of {} bytes exceeds maxStringBytes", raw.size()), open);
            }
            ++m_pos;
            return raw;
        }
        // 느린 경로: 이스케이프를 풀어 m_scratch 에 모은다
        m_scratch.assign(raw);
        while (true) {
            if (m_pos >= m_text.size()) {
                return fail(SerializationErrorCode::UnexpectedEnd, "unterminated string", open);
            }
            const auto c = static_cast<unsigned char>(m_text[m_pos]);
            if (c == '"') {
                ++m_pos;
                break;
            }
            if (c < 0x20) {
                return fail(SerializationErrorCode::InvalidSyntax, "control character in string (must be escaped)",
                            m_pos);
            }
            if (c == '\\') {
                const usize escAt = m_pos;
                ++m_pos;
                if (m_pos >= m_text.size()) {
                    return fail(SerializationErrorCode::UnexpectedEnd, "truncated escape", escAt);
                }
                const char e = m_text[m_pos++];
                switch (e) {
                case '"': m_scratch += '"'; break;
                case '\\': m_scratch += '\\'; break;
                case '/': m_scratch += '/'; break;
                case 'b': m_scratch += '\b'; break;
                case 'f': m_scratch += '\f'; break;
                case 'n': m_scratch += '\n'; break;
                case 'r': m_scratch += '\r'; break;
                case 't': m_scratch += '\t'; break;
                case 'u': {
                    auto hi = hex4(escAt);
                    if (!hi) {
                        return std::unexpected(std::move(hi.error()));
                    }
                    u32 cp = *hi;
                    if (cp >= 0xDC00 && cp <= 0xDFFF) {
                        return fail(SerializationErrorCode::InvalidEscape, "unpaired low surrogate", escAt);
                    }
                    if (cp >= 0xD800 && cp <= 0xDBFF) {
                        if (m_pos + 1 >= m_text.size() || m_text[m_pos] != '\\' || m_text[m_pos + 1] != 'u') {
                            return fail(SerializationErrorCode::InvalidEscape, "unpaired high surrogate", escAt);
                        }
                        m_pos += 2;
                        auto lo = hex4(escAt);
                        if (!lo) {
                            return std::unexpected(std::move(lo.error()));
                        }
                        if (*lo < 0xDC00 || *lo > 0xDFFF) {
                            return fail(SerializationErrorCode::InvalidEscape, "unpaired high surrogate", escAt);
                        }
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (*lo - 0xDC00);
                    }
                    axiontela::utf8::append(m_scratch, static_cast<char32_t>(cp));
                    break;
                }
                default:
                    return fail(SerializationErrorCode::InvalidEscape,
                                std::format("invalid escape '\\{}'", printable(e)), escAt);
                }
            } else {
                // 다음 이스케이프 · 끝까지 한 번에
                const usize runStart = m_pos;
                while (m_pos < m_text.size()) {
                    const auto r = static_cast<unsigned char>(m_text[m_pos]);
                    if (r == '"' || r == '\\' || r < 0x20) {
                        break;
                    }
                    ++m_pos;
                }
                const std::string_view run = m_text.substr(runStart, m_pos - runStart);
                if (const usize bad = findInvalidUtf8(run); bad != kUtf8Valid) {
                    return fail(SerializationErrorCode::InvalidUtf8, "invalid UTF-8 in string", runStart + bad);
                }
                m_scratch += run;
            }
            if (m_scratch.size() > maxBytes) {
                return fail(SerializationErrorCode::LimitExceeded, "string exceeds maxStringBytes", open);
            }
        }
        if (m_scratch.size() > maxBytes) {
            return fail(SerializationErrorCode::LimitExceeded, "string exceeds maxStringBytes", open);
        }
        return std::string_view(m_scratch);
    }

    Status number() {
        const usize start = m_pos;
        bool negative = false;
        if (m_text[m_pos] == '-') {
            negative = true;
            ++m_pos;
        }
        const auto digit = [&](usize i) { return i < m_text.size() && m_text[i] >= '0' && m_text[i] <= '9'; };
        if (!digit(m_pos)) {
            return fail(SerializationErrorCode::InvalidNumber, "expected a digit", m_pos);
        }
        if (m_text[m_pos] == '0') {
            ++m_pos;
            if (digit(m_pos)) {
                return fail(SerializationErrorCode::InvalidNumber, "leading zeros are not allowed", start);
            }
        } else {
            while (digit(m_pos)) {
                ++m_pos;
            }
        }
        bool isFloat = false;
        bool negativeExponent = false;
        if (m_pos < m_text.size() && m_text[m_pos] == '.') {
            isFloat = true;
            ++m_pos;
            if (!digit(m_pos)) {
                return fail(SerializationErrorCode::InvalidNumber, "expected a digit after '.'", m_pos);
            }
            while (digit(m_pos)) {
                ++m_pos;
            }
        }
        if (m_pos < m_text.size() && (m_text[m_pos] == 'e' || m_text[m_pos] == 'E')) {
            isFloat = true;
            ++m_pos;
            if (m_pos < m_text.size() && (m_text[m_pos] == '+' || m_text[m_pos] == '-')) {
                negativeExponent = m_text[m_pos] == '-';
                ++m_pos;
            }
            if (!digit(m_pos)) {
                return fail(SerializationErrorCode::InvalidNumber, "expected a digit in the exponent", m_pos);
            }
            while (digit(m_pos)) {
                ++m_pos;
            }
        }
        const std::string_view text = m_text.substr(start, m_pos - start);
        const char* first = text.data();
        const char* last = text.data() + text.size();
        if (!isFloat) {
            u64 magnitude = 0;
            const auto r = std::from_chars(first + (negative ? 1 : 0), last, magnitude);
            const bool overflow = r.ec == std::errc::result_out_of_range ||
                                  (negative && magnitude > (u64{1} << 63));
            if (!overflow) {
                if (negative) {
                    const i64 v = magnitude == (u64{1} << 63) ? std::numeric_limits<i64>::min()
                                                              : -static_cast<i64>(magnitude);
                    return located(magnitude == 0 ? m_handler.onUInt(0) : m_handler.onInt(v), start);
                }
                return located(m_handler.onUInt(magnitude), start);
            }
            if (m_options.bigIntegers == BigIntegerPolicy::Error) {
                return fail(SerializationErrorCode::OutOfRange,
                            std::format("integer {} does not fit in 64 bits", text), start);
            }
        }
        f64 d = 0;
        const std::errc ec = parseDouble(first, last, d);
        if (ec == std::errc::result_out_of_range) {
            if (!negativeExponent) {
                return fail(SerializationErrorCode::NonFiniteNumber,
                            std::format("number {} is out of the double range", text), start);
            }
            d = negative ? -0.0 : 0.0; // 0 쪽으로 넘침
        } else if (ec != std::errc{}) {
            return fail(SerializationErrorCode::InvalidNumber, "invalid number", start);
        }
        return located(m_handler.onDouble(d), start);
    }

    std::string_view m_text;
    Handler& m_handler;
    const ParseOptions& m_options;
    DeserializationContext& m_ctx;
    const SerializationLimits& m_limits;
    usize m_pos = 0;
    usize m_depth = 0;
    std::string m_scratch;
    std::vector<PathEntry> m_path;
};

// DOM 빌더 (가상 호출 없음)
class DomBuilder {
public:
    DomBuilder(const ParseOptions& options, DeserializationContext& ctx) : m_options(options), m_ctx(ctx) {}

    Status onNull() { return put(Value()); }
    Status onBool(bool v) { return put(Value(v)); }
    Status onInt(i64 v) { return put(Value(v)); }
    Status onUInt(u64 v) { return put(Value(v)); }
    Status onDouble(f64 v) { return put(Value(v)); }
    Status onString(std::string_view s) {
        if (auto a = m_ctx.allocate(s.size()); !a) {
            return a;
        }
        return put(Value(std::string(s)));
    }
    Status onBeginObject() {
        m_stack.push_back(Frame{Value(Object{}), {}, {}});
        return {};
    }
    Status onKey(std::string_view key) {
        if (auto a = m_ctx.allocate(key.size() + sizeof(Member)); !a) {
            return a;
        }
        m_stack.back().key.assign(key);
        return {};
    }
    Status onEndObject(usize) { return pop(); }
    Status onBeginArray() {
        m_stack.push_back(Frame{Value(Array{}), {}, {}});
        return {};
    }
    Status onEndArray(usize) { return pop(); }

    Value take() noexcept { return std::move(m_root); }

private:
    struct Frame {
        Value value;
        std::string key;
        std::unordered_map<std::string, usize> index; // 큰 객체의 키 → 자리
    };

    Status put(Value v) {
        if (auto a = m_ctx.allocate(sizeof(Value)); !a) {
            return a;
        }
        if (m_stack.empty()) {
            m_root = std::move(v);
            return {};
        }
        Frame& top = m_stack.back();
        if (Array* a = top.value.getArray()) {
            a->push_back(std::move(v));
            return {};
        }
        Object& o = *top.value.getObject();
        Value* existing = nullptr;
        if (o.size() < kHashedKeysThreshold) {
            existing = o.find(top.key);
        } else {
            if (top.index.empty()) {
                for (usize i = 0; i < o.size(); ++i) {
                    top.index.emplace(o.at(i).first, i);
                }
            }
            if (const auto it = top.index.find(top.key); it != top.index.end()) {
                existing = &o.at(it->second).second;
            }
        }
        if (existing != nullptr) {
            switch (m_options.duplicateKeys) {
            case DuplicateKeyPolicy::Error:
                return makeError(SerializationErrorCode::DuplicateKey, std::format("duplicate key \"{}\"", top.key));
            case DuplicateKeyPolicy::FirstWins: return {};
            case DuplicateKeyPolicy::LastWins: *existing = std::move(v); return {};
            }
        }
        if (!top.index.empty() || o.size() + 1 >= kHashedKeysThreshold) {
            if (!top.index.empty()) {
                top.index.emplace(top.key, o.size());
            }
        }
        o.appendUnchecked(std::move(top.key), std::move(v));
        return {};
    }

    Status pop() {
        Value v = std::move(m_stack.back().value);
        m_stack.pop_back();
        // 컨테이너 자체의 크기는 put 이 셈한다
        return put(std::move(v));
    }

    const ParseOptions& m_options;
    DeserializationContext& m_ctx;
    std::vector<Frame> m_stack;
    Value m_root;
};

} // namespace

Status parse(std::string_view text, JsonHandler& handler, const ParseOptions& options) {
    DeserializationContext ctx(options.serialization);
    Parser<JsonHandler> parser(text, handler, options, ctx);
    return parser.run();
}

SerializationResult<Value> parse(std::string_view text, const ParseOptions& options) {
    DeserializationContext ctx(options.serialization);
    DomBuilder builder(options, ctx);
    Parser<DomBuilder> parser(text, builder, options, ctx);
    if (auto s = parser.run(); !s) {
        return std::unexpected(std::move(s.error()));
    }
    return builder.take();
}

} // namespace serivexa::json
