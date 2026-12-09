#include <serivexa/binary/Binary.hpp>

#include <axiontela/utility/Fnv1a.hpp>

#include <format>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE::binary {

namespace {

constexpr usize kMaxHeaderSize = 4 + 1 + 1 + 10 + 10;

std::unexpected<SerializationError> errAt(SerializationErrorCode code, std::string message, usize offset,
                                          std::string_view source = {}) {
    SerializationError e;
    e.code = code;
    e.message = std::move(message);
    e.byteOffset = offset;
    e.source = std::string(source);
    return std::unexpected<SerializationError>(std::move(e));
}

// varint 를 읽고 최소 길이인지 검사한다 (Axiontela ByteReader 로 읽는다)
SerializationResult<u64> readVarint(axiontela::ByteReader& r, usize base) {
    const usize start = r.position();
    const u64 v = r.varU();
    if (r.error()) {
        return errAt(r.remaining() == 0 ? SerializationErrorCode::UnexpectedEnd : SerializationErrorCode::InvalidValue,
                     "truncated or overlong varint", base + start);
    }
    if (r.position() - start != varintSize(v)) {
        return errAt(SerializationErrorCode::InvalidValue, "non-canonical (overlong) varint", base + start);
    }
    return v;
}

class Decoder {
public:
    Decoder(std::span<const u8> payload, usize base, DeserializationContext& ctx) noexcept
        : m_reader(payload), m_base(base), m_ctx(ctx) {}

    SerializationResult<Value> value() {
        const usize at = offset();
        const u8 t = m_reader.u8v();
        if (m_reader.error()) {
            return fail(SerializationErrorCode::UnexpectedEnd, "unexpected end of data", at);
        }
        switch (static_cast<Tag>(t)) {
        case Tag::Null: return Value();
        case Tag::False: return Value(false);
        case Tag::True: return Value(true);
        case Tag::UInt: {
            auto v = varint();
            if (!v) {
                return std::unexpected(std::move(v.error()));
            }
            return Value(*v);
        }
        case Tag::NegInt: {
            auto v = varint();
            if (!v) {
                return std::unexpected(std::move(v.error()));
            }
            if (*v > static_cast<u64>(std::numeric_limits<i64>::max())) {
                return fail(SerializationErrorCode::OutOfRange, "negative integer below i64 minimum", at);
            }
            return Value(-1 - static_cast<i64>(*v));
        }
        case Tag::F64: {
            const f64 d = m_reader.f64le();
            if (m_reader.error()) {
                return fail(SerializationErrorCode::UnexpectedEnd, "truncated f64", at);
            }
            return Value(d);
        }
        case Tag::F32: {
            const f32 f = m_reader.f32le();
            if (m_reader.error()) {
                return fail(SerializationErrorCode::UnexpectedEnd, "truncated f32", at);
            }
            return Value(static_cast<f64>(f));
        }
        case Tag::String: {
            auto s = bytes(m_ctx.limits().maxStringBytes, "string", "maxStringBytes");
            if (!s) {
                return std::unexpected(std::move(s.error()));
            }
            const std::string_view sv(reinterpret_cast<const char*>(s->data()), s->size()); // NOLINT
            if (const usize bad = findInvalidUtf8(sv); bad != kUtf8Valid) {
                return fail(SerializationErrorCode::InvalidUtf8, "string is not valid UTF-8",
                            offset() - s->size() + bad);
            }
            return Value(std::string(sv));
        }
        case Tag::Binary: {
            auto b = bytes(m_ctx.limits().maxBinaryBytes, "binary value", "maxBinaryBytes");
            if (!b) {
                return std::unexpected(std::move(b.error()));
            }
            return Value::binary(*b);
        }
        case Tag::Array: return array(at);
        case Tag::Object: return object(at);
        }
        return fail(SerializationErrorCode::InvalidValue, std::format("unknown tag 0x{:02x}", t), at);
    }

    [[nodiscard]] bool atEnd() const noexcept { return m_reader.atEnd(); }
    [[nodiscard]] usize offset() const noexcept { return m_base + m_reader.position(); }

private:
    std::unexpected<SerializationError> fail(SerializationErrorCode code, std::string message, usize at) const {
        SerializationError e;
        e.code = code;
        e.message = std::move(message);
        e.byteOffset = at;
        return std::unexpected(m_ctx.annotate(std::move(e)));
    }

    SerializationResult<u64> varint() {
        auto v = readVarint(m_reader, m_base);
        if (!v) {
            return std::unexpected(m_ctx.annotate(std::move(v.error())));
        }
        return v;
    }

