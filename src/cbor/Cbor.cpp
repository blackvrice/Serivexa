// RFC 8949 CBOR 인코더 · 디코더 구현 (Cbor 모듈, v0.3.0).

#include <serivexa/cbor/Cbor.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include <serivexa/base/Utf8.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE::cbor {

namespace {

constexpr u8 kMajorUnsigned = 0u;
constexpr u8 kMajorNegative = 1u;
constexpr u8 kMajorBytes = 2u;
constexpr u8 kMajorText = 3u;
constexpr u8 kMajorArray = 4u;
constexpr u8 kMajorMap = 5u;
constexpr u8 kMajorSimple = 7u;

constexpr u8 kSimpleFalse = 20u;
constexpr u8 kSimpleTrue = 21u;
constexpr u8 kSimpleNull = 22u;
constexpr u8 kFloat16 = 25u;
constexpr u8 kFloat32 = 26u;
constexpr u8 kFloat64 = 27u;

struct Encoder {
    std::vector<u8>& out;
    const WriteOptions& opts;

    Status checkBudget(usize addBytes) const {
        if (opts.base.cancel.isCancelled()) {
            return makeError(SerializationErrorCode::Cancelled, "cbor::encode: cancelled");
        }
        if (out.size() > opts.base.limits.maxOutputBytes || addBytes > opts.base.limits.maxOutputBytes - out.size()) {
            return makeError(SerializationErrorCode::LimitExceeded, "cbor::encode: maxOutputBytes exceeded");
        }
        return {};
    }

    Status writeHead(u8 major, u64 arg) {
        const u8 hi = static_cast<u8>(major << 5);
        if (arg < 24u) {
            if (auto st = checkBudget(1); !st) return st;
            out.push_back(static_cast<u8>(hi | static_cast<u8>(arg)));
        } else if (arg <= 0xFFu) {
            if (auto st = checkBudget(2); !st) return st;
            out.push_back(static_cast<u8>(hi | 24u));
            out.push_back(static_cast<u8>(arg));
        } else if (arg <= 0xFFFFu) {
            if (auto st = checkBudget(3); !st) return st;
            out.push_back(static_cast<u8>(hi | 25u));
            out.push_back(static_cast<u8>((arg >> 8) & 0xFFu));
            out.push_back(static_cast<u8>(arg & 0xFFu));
        } else if (arg <= 0xFFFFFFFFu) {
            if (auto st = checkBudget(5); !st) return st;
            out.push_back(static_cast<u8>(hi | 26u));
            for (int shift = 24; shift >= 0; shift -= 8) {
                out.push_back(static_cast<u8>((arg >> shift) & 0xFFu));
            }
        } else {
            if (auto st = checkBudget(9); !st) return st;
            out.push_back(static_cast<u8>(hi | 27u));
            for (int shift = 56; shift >= 0; shift -= 8) {
                out.push_back(static_cast<u8>((arg >> shift) & 0xFFu));
            }
        }
        return {};
    }

