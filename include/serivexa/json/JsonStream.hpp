#pragma once
// 스트리밍 JSON (Json 모듈) — 증분 Writer · 청크 기반 Parser · JSON Lines (NDJSON) · 스트림 객체 매핑.
//
// 특징
// - 전체 출력을 메모리에 쌓지 않고 ByteOutputStream 으로 청크 단위 flush (StreamJsonWriter).
// - 전체 입력을 메모리에 올리지 않고 레코드 단위로 처리하는 JSON Lines (JsonLinesReader / JsonLinesWriter).
// - 임의 경계로 분할된 청크를 받아 처리하는 IncrementalJsonParser 및 parseStream / deserializeStream.
// - CancelToken, SerializationLimits (maxInputBytes · maxOutputBytes · maxDepth 등) 준수.
//
// 스레드 안전: 스트리밍 객체 하나는 단일 스레드 전용.

#include <algorithm>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <serivexa/archive/ValueArchive.hpp>
#include <serivexa/base/Stream.hpp>
#include <serivexa/json/Json.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE::json {

// --- 증분 JSON Writer (ByteOutputStream 위 Archive Sink) ---------------------------

class StreamJsonWriter {
public:
    static constexpr bool kNeedsFieldCount = false;
    static constexpr usize kDefaultFlushThreshold = 4096;

    StreamJsonWriter(ByteOutputStream& out, SerializationContext& context, const WriteOptions& options = {},
                     usize flushThreshold = kDefaultFlushThreshold)
        : m_out(out), m_ctx(context), m_options(options), m_flushThreshold(std::max<usize>(flushThreshold, 256)),
          m_writer(m_buf, context, options) {
        m_buf.reserve(m_flushThreshold + 256);
    }

    [[nodiscard]] SerializationContext& context() noexcept { return m_ctx; }

    [[nodiscard]] Status writeNull() { return afterOp(m_writer.writeNull()); }
    [[nodiscard]] Status writeBool(bool v) { return afterOp(m_writer.writeBool(v)); }
    [[nodiscard]] Status writeInt(i64 v) { return afterOp(m_writer.writeInt(v)); }
    [[nodiscard]] Status writeUInt(u64 v) { return afterOp(m_writer.writeUInt(v)); }
    [[nodiscard]] Status writeF32(f32 v) { return afterOp(m_writer.writeF32(v)); }
    [[nodiscard]] Status writeF64(f64 v) { return afterOp(m_writer.writeF64(v)); }
    [[nodiscard]] Status writeString(std::string_view v) { return afterOp(m_writer.writeString(v)); }
    [[nodiscard]] Status writeBinary(std::span<const u8> v) { return afterOp(m_writer.writeBinary(v)); }
    [[nodiscard]] Status beginArray(usize n, ArrayKind kind) { return afterOp(m_writer.beginArray(n, kind)); }
    [[nodiscard]] Status endArray() { return afterOp(m_writer.endArray()); }
    [[nodiscard]] Status beginObject(usize n, ObjectKind kind) { return afterOp(m_writer.beginObject(n, kind)); }
    [[nodiscard]] Status writeKey(std::string_view key) { return afterOp(m_writer.writeKey(key)); }
    [[nodiscard]] Status endObject() { return afterOp(m_writer.endObject()); }

    [[nodiscard]] bool complete() const noexcept { return m_writer.complete(); }
    [[nodiscard]] usize totalBytesWritten() const noexcept { return m_totalWritten + m_buf.size(); }

