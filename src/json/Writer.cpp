// JSON 출력 — nlohmann::json 3.x dump() 와 같은 바이트 (실수 형식은 nlohmann dtoa_impl::format_buffer 규칙).
#include <serivexa/base/Base64.hpp>
#include <serivexa/base/Utf8.hpp>
#include <serivexa/json/JsonWriter.hpp>

#include "Grisu2.inl"

#include <charconv>
#include <cmath>
#include <cstring>
#include <format>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE::json {

namespace {

constexpr int kFormatMinExp = -4; // nlohmann: 10^-5 이하는 지수 표기
constexpr int kFormatMaxExp = 15; // std::numeric_limits<double>::digits10

void appendExponent(std::string& out, int e) {
    if (e < 0) {
        out += '-';
        e = -e;
    } else {
        out += '+';
    }
    if (e < 10) {
        out += '0'; // printf("%g") 와 같이 적어도 두 자리
    }
    char buf[16];
    const auto r = std::to_chars(buf, buf + sizeof(buf), e);
    out.append(buf, static_cast<usize>(r.ptr - buf));
}

constexpr char kHex[] = "0123456789abcdef";

void appendU4(std::string& out, u32 v) {
    out += "\\u";
    out += kHex[(v >> 12) & 0xF];
    out += kHex[(v >> 8) & 0xF];
    out += kHex[(v >> 4) & 0xF];
    out += kHex[v & 0xF];
}

} // namespace

void appendDouble(std::string& out, f64 value, DoubleFormat format) {
    if (!std::isfinite(value)) {
        return;
    }
    if (value == 0.0) {
        out += std::signbit(value) ? "-0.0" : "0.0";
        return;
    }
    char digits[32];
    int k = 0; // 자릿수
    int n = 0; // 소수점 위치 (자릿수 시작 기준): value = 0.digits × 10^n
    if (format == DoubleFormat::NlohmannCompatible) {
        // nlohmann::json 과 같은 Grisu2 자릿수 (왕복은 보장, 최단은 아닐 수 있다)
        if (std::signbit(value)) {
            out += '-';
            value = -value;
        }
        int decimalExponent = 0;
        detail::grisu::grisu2(digits, k, decimalExponent, value);
        n = k + decimalExponent;
    } else {
        // 가장 짧은 왕복 표기 (std::to_chars) 를 과학 표기로 받아 자릿수 · 지수로 나눈다: d.ddde±X
        char buf[64];
        const auto r = std::to_chars(buf, buf + sizeof(buf), value, std::chars_format::scientific);
        std::string_view sci(buf, static_cast<usize>(r.ptr - buf));
        if (sci.front() == '-') {
            out += '-';
            sci.remove_prefix(1);
        }
        const usize ePos = sci.find('e');
        for (const char c : sci.substr(0, ePos)) {
            if (c != '.') {
                digits[k++] = c;
            }
        }
        int exp10 = 0;
        std::from_chars(sci.data() + ePos + 1 + (sci[ePos + 1] == '+' ? 1 : 0), sci.data() + sci.size(), exp10);
        n = exp10 + 1;
    }
    const std::string_view dview(digits, static_cast<usize>(k));

    if (k <= n && n <= kFormatMaxExp) {
        // digits[000].0
        out += dview;
        out.append(static_cast<usize>(n - k), '0');
        out += ".0";
    } else if (0 < n && n <= kFormatMaxExp) {
        // dig.its
        out.append(dview.substr(0, static_cast<usize>(n)));
        out += '.';
        out.append(dview.substr(static_cast<usize>(n)));
    } else if (kFormatMinExp < n && n <= 0) {
        // 0.[000]digits
        out += "0.";
        out.append(static_cast<usize>(-n), '0');
        out += dview;
    } else {
        // d[.igits]e±XX
        out += dview[0];
        if (k > 1) {
            out += '.';
            out.append(dview.substr(1));
        }
        out += 'e';
        appendExponent(out, n - 1);
    }
}