    Status writeValue(const Value& v, usize depth) {
        if (depth > opts.base.limits.maxDepth) {
            return makeError(SerializationErrorCode::LimitExceeded, "cbor::encode: maxDepth exceeded");
        }
        if (opts.base.cancel.isCancelled()) {
            return makeError(SerializationErrorCode::Cancelled, "cbor::encode: cancelled");
        }

        switch (v.type()) {
        case ValueType::Null:
            return writeHead(kMajorSimple, kSimpleNull);
        case ValueType::Bool:
            return writeHead(kMajorSimple, v.asBool().value() ? kSimpleTrue : kSimpleFalse);
        case ValueType::UInt:
            return writeHead(kMajorUnsigned, v.asUInt().value());
        case ValueType::Int: {
            const i64 n = v.asInt().value();
            if (n >= 0) {
                return writeHead(kMajorUnsigned, static_cast<u64>(n));
            }
            // RFC 8949: 음수 n 의 인수는 (-1 - n) — INT64_MIN 도 오버플로 없이 계산
            const u64 negArg = static_cast<u64>(-(n + 1));
            return writeHead(kMajorNegative, negArg);
        }
        case ValueType::Float: {
            const f64 d = v.asDouble().value();
            if (!std::isfinite(d) && !opts.allowNonFinite) {
                return makeError(SerializationErrorCode::NonFiniteNumber, "cbor::encode: non-finite float rejected");
            }
            if (auto st = checkBudget(9); !st) return st;
            out.push_back(static_cast<u8>((kMajorSimple << 5) | kFloat64));
            const u64 bits = std::bit_cast<u64>(d);
            for (int shift = 56; shift >= 0; shift -= 8) {
                out.push_back(static_cast<u8>((bits >> shift) & 0xFFu));
            }
            return {};
        }
        case ValueType::Binary: {
            const auto& bytes = *v.getBinary();
            if (bytes.size() > opts.base.limits.maxBinaryBytes) {
                return makeError(SerializationErrorCode::LimitExceeded, "cbor::encode: maxBinaryBytes exceeded");
            }
            if (auto st = writeHead(kMajorBytes, bytes.size()); !st) return st;
            if (auto st = checkBudget(bytes.size()); !st) return st;
            out.insert(out.end(), bytes.begin(), bytes.end());
            return {};
        }
        case ValueType::String: {
            const auto& str = *v.getString();
            if (str.size() > opts.base.limits.maxStringBytes) {
                return makeError(SerializationErrorCode::LimitExceeded, "cbor::encode: maxStringBytes exceeded");
            }
            if (auto st = writeHead(kMajorText, str.size()); !st) return st;
            if (auto st = checkBudget(str.size()); !st) return st;
            const auto* p = reinterpret_cast<const u8*>(str.data());
            out.insert(out.end(), p, p + str.size());
            return {};
        }
        case ValueType::Array: {
            const auto& arr = *v.getArray();
            if (arr.size() > opts.base.limits.maxArrayElements) {
                return makeError(SerializationErrorCode::LimitExceeded, "cbor::encode: maxArrayElements exceeded");
            }
            if (auto st = writeHead(kMajorArray, arr.size()); !st) return st;
            for (const auto& elem : arr) {
                if (auto st = writeValue(elem, depth + 1); !st) return st;
            }
            return {};
        }
        case ValueType::Object: {
            const auto& obj = *v.getObject();
            if (obj.size() > opts.base.limits.maxObjectMembers) {
                return makeError(SerializationErrorCode::LimitExceeded, "cbor::encode: maxObjectMembers exceeded");
            }
            if (auto st = writeHead(kMajorMap, obj.size()); !st) return st;
            if (opts.sortKeys || opts.base.deterministic) {
                std::vector<const Member*> sorted;
                sorted.reserve(obj.size());
                for (const auto& m : obj) {
                    sorted.push_back(&m);
                }
                std::sort(sorted.begin(), sorted.end(),
                          [](const Member* a, const Member* b) { return a->first < b->first; });
                for (const Member* m : sorted) {
                    if (auto st = writeHead(kMajorText, m->first.size()); !st) return st;
                    if (auto st = checkBudget(m->first.size()); !st) return st;
                    const auto* p = reinterpret_cast<const u8*>(m->first.data());
                    out.insert(out.end(), p, p + m->first.size());
                    if (auto st = writeValue(m->second, depth + 1); !st) return st;
                }
            } else {
                for (const auto& [k, val] : obj) {
                    if (auto st = writeHead(kMajorText, k.size()); !st) return st;
                    if (auto st = checkBudget(k.size()); !st) return st;
                    const auto* p = reinterpret_cast<const u8*>(k.data());
                    out.insert(out.end(), p, p + k.size());
                    if (auto st = writeValue(val, depth + 1); !st) return st;
                }
            }
            return {};
        }
        }
        return makeError(SerializationErrorCode::Unsupported, "cbor::encode: unsupported value type");
    }
};

struct Decoder {
    std::span<const u8> data;
    const ReadOptions& opts;
    usize pos = 0;

    SerializationError err(SerializationErrorCode code, std::string msg) const {
        SerializationError e;
        e.code = code;
        e.message = std::move(msg);
        e.byteOffset = pos;
        return e;
    }

    SerializationResult<u8> readU8() {
        if (pos >= data.size()) {
            return std::unexpected(err(SerializationErrorCode::UnexpectedEnd, "cbor::decode: unexpected end of input"));
        }
        return data[pos++];
    }

    SerializationResult<u64> readBigEndian(usize count) {
        if (count > data.size() - pos) {
            return std::unexpected(err(SerializationErrorCode::UnexpectedEnd, "cbor::decode: truncated argument"));
        }
        u64 val = 0;
        for (usize i = 0; i < count; ++i) {
            val = (val << 8) | data[pos++];
        }
        return val;
    }

