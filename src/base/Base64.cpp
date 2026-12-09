#include <serivexa/base/Base64.hpp>

#include <array>
#include <format>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE {

namespace {

constexpr std::string_view kAlphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

constexpr std::array<i8, 256> makeDecodeTable() {
    std::array<i8, 256> t{};
    for (auto& v : t) {
        v = -1;
    }
    for (usize i = 0; i < kAlphabet.size(); ++i) {
        t[static_cast<u8>(kAlphabet[i])] = static_cast<i8>(i);
    }
    return t;
}
constexpr std::array<i8, 256> kDecode = makeDecodeTable();

} // namespace

void appendBase64(std::string& out, std::span<const u8> bytes) {
    out.reserve(out.size() + (bytes.size() + 2) / 3 * 4);
    usize i = 0;
    for (; i + 3 <= bytes.size(); i += 3) {
        const u32 n = (u32{bytes[i]} << 16) | (u32{bytes[i + 1]} << 8) | u32{bytes[i + 2]};
        out += kAlphabet[(n >> 18) & 63];
        out += kAlphabet[(n >> 12) & 63];
        out += kAlphabet[(n >> 6) & 63];
        out += kAlphabet[n & 63];
    }
    const usize rest = bytes.size() - i;
    if (rest == 1) {
        const u32 n = u32{bytes[i]} << 16;
        out += kAlphabet[(n >> 18) & 63];
        out += kAlphabet[(n >> 12) & 63];
        out += "==";
    } else if (rest == 2) {
        const u32 n = (u32{bytes[i]} << 16) | (u32{bytes[i + 1]} << 8);
        out += kAlphabet[(n >> 18) & 63];
        out += kAlphabet[(n >> 12) & 63];
        out += kAlphabet[(n >> 6) & 63];
        out += '=';
    }
}

std::string encodeBase64(std::span<const u8> bytes) {
    std::string out;
    appendBase64(out, bytes);
    return out;
}

SerializationResult<std::vector<u8>> decodeBase64(std::string_view text) {
    if (text.size() % 4 != 0) {
        return makeError(SerializationErrorCode::InvalidValue, "base64 length is not a multiple of 4");
    }
    std::vector<u8> out;
    out.reserve(text.size() / 4 * 3);
    for (usize i = 0; i < text.size(); i += 4) {
        const bool last = i + 4 == text.size();
        usize pad = 0;
        if (last) {
            if (text[i + 3] == '=') {
                pad = text[i + 2] == '=' ? 2 : 1;
            }
        }
        u32 n = 0;
        for (usize k = 0; k < 4; ++k) {
            if (k >= 4 - pad) {
                n <<= 6;
                continue;
            }
            const i8 d = kDecode[static_cast<u8>(text[i + k])];
            if (d < 0) {
                return makeErrorAt(SerializationErrorCode::InvalidValue,
                                   std::format("invalid base64 character at {}", i + k), i + k);
            }
            n = (n << 6) | static_cast<u32>(d);
        }
        out.push_back(static_cast<u8>(n >> 16));
        if (pad < 2) {
            out.push_back(static_cast<u8>(n >> 8));
        } else if (((n >> 8) & 0xFF) != 0 || (n & 0xFF) != 0) {
            return makeError(SerializationErrorCode::InvalidValue, "non-canonical base64 padding bits");
        }
        if (pad < 1) {
            out.push_back(static_cast<u8>(n));
        } else if (pad == 1 && (n & 0xFF) != 0) {
            return makeError(SerializationErrorCode::InvalidValue, "non-canonical base64 padding bits");
        }
    }
    return out;
}

} // namespace serivexa