Status appendQuoted(std::string& out, std::string_view text, bool ensureAscii) {
    if (const usize bad = findInvalidUtf8(text); bad != kUtf8Valid) {
        return makeErrorAt(SerializationErrorCode::InvalidUtf8, std::format("string has invalid UTF-8 at byte {}", bad),
                           bad);
    }
    out += '"';
    usize runStart = 0;
    const auto flush = [&](usize end) {
        if (end > runStart) {
            out.append(text.data() + runStart, end - runStart);
        }
    };
    for (usize i = 0; i < text.size();) {
        const auto c = static_cast<unsigned char>(text[i]);
        const char* esc = nullptr;
        switch (c) {
        case '"': esc = "\\\""; break;
        case '\\': esc = "\\\\"; break;
        case '\b': esc = "\\b"; break;
        case '\f': esc = "\\f"; break;
        case '\n': esc = "\\n"; break;
        case '\r': esc = "\\r"; break;
        case '\t': esc = "\\t"; break;
        default: break;
        }
        if (esc != nullptr) {
            flush(i);
            out += esc;
            runStart = ++i;
        } else if (c < 0x20 || (c == 0x7F && ensureAscii)) { // nlohmann: ensure_ascii 는 DEL 도 007f
            flush(i);
            appendU4(out, c);
            runStart = ++i;
        } else if (c >= 0x80 && ensureAscii) {
            flush(i);
            usize pos = i;
            const char32_t cp = axiontela::utf8::decodeNext(text, pos);
            if (cp >= 0x10000) {
                const u32 v = static_cast<u32>(cp) - 0x10000;
                appendU4(out, 0xD800 + (v >> 10));
                appendU4(out, 0xDC00 + (v & 0x3FF));
            } else {
                appendU4(out, static_cast<u32>(cp));
            }
            i = pos;
            runStart = i;
        } else {
            ++i;
        }
    }
    flush(text.size());
    out += '"';
    return {};
}

// --- JsonWriter ------------------------------------------------------------------

void JsonWriter::newline(usize depth) {
    m_out += '\n';
    m_out.append(depth * static_cast<usize>(m_options.indent), m_options.indentChar);
}

Status JsonWriter::checkOutput() {
    if (m_out.size() > m_ctx.limits().maxOutputBytes) {
        return m_ctx.fail(SerializationErrorCode::LimitExceeded, "output exceeds maxOutputBytes");
    }
    return {};
}

Status JsonWriter::beforeValue() {
    if (m_stack.empty()) {
        if (m_values > 0) {
            return m_ctx.fail(SerializationErrorCode::InvalidArgument, "a JSON document has exactly one top-level value");
        }
        ++m_values;
        return checkOutput();
    }
    Frame& top = m_stack.back();
    if (top.object) {
        if (!m_afterKey) {
            return m_ctx.fail(SerializationErrorCode::InvalidArgument, "object member value without a key");
        }
        m_afterKey = false;
        return checkOutput();
    }
    if (top.count > 0) {
        m_out += ',';
    }
    if (m_options.indent >= 0) {
        newline(m_stack.size());
    }
    ++top.count;
    return checkOutput();
}

Status JsonWriter::writeNull() {
    if (auto s = beforeValue(); !s) {
        return s;
    }
    m_out += "null";
    return checkOutput();
}

Status JsonWriter::writeBool(bool v) {
    if (auto s = beforeValue(); !s) {
        return s;
    }
    m_out += v ? "true" : "false";
    return checkOutput();
}

Status JsonWriter::writeInt(i64 v) {
    if (auto s = beforeValue(); !s) {
        return s;
    }
    char buf[24];
    const auto r = std::to_chars(buf, buf + sizeof(buf), v);
    m_out.append(buf, r.ptr);
    return checkOutput();
}

Status JsonWriter::writeUInt(u64 v) {
    if (auto s = beforeValue(); !s) {
        return s;
    }
    char buf[24];
    const auto r = std::to_chars(buf, buf + sizeof(buf), v);
    m_out.append(buf, r.ptr);
    return checkOutput();
}