    // 내부 버퍼를 하부 스트림에 내보낸다.
    [[nodiscard]] Status flush() {
        if (auto c = m_ctx.checkCancelled(); !c) {
            return c;
        }
        if (!m_buf.empty()) {
            const usize n = m_buf.size();
            if (n > m_ctx.limits().maxOutputBytes || m_totalWritten > m_ctx.limits().maxOutputBytes - n) {
                return m_ctx.fail(SerializationErrorCode::LimitExceeded, "stream JSON output exceeds maxOutputBytes");
            }
            if (auto s = writeAll(m_out, m_buf, m_ctx.options().cancel); !s) {
                return s;
            }
            m_totalWritten += n;
            m_buf.clear();
        }
        return m_out.flush();
    }

private:
    Status afterOp(Status s) {
        if (!s) {
            return s;
        }
        if (auto c = m_ctx.checkCancelled(); !c) {
            return c;
        }
        if (m_buf.size() >= m_flushThreshold) {
            const usize n = m_buf.size();
            if (n > m_ctx.limits().maxOutputBytes || m_totalWritten > m_ctx.limits().maxOutputBytes - n) {
                return m_ctx.fail(SerializationErrorCode::LimitExceeded, "stream JSON output exceeds maxOutputBytes");
            }
            if (auto w = writeAll(m_out, m_buf, m_ctx.options().cancel); !w) {
                return w;
            }
            m_totalWritten += n;
            m_buf.clear();
        }
        return {};
    }

    ByteOutputStream& m_out;
    SerializationContext& m_ctx;
    WriteOptions m_options;
    usize m_flushThreshold;
    std::string m_buf;
    JsonWriter m_writer;
    usize m_totalWritten = 0;
};

// 임의의 직렬화 가능 객체를 ByteOutputStream 으로 증분 직렬화한다.
template <class T>
[[nodiscard]] Status serializeStream(ByteOutputStream& out, const T& object, const WriteOptions& options = {}) {
    if (options.sortKeys || options.serialization.deterministic) {
        auto v = toValue(object, options.serialization);
        if (!v) {
            return std::unexpected(std::move(v.error()));
        }
        v->sortKeysRecursive();
        SerializationContext ctx(options.serialization);
        StreamJsonWriter writer(out, ctx, options);
        if (auto s = writeValue(writer, *v); !s) {
            return s;
        }
        return writer.flush();
    }
    SerializationContext ctx(options.serialization);
    StreamJsonWriter writer(out, ctx, options);
    if (auto s = writeValue(writer, object); !s) {
        return s;
    }
    return writer.flush();
}

[[nodiscard]] inline Status writeStream(ByteOutputStream& out, const Value& value, const WriteOptions& options = {}) {
    return serializeStream(out, value, options);
}

// --- 청크 기반 증분 JSON 파서 ------------------------------------------------------

class IncrementalJsonParser {
public:
    explicit IncrementalJsonParser(const ParseOptions& options = {}) : m_options(options) {}

    // 임의 크기의 청크를 공급한다 (UTF-8 멀티바이트 · 숫자 · 문자열 중간 분할 허용).
    [[nodiscard]] Status feed(std::span<const u8> chunk) {
        if (m_options.serialization.cancel.isCancelled()) {
            return makeError(SerializationErrorCode::Cancelled, "incremental JSON parse cancelled");
        }
        const usize limit = m_options.serialization.limits.maxInputBytes;
        if (chunk.size() > limit || m_buffer.size() > limit - chunk.size()) {
            return makeError(SerializationErrorCode::LimitExceeded,
                             std::format("input exceeds maxInputBytes ({})", limit));
        }
        m_buffer.append(reinterpret_cast<const char*>(chunk.data()), chunk.size());
        return {};
    }

    [[nodiscard]] Status feed(std::string_view chunk) {
        return feed(std::span<const u8>(reinterpret_cast<const u8*>(chunk.data()), chunk.size()));
    }

    // 모든 청크 공급이 끝난 뒤 DOM Value 로 완료한다.
    [[nodiscard]] SerializationResult<Value> finish() {
        if (m_options.serialization.cancel.isCancelled()) {
            return makeError(SerializationErrorCode::Cancelled, "incremental JSON parse cancelled");
        }
        auto result = parse(m_buffer, m_options);
        m_buffer.clear();
        return result;
    }