    SerializationResult<std::span<const u8>> bytes(usize limit, std::string_view what, std::string_view limitName) {
        const usize at = offset();
        auto n = varint();
        if (!n) {
            return std::unexpected(std::move(n.error()));
        }
        if (*n > limit) {
            return fail(SerializationErrorCode::LimitExceeded, std::format("{} of {} bytes exceeds {}", what, *n,
                                                                           limitName), at);
        }
        if (*n > m_reader.remaining()) {
            return fail(SerializationErrorCode::UnexpectedEnd,
                        std::format("{} length {} exceeds remaining {} bytes", what, *n, m_reader.remaining()), at);
        }
        if (auto s = m_ctx.allocate(static_cast<usize>(*n)); !s) {
            return std::unexpected(std::move(s.error()));
        }
        const u8* p = m_reader.take(static_cast<usize>(*n));
        return std::span<const u8>(p, static_cast<usize>(*n));
    }

    SerializationResult<Value> array(usize at) {
        DepthGuard guard(m_ctx);
        if (!guard.status()) {
            return std::unexpected(std::move(guard.status().error()));
        }
        auto n = varint();
        if (!n) {
            return std::unexpected(std::move(n.error()));
        }
        if (*n > m_ctx.limits().maxArrayElements) {
            return fail(SerializationErrorCode::LimitExceeded, std::format("array of {} elements exceeds limit", *n),
                        at);
        }
        if (*n > m_reader.remaining()) { // 원소마다 최소 1 바이트
            return fail(SerializationErrorCode::UnexpectedEnd, "array count exceeds remaining data", at);
        }
        const usize count = static_cast<usize>(*n);
        if (auto s = m_ctx.allocate(count * sizeof(Value)); !s) {
            return std::unexpected(std::move(s.error()));
        }
        Array a;
        a.reserve(count);
        for (usize i = 0; i < count; ++i) {
            m_ctx.path().pushIndex(i);
            auto e = value();
            m_ctx.path().pop();
            if (!e) {
                return e;
            }
            a.push_back(std::move(*e));
        }
        return Value(std::move(a));
    }

    SerializationResult<Value> object(usize at) {
        DepthGuard guard(m_ctx);
        if (!guard.status()) {
            return std::unexpected(std::move(guard.status().error()));
        }
        auto n = varint();
        if (!n) {
            return std::unexpected(std::move(n.error()));
        }
        if (*n > m_ctx.limits().maxObjectMembers) {
            return fail(SerializationErrorCode::LimitExceeded, std::format("object of {} members exceeds limit", *n),
                        at);
        }
        if (*n > m_reader.remaining() / 2) { // 멤버마다 최소 2 바이트 (빈 키 + 값)
            return fail(SerializationErrorCode::UnexpectedEnd, "object member count exceeds remaining data", at);
        }
        const usize count = static_cast<usize>(*n);
        if (auto s = m_ctx.allocate(count * sizeof(Member)); !s) {
            return std::unexpected(std::move(s.error()));
        }
        Object o;
        o.reserve(count);
        for (usize i = 0; i < count; ++i) {
            const usize keyAt = offset();
            auto k = bytes(m_ctx.limits().maxStringBytes, "key", "maxStringBytes");
            if (!k) {
                return std::unexpected(std::move(k.error()));
            }
            std::string key(reinterpret_cast<const char*>(k->data()), k->size()); // NOLINT
            if (findInvalidUtf8(key) != kUtf8Valid) {
                return fail(SerializationErrorCode::InvalidUtf8, "key is not valid UTF-8", keyAt);
            }
            m_ctx.path().pushKey(key);
            auto v = value();
            if (!v) {
                m_ctx.path().pop();
                return v;
            }
            auto inserted = o.insert(std::move(key), std::move(*v));
            if (!inserted) {
                auto e = fail(SerializationErrorCode::DuplicateKey, inserted.error().message, keyAt);
                m_ctx.path().pop();
                return e;
            }
            m_ctx.path().pop();
        }
        return Value(std::move(o));
    }

    axiontela::ByteReader m_reader;
    usize m_base;
    DeserializationContext& m_ctx;
};

} // namespace