Status JsonWriter::writeF64(f64 v) {
    if (!std::isfinite(v) && m_options.nonFinite == NonFinitePolicy::Error) {
        return m_ctx.fail(SerializationErrorCode::NonFiniteNumber, "NaN and infinity cannot be represented in JSON");
    }
    if (auto s = beforeValue(); !s) {
        return s;
    }
    if (!std::isfinite(v)) {
        m_out += "null";
    } else {
        appendDouble(m_out, v, m_options.doubleFormat);
    }
    return checkOutput();
}

Status JsonWriter::writeString(std::string_view v) {
    if (auto s = beforeValue(); !s) {
        return s;
    }
    if (auto s = appendQuoted(m_out, v, m_options.ensureAscii); !s) {
        return std::unexpected(m_ctx.annotate(std::move(s.error())));
    }
    return checkOutput();
}

Status JsonWriter::writeBinary(std::span<const u8> v) {
    if (m_options.binary == BinaryPolicy::Error) {
        return m_ctx.fail(SerializationErrorCode::Unsupported,
                          "JSON has no binary type (set WriteOptions::binary = Base64String to encode explicitly)");
    }
    if (auto s = beforeValue(); !s) {
        return s;
    }
    m_out += '"';
    appendBase64(m_out, v);
    m_out += '"';
    return checkOutput();
}

Status JsonWriter::beginArray(usize, ArrayKind) {
    if (auto s = beforeValue(); !s) {
        return s;
    }
    m_out += '[';
    m_stack.push_back(Frame{false, 0});
    return checkOutput();
}

Status JsonWriter::endArray() {
    if (m_stack.empty() || m_stack.back().object) {
        return m_ctx.fail(SerializationErrorCode::InvalidArgument, "endArray without beginArray");
    }
    const usize count = m_stack.back().count;
    m_stack.pop_back();
    if (m_options.indent >= 0 && count > 0) {
        newline(m_stack.size());
    }
    m_out += ']';
    return checkOutput();
}

Status JsonWriter::beginObject(usize, ObjectKind) {
    if (auto s = beforeValue(); !s) {
        return s;
    }
    m_out += '{';
    m_stack.push_back(Frame{true, 0});
    return checkOutput();
}

Status JsonWriter::writeKey(std::string_view key) {
    if (m_stack.empty() || !m_stack.back().object || m_afterKey) {
        return m_ctx.fail(SerializationErrorCode::InvalidArgument, "writeKey outside an object");
    }
    Frame& top = m_stack.back();
    if (top.count > 0) {
        m_out += ',';
    }
    if (m_options.indent >= 0) {
        newline(m_stack.size());
    }
    ++top.count;
    if (auto s = appendQuoted(m_out, key, m_options.ensureAscii); !s) {
        return std::unexpected(m_ctx.annotate(std::move(s.error())));
    }
    m_out += m_options.indent >= 0 ? ": " : ":";
    m_afterKey = true;
    return checkOutput();
}

Status JsonWriter::endObject() {
    if (m_stack.empty() || !m_stack.back().object || m_afterKey) {
        return m_ctx.fail(SerializationErrorCode::InvalidArgument, "endObject without beginObject");
    }
    const usize count = m_stack.back().count;
    m_stack.pop_back();
    if (m_options.indent >= 0 && count > 0) {
        newline(m_stack.size());
    }
    m_out += '}';
    return checkOutput();
}

Status writeTo(std::string& out, const Value& value, const WriteOptions& options) {
    const usize start = out.size();
    SerializationContext ctx(options.serialization);
    JsonWriter writer(out, ctx, options);
    Status s;
    if (options.sortKeys || options.serialization.deterministic) {
        Value sorted = value;
        sorted.sortKeysRecursive();
        s = writeValue(writer, sorted);
    } else {
        s = writeValue(writer, value);
    }
    if (!s) {
        out.resize(start);
    }
    return s;
}

SerializationResult<std::string> write(const Value& value, const WriteOptions& options) {
    std::string out;
    if (auto s = writeTo(out, value, options); !s) {
        return std::unexpected(std::move(s.error()));
    }
    return out;
}

} // namespace serivexa::json