    // 모든 청크 공급이 끝난 뒤 SAX 핸들러로 완료한다.
    [[nodiscard]] Status finish(JsonHandler& handler) {
        if (m_options.serialization.cancel.isCancelled()) {
            return makeError(SerializationErrorCode::Cancelled, "incremental JSON parse cancelled");
        }
        Status s = parse(m_buffer, handler, m_options);
        m_buffer.clear();
        return s;
    }

    void reset() noexcept { m_buffer.clear(); }
    [[nodiscard]] usize bufferedBytes() const noexcept { return m_buffer.size(); }

private:
    ParseOptions m_options;
    std::string m_buffer;
};

// ByteInputStream 에서 청크 단위로 읽어 SAX 핸들러로 파싱한다.
[[nodiscard]] inline Status parseStream(ByteInputStream& in, JsonHandler& handler, const ParseOptions& options = {},
                                        usize chunkSize = 8192) {
    IncrementalJsonParser parser(options);
    std::vector<u8> chunk(std::max<usize>(chunkSize, 64));
    while (true) {
        if (options.serialization.cancel.isCancelled()) {
            return makeError(SerializationErrorCode::Cancelled, "stream JSON parse cancelled");
        }
        auto n = in.read(chunk);
        if (!n) {
            return std::unexpected(std::move(n.error()));
        }
        if (*n == 0) {
            break;
        }
        if (auto s = parser.feed(std::span<const u8>(chunk.data(), *n)); !s) {
            return s;
        }
    }
    return parser.finish(handler);
}

// ByteInputStream 에서 청크 단위로 읽어 DOM Value 로 파싱한다.
[[nodiscard]] inline SerializationResult<Value> parseStream(ByteInputStream& in, const ParseOptions& options = {},
                                                            usize chunkSize = 8192) {
    IncrementalJsonParser parser(options);
    std::vector<u8> chunk(std::max<usize>(chunkSize, 64));
    while (true) {
        if (options.serialization.cancel.isCancelled()) {
            return makeError(SerializationErrorCode::Cancelled, "stream JSON parse cancelled");
        }
        auto n = in.read(chunk);
        if (!n) {
            return std::unexpected(std::move(n.error()));
        }
        if (*n == 0) {
            break;
        }
        if (auto s = parser.feed(std::span<const u8>(chunk.data(), *n)); !s) {
            return std::unexpected(std::move(s.error()));
        }
    }
    return parser.finish();
}

// ByteInputStream 에서 객체 T 로 역직렬화한다.
template <class T>
[[nodiscard]] SerializationResult<T> deserializeStream(ByteInputStream& in, const ParseOptions& options = {},
                                                       usize chunkSize = 8192) {
    static_assert(std::is_default_constructible_v<T>, "deserializeStream<T> needs a default-constructible T");
    auto doc = parseStream(in, options, chunkSize);
    if (!doc) {
        return std::unexpected(std::move(doc.error()));
    }
    T out{};
    if (auto s = fromValue(*doc, out, options.serialization,
                           ValueReadOptions{.allowBorrowedStrings = false,
                                            .acceptBase64Binary = options.acceptBase64Binary});
        !s) {
        return std::unexpected(std::move(s.error()));
    }
    return out;
}

// --- JSON Lines (NDJSON / JSONL) 스트리밍 ------------------------------------------

// 레코드 하나마다 한 줄(Compact JSON + '\n')씩 스트리밍 출력한다.
class JsonLinesWriter {
public:
    explicit JsonLinesWriter(ByteOutputStream& out, const WriteOptions& options = {})
        : m_out(out), m_options(options) {
        m_options.indent = -1; // JSON Lines 는 레코드당 한 줄(Compact)이어야 한다
    }

    template <class T>
    [[nodiscard]] Status writeRecord(const T& object) {
        if (m_options.serialization.cancel.isCancelled()) {
            return makeError(SerializationErrorCode::Cancelled, "JSON Lines write cancelled");
        }
        if (auto s = serializeStream(m_out, object, m_options); !s) {
            return s;
        }
        const u8 nl = static_cast<u8>('\n');
        if (auto s = writeAll(m_out, std::span<const u8>(&nl, 1), m_options.serialization.cancel); !s) {
            return s;
        }
        ++m_recordsWritten;
        return {};
    }