SerializationResult<Header> readHeader(std::span<const u8> bytes) {
    if (bytes.size() < 4 || std::string_view(reinterpret_cast<const char*>(bytes.data()), 4) != kMagic) { // NOLINT
        return errAt(SerializationErrorCode::InvalidHeader, "missing SVXB magic", 0);
    }
    axiontela::ByteReader r(bytes);
    (void)r.take(4);
    Header h;
    h.formatVersion = r.u8v();
    h.flags = r.u8v();
    if (r.error()) {
        return errAt(SerializationErrorCode::UnexpectedEnd, "truncated header", r.position());
    }
    if (h.formatVersion != kFormatVersion) {
        return errAt(SerializationErrorCode::VersionMismatch,
                     std::format("unsupported SVXB format version {} (supported: {})", h.formatVersion, kFormatVersion),
                     4);
    }
    if ((h.flags & ~kKnownFlags) != 0) {
        return errAt(SerializationErrorCode::InvalidHeader, std::format("unknown header flags 0x{:02x}", h.flags), 5);
    }
    auto dv = readVarint(r, 0);
    if (!dv) {
        return std::unexpected(std::move(dv.error()));
    }
    if (*dv > std::numeric_limits<u32>::max()) {
        return errAt(SerializationErrorCode::OutOfRange, "data version exceeds u32", 6);
    }
    h.dataVersion = DataVersion{static_cast<u32>(*dv)};
    const usize lenAt = r.position();
    auto len = readVarint(r, 0);
    if (!len) {
        return std::unexpected(std::move(len.error()));
    }
    h.payloadOffset = r.position();
    const usize trailer = (h.flags & kFlagChecksum) != 0 ? 8 : 0;
    if (*len > r.remaining() || r.remaining() - static_cast<usize>(*len) < trailer) {
        return errAt(SerializationErrorCode::UnexpectedEnd,
                     std::format("payload length {} exceeds the data ({} bytes left)", *len, r.remaining()), lenAt);
    }
    h.payloadSize = static_cast<usize>(*len);
    if (r.remaining() - h.payloadSize != trailer) {
        return errAt(SerializationErrorCode::TrailingData, "bytes after the SVXB frame",
                     h.payloadOffset + h.payloadSize + trailer);
    }
    return h;
}

Status finishFrame(std::vector<u8>& out, usize payloadStart, const WriteOptions& options) {
    if (!options.header) {
        return {};
    }
    const usize payloadSize = out.size() - payloadStart;
    std::vector<u8> header;
    header.reserve(kMaxHeaderSize);
    axiontela::ByteWriter w(header);
    w.bytes(kMagic.data(), kMagic.size());
    w.u8v(kFormatVersion);
    w.u8v(options.checksum ? kFlagChecksum : 0);
    w.varU(options.dataVersion.value);
    w.varU(payloadSize);
    if (options.checksum) {
        const u64 h = axiontela::fnv1a64(std::span<const u8>(out.data() + payloadStart, payloadSize));
        axiontela::ByteWriter tail(out);
        tail.fixed64(h);
    }
    out.insert(out.begin() + static_cast<std::ptrdiff_t>(payloadStart), header.begin(), header.end());
    if (out.size() - payloadStart > options.serialization.limits.maxOutputBytes) {
        out.resize(payloadStart);
        return makeError(SerializationErrorCode::LimitExceeded, "output exceeds maxOutputBytes");
    }
    return {};
}

SerializationResult<std::vector<u8>> encode(const Value& value, const WriteOptions& options) {
    std::vector<u8> out;
    SerializationContext ctx(options.serialization);
    BinarySink sink(out, ctx);
    Status s;
    if (options.sortKeys || options.serialization.deterministic) {
        Value sorted = value;
        sorted.sortKeysRecursive();
        s = writeValue(sink, sorted);
    } else {
        s = writeValue(sink, value);
    }
    if (!s) {
        return std::unexpected(std::move(s.error()));
    }
    if (auto f = finishFrame(out, 0, options); !f) {
        return std::unexpected(std::move(f.error()));
    }
    return out;
}

SerializationResult<Decoded> decode(std::span<const u8> bytes, const ReadOptions& options) {
    const auto& limits = options.serialization.limits;
    const std::string_view source = options.serialization.source;
    if (bytes.size() > limits.maxInputBytes) {
        return errAt(SerializationErrorCode::LimitExceeded,
                     std::format("input of {} bytes exceeds maxInputBytes", bytes.size()), 0, source);
    }
    Decoded result;
    std::span<const u8> payload = bytes;
    usize base = 0;
    if (options.header) {
        auto h = readHeader(bytes);
        if (!h) {
            h.error().source = std::string(source);
            return std::unexpected(std::move(h.error()));
        }
        result.dataVersion = h->dataVersion;
        payload = bytes.subspan(h->payloadOffset, h->payloadSize);
        base = h->payloadOffset;
        if ((h->flags & kFlagChecksum) != 0) {
            const u64 expected = loadLE<u64>(bytes.data() + h->payloadOffset + h->payloadSize);
            if (axiontela::fnv1a64(payload) != expected) {
                return errAt(SerializationErrorCode::ChecksumMismatch, "payload checksum mismatch",
                             h->payloadOffset + h->payloadSize, source);
            }
        } else if (options.requireChecksum) {
            return errAt(SerializationErrorCode::InvalidHeader, "checksum required but not present", 5, source);
        }
    }
    DeserializationContext ctx(options.serialization);
    Decoder d(payload, base, ctx);
    auto v = d.value();
    if (!v) {
        return std::unexpected(std::move(v.error()));
    }
    if (!d.atEnd()) {
        return errAt(SerializationErrorCode::TrailingData, "bytes after the value", d.offset(), source);
    }
    result.value = std::move(*v);
    return result;
}

} // namespace serivexa::binary