    SerializationResult<u64> readArgument(u8 ai) {
        if (ai < 24u) {
            return static_cast<u64>(ai);
        }
        if (ai == 24u) return readBigEndian(1);
        if (ai == 25u) return readBigEndian(2);
        if (ai == 26u) return readBigEndian(4);
        if (ai == 27u) return readBigEndian(8);
        return std::unexpected(err(SerializationErrorCode::Unsupported, "cbor::decode: indefinite length not supported"));
    }

    // IEEE 754 binary16 (half-precision) -> f64 변환
    static f64 decodeHalf(u16 half) noexcept {
        const u32 sign = (half >> 15) & 1u;
        const u32 exp = (half >> 10) & 0x1Fu;
        const u32 mant = half & 0x3FFu;
        f64 val = 0.0;
        if (exp == 0) {
            val = std::ldexp(static_cast<f64>(mant), -24);
        } else if (exp == 31) {
            val = (mant == 0) ? std::numeric_limits<f64>::infinity() : std::numeric_limits<f64>::quiet_NaN();
        } else {
            val = std::ldexp(static_cast<f64>(mant + 1024u), static_cast<int>(exp) - 25);
        }
        return sign ? -val : val;
    }

    SerializationResult<Value> readValue(usize depth) {
        if (depth > opts.base.limits.maxDepth) {
            return std::unexpected(err(SerializationErrorCode::LimitExceeded, "cbor::decode: maxDepth exceeded"));
        }
        if (opts.base.cancel.isCancelled()) {
            return std::unexpected(err(SerializationErrorCode::Cancelled, "cbor::decode: cancelled"));
        }

        auto ib = readU8();
        if (!ib) return std::unexpected(ib.error());
        const u8 major = static_cast<u8>(*ib >> 5);
        const u8 ai = static_cast<u8>(*ib & 0x1Fu);

        switch (major) {
        case kMajorUnsigned: {
            auto arg = readArgument(ai);
            if (!arg) return std::unexpected(arg.error());
            return Value(*arg);
        }
        case kMajorNegative: {
            auto arg = readArgument(ai);
            if (!arg) return std::unexpected(arg.error());
            if (*arg > static_cast<u64>(std::numeric_limits<i64>::max())) {
                return std::unexpected(err(SerializationErrorCode::OutOfRange, "cbor::decode: negative integer underflow"));
            }
            const i64 val = -1 - static_cast<i64>(*arg);
            return Value(val);
        }
        case kMajorBytes: {
            auto len = readArgument(ai);
            if (!len) return std::unexpected(len.error());
            if (*len > opts.base.limits.maxBinaryBytes) {
                return std::unexpected(err(SerializationErrorCode::LimitExceeded, "cbor::decode: maxBinaryBytes exceeded"));
            }
            if (*len > data.size() - pos) {
                return std::unexpected(err(SerializationErrorCode::UnexpectedEnd, "cbor::decode: truncated byte string"));
            }
            Bytes b(data.begin() + static_cast<std::ptrdiff_t>(pos),
                    data.begin() + static_cast<std::ptrdiff_t>(pos + static_cast<usize>(*len)));
            pos += static_cast<usize>(*len);
            return Value(std::move(b));
        }
        case kMajorText: {
            auto len = readArgument(ai);
            if (!len) return std::unexpected(len.error());
            if (*len > opts.base.limits.maxStringBytes) {
                return std::unexpected(err(SerializationErrorCode::LimitExceeded, "cbor::decode: maxStringBytes exceeded"));
            }
            if (*len > data.size() - pos) {
                return std::unexpected(err(SerializationErrorCode::UnexpectedEnd, "cbor::decode: truncated text string"));
            }
            std::string s(reinterpret_cast<const char*>(data.data() + pos), static_cast<usize>(*len));
            pos += static_cast<usize>(*len);
            if (!isValidUtf8(s)) {
                return std::unexpected(err(SerializationErrorCode::InvalidUtf8, "cbor::decode: invalid UTF-8 string"));
            }
            return Value(std::move(s));
        }
        case kMajorArray: {
            auto count = readArgument(ai);
            if (!count) return std::unexpected(count.error());
            if (*count > opts.base.limits.maxArrayElements) {
                return std::unexpected(err(SerializationErrorCode::LimitExceeded, "cbor::decode: maxArrayElements exceeded"));
            }
            Array arr;
            arr.reserve(std::min<usize>(static_cast<usize>(*count), 256u));
            for (u64 i = 0; i < *count; ++i) {
                auto elem = readValue(depth + 1);
                if (!elem) return std::unexpected(elem.error());
                arr.push_back(std::move(*elem));
            }
            return Value(std::move(arr));
        }
        case kMajorMap: {
            auto count = readArgument(ai);
            if (!count) return std::unexpected(count.error());
            if (*count > opts.base.limits.maxObjectMembers) {
                return std::unexpected(err(SerializationErrorCode::LimitExceeded, "cbor::decode: maxObjectMembers exceeded"));
            }
            Object obj;
            obj.reserve(std::min<usize>(static_cast<usize>(*count), 64u));
            for (u64 i = 0; i < *count; ++i) {
                auto keyVal = readValue(depth + 1);
                if (!keyVal) return std::unexpected(keyVal.error());
                if (!keyVal->isString()) {
                    return std::unexpected(err(SerializationErrorCode::TypeMismatch, "cbor::decode: map key must be text string"));
                }
                auto val = readValue(depth + 1);
                if (!val) return std::unexpected(val.error());

                std::string key = *keyVal->getString();
                if (opts.duplicateKey == DuplicateKeyPolicy::Reject) {
                    if (auto ins = obj.insert(std::move(key), std::move(*val)); !ins) {
                        return std::unexpected(ins.error());
                    }
                } else if (opts.duplicateKey == DuplicateKeyPolicy::KeepFirst) {
                    if (!obj.contains(key)) {
                        obj.set(std::move(key), std::move(*val));
                    }
                } else {
                    obj.set(std::move(key), std::move(*val));
                }
            }
            return Value(std::move(obj));
        }
        case kMajorSimple: {
            if (ai == kSimpleFalse) return Value(false);
            if (ai == kSimpleTrue) return Value(true);
            if (ai == kSimpleNull) return Value(nullptr);
            if (ai == kFloat16) {
                auto bits = readBigEndian(2);
                if (!bits) return std::unexpected(bits.error());
                const f64 d = decodeHalf(static_cast<u16>(*bits));
                if (!std::isfinite(d) && !opts.allowNonFinite) {
                    return std::unexpected(err(SerializationErrorCode::NonFiniteNumber, "cbor::decode: non-finite float16"));
                }
                return Value(d);
            }
            if (ai == kFloat32) {
                auto bits = readBigEndian(4);
                if (!bits) return std::unexpected(bits.error());
                const f64 d = static_cast<f64>(std::bit_cast<f32>(static_cast<u32>(*bits)));
                if (!std::isfinite(d) && !opts.allowNonFinite) {
                    return std::unexpected(err(SerializationErrorCode::NonFiniteNumber, "cbor::decode: non-finite float32"));
                }
                return Value(d);
            }
            if (ai == kFloat64) {
                auto bits = readBigEndian(8);
                if (!bits) return std::unexpected(bits.error());
                const f64 d = std::bit_cast<f64>(*bits);
                if (!std::isfinite(d) && !opts.allowNonFinite) {
                    return std::unexpected(err(SerializationErrorCode::NonFiniteNumber, "cbor::decode: non-finite float64"));
                }
                return Value(d);
            }
            return std::unexpected(err(SerializationErrorCode::Unsupported, "cbor::decode: unsupported simple value"));
        }
        default:
            return std::unexpected(err(SerializationErrorCode::Unsupported, "cbor::decode: unsupported major type (tag)"));
        }
    }
};

} // namespace

Status encodeTo(std::vector<u8>& out, const Value& value, const WriteOptions& options) {
    Encoder enc{out, options};
    return enc.writeValue(value, 0);
}

SerializationResult<std::vector<u8>> encode(const Value& value, const WriteOptions& options) {
    std::vector<u8> out;
    if (auto st = encodeTo(out, value, options); !st) {
        return std::unexpected(st.error());
    }
    return out;
}

SerializationResult<Value> decode(std::span<const u8> bytes, const ReadOptions& options) {
    if (bytes.size() > options.base.limits.maxInputBytes) {
        return makeError(SerializationErrorCode::LimitExceeded, "cbor::decode: maxInputBytes exceeded");
    }
    if (bytes.empty()) {
        return makeError(SerializationErrorCode::UnexpectedEnd, "cbor::decode: empty input");
    }
    Decoder dec{bytes, options};
    auto val = dec.readValue(0);
    if (!val) {
        return std::unexpected(val.error());
    }
    if (dec.pos != bytes.size()) {
        return std::unexpected(dec.err(SerializationErrorCode::TrailingData, "cbor::decode: trailing bytes after root value"));
    }
    return val;
}

} // namespace serivexa::inline SERIVEXA_ABI_NAMESPACE::cbor