    [[nodiscard]] Status flush() { return m_out.flush(); }
    [[nodiscard]] usize recordsWritten() const noexcept { return m_recordsWritten; }

private:
    ByteOutputStream& m_out;
    WriteOptions m_options;
    usize m_recordsWritten = 0;
};

// ByteInputStream 에서 한 줄씩 읽어 레코드 단위로 파싱한다 (전체 파일을 메모리에 올리지 않는다).
class JsonLinesReader {
public:
    explicit JsonLinesReader(ByteInputStream& in, const ParseOptions& options = {}, usize bufferSize = 8192)
        : m_in(in, bufferSize), m_options(options) {}

    // 다음 JSON 레코드를 Value 로 읽는다. EOF 이면 std::nullopt.
    [[nodiscard]] SerializationResult<std::optional<Value>> nextValue() {
        std::string line;
        while (true) {
            auto hasLine = readLine(line);
            if (!hasLine) {
                return std::unexpected(std::move(hasLine.error()));
            }
            if (!*hasLine) {
                return std::optional<Value>{std::nullopt};
            }
            ++m_lineNumber;
            // 앞뒤 공백만 있는 빈 줄은 건너뛴다
            const usize first = line.find_first_not_of(" \t\r\n");
            if (first == std::string::npos) {
                continue;
            }
            auto parsed = parse(line, m_options);
            if (!parsed) {
                SerializationError e = std::move(parsed.error());
                e.line = m_lineNumber;
                return std::unexpected(std::move(e));
            }
            ++m_recordsRead;
            return std::optional<Value>{std::move(*parsed)};
        }
    }

    // 다음 JSON 레코드를 타입 T 로 역직렬화한다. EOF 이면 std::nullopt.
    template <class T>
    [[nodiscard]] SerializationResult<std::optional<T>> next() {
        static_assert(std::is_default_constructible_v<T>, "JsonLinesReader::next<T> needs a default-constructible T");
        auto v = nextValue();
        if (!v) {
            return std::unexpected(std::move(v.error()));
        }
        if (!v->has_value()) {
            return std::optional<T>{std::nullopt};
        }
        T out{};
        if (auto s = fromValue(**v, out, m_options.serialization,
                               ValueReadOptions{.allowBorrowedStrings = false,
                                                .acceptBase64Binary = m_options.acceptBase64Binary});
            !s) {
            SerializationError e = std::move(s.error());
            e.line = m_lineNumber;
            return std::unexpected(std::move(e));
        }
        return std::optional<T>{std::move(out)};
    }

    [[nodiscard]] u32 currentLine() const noexcept { return m_lineNumber; }
    [[nodiscard]] usize recordsRead() const noexcept { return m_recordsRead; }

private:
    SerializationResult<bool> readLine(std::string& out) {
        out.clear();
        const usize limit = m_options.serialization.limits.maxInputBytes;
        bool anyByte = false;
        u8 ch = 0;
        while (true) {
            if (m_options.serialization.cancel.isCancelled()) {
                return makeError(SerializationErrorCode::Cancelled, "JSON Lines read cancelled");
            }
            auto ok = m_in.readByte(ch);
            if (!ok) {
                return std::unexpected(std::move(ok.error()));
            }
            if (!*ok) {
                return anyByte;
            }
            anyByte = true;
            if (ch == '\n') {
                return true;
            }
            if (ch != '\r') {
                if (out.size() >= limit) {
                    return makeError(SerializationErrorCode::LimitExceeded,
                                     std::format("JSON Lines record exceeds maxInputBytes ({})", limit));
                }
                out.push_back(static_cast<char>(ch));
            }
        }
    }

    BufferedInputStream m_in;
    ParseOptions m_options;
    u32 m_lineNumber = 0;
    usize m_recordsRead = 0;
};

} // namespace serivexa::json
