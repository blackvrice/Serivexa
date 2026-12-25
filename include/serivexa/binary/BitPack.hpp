#pragma once
// 비트 패킹 와이어 포맷 및 부동소수점 양자화 (Binary 모듈, v0.3.0).
//
// Axiontela::BitWriter / BitReader 위에 네트워크 스냅샷·상태 압축용 비트 단위 직렬화와
// 범위 기반 부동소수점 양자화(quantizeBits / dequantizeBits)를 제공한다.
//
// 스레드 안전: 없음 — 객체 하나를 한 스레드가 사용한다.

#include <algorithm>
#include <cmath>
#include <span>
#include <vector>

#include <axiontela/serialization/BitStream.hpp>

#include <serivexa/base/Error.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE::binary {

// [minVal, maxVal] 범위의 실수를 bits 비트(1..32) 부호 없는 정수로 양자화한다.
[[nodiscard]] inline SerializationResult<u64> quantizeBits(f64 value, f64 minVal, f64 maxVal, unsigned bits) noexcept {
    if (bits == 0 || bits > 32 || !(maxVal > minVal) || !std::isfinite(value) || !std::isfinite(minVal) ||
        !std::isfinite(maxVal)) {
        return makeError(SerializationErrorCode::InvalidArgument, "quantizeBits: invalid range or bit width");
    }
    const u64 maxCode = (u64{1} << bits) - 1;
    const f64 clamped = std::clamp(value, minVal, maxVal);
    const f64 norm = (clamped - minVal) / (maxVal - minVal);
    const f64 scaled = std::round(norm * static_cast<f64>(maxCode));
    return static_cast<u64>(std::clamp(scaled, 0.0, static_cast<f64>(maxCode)));
}

// bits 비트 양자화 코드를 [minVal, maxVal] 범위의 실수로 복원한다.
[[nodiscard]] inline SerializationResult<f64> dequantizeBits(u64 code, f64 minVal, f64 maxVal, unsigned bits) noexcept {
    if (bits == 0 || bits > 32 || !(maxVal > minVal) || !std::isfinite(minVal) || !std::isfinite(maxVal)) {
        return makeError(SerializationErrorCode::InvalidArgument, "dequantizeBits: invalid range or bit width");
    }
    const u64 maxCode = (u64{1} << bits) - 1;
    if (code > maxCode) {
        return makeError(SerializationErrorCode::OutOfRange, "dequantizeBits: code exceeds bit width");
    }
    const f64 norm = static_cast<f64>(code) / static_cast<f64>(maxCode);
    return minVal + norm * (maxVal - minVal);
}

class BitPackWriter {
public:
    explicit BitPackWriter(std::vector<u8>& out) noexcept : m_writer(out) {}
    BitPackWriter(const BitPackWriter&) = delete;
    BitPackWriter& operator=(const BitPackWriter&) = delete;

    Status writeBool(bool v) {
        m_writer.writeBool(v);
        return checkWriter();
    }

    Status writeBits(u64 value, unsigned bits) {
        if (bits > 64) {
            return makeError(SerializationErrorCode::InvalidArgument, "BitPackWriter::writeBits: bits > 64");
        }
        m_writer.write(value, bits);
        return checkWriter();
    }

    Status writeSignedBits(i64 value, unsigned bits) {
        if (bits == 0 || bits > 64) {
            return makeError(SerializationErrorCode::InvalidArgument, "BitPackWriter::writeSignedBits: invalid bits");
        }
        m_writer.writeSigned(value, bits);
        return checkWriter();
    }

    Status writeQuantizedFloat(f64 value, f64 minVal, f64 maxVal, unsigned bits) {
        auto q = quantizeBits(value, minVal, maxVal, bits);
        if (!q) {
            return std::unexpected(q.error());
        }
        return writeBits(*q, bits);
    }

    // 7비트 그룹 LEB128 가변 길이 부호 없는 정수
    Status writeVarUInt(u64 value) {
        do {
            u8 byte = static_cast<u8>(value & 0x7Fu);
            value >>= 7;
            if (value != 0) {
                byte |= 0x80u;
            }
            m_writer.write(byte, 8);
        } while (value != 0);
        return checkWriter();
    }

    Status writeBytes(std::span<const u8> data) {
        m_writer.alignToByte();
        for (const u8 b : data) {
            m_writer.write(b, 8);
        }
        return checkWriter();
    }

    void alignToByte() { m_writer.alignToByte(); }
    Status flush() {
        m_writer.flush();
        return checkWriter();
    }

    [[nodiscard]] u64 bitsWritten() const noexcept { return m_writer.bitsWritten(); }

private:
    Status checkWriter() const {
        if (m_writer.error()) {
            return makeError(SerializationErrorCode::IoError, "BitPackWriter: underlying BitWriter error");
        }
        return {};
    }

    axiontela::BitWriter m_writer;
};

class BitPackReader {
public:
    explicit BitPackReader(std::span<const u8> data) noexcept : m_reader(data) {}

    [[nodiscard]] SerializationResult<bool> readBool() noexcept {
        const bool v = m_reader.readBool();
        if (m_reader.error()) {
            return makeError(SerializationErrorCode::UnexpectedEnd, "BitPackReader::readBool: unexpected end");
        }
        return v;
    }

    [[nodiscard]] SerializationResult<u64> readBits(unsigned bits) noexcept {
        if (bits > 64) {
            return makeError(SerializationErrorCode::InvalidArgument, "BitPackReader::readBits: bits > 64");
        }
        const u64 v = m_reader.read(bits);
        if (m_reader.error()) {
            return makeError(SerializationErrorCode::UnexpectedEnd, "BitPackReader::readBits: unexpected end");
        }
        return v;
    }

    [[nodiscard]] SerializationResult<i64> readSignedBits(unsigned bits) noexcept {
        if (bits == 0 || bits > 64) {
            return makeError(SerializationErrorCode::InvalidArgument, "BitPackReader::readSignedBits: invalid bits");
        }
        const i64 v = m_reader.readSigned(bits);
        if (m_reader.error()) {
            return makeError(SerializationErrorCode::UnexpectedEnd, "BitPackReader::readSignedBits: unexpected end");
        }
        return v;
    }

    [[nodiscard]] SerializationResult<f64> readQuantizedFloat(f64 minVal, f64 maxVal, unsigned bits) noexcept {
        auto q = readBits(bits);
        if (!q) {
            return std::unexpected(q.error());
        }
        return dequantizeBits(*q, minVal, maxVal, bits);
    }

    [[nodiscard]] SerializationResult<u64> readVarUInt() noexcept {
        u64 result = 0;
        unsigned shift = 0;
        for (unsigned i = 0; i < 10; ++i) {
            auto b = readBits(8);
            if (!b) {
                return std::unexpected(b.error());
            }
            const u64 byte = *b;
            if (i == 9 && (byte & 0xFEu) != 0) {
                return makeError(SerializationErrorCode::OutOfRange, "BitPackReader::readVarUInt: overflow");
            }
            result |= (byte & 0x7Fu) << shift;
            if ((byte & 0x80u) == 0) {
                return result;
            }
            shift += 7;
        }
        return makeError(SerializationErrorCode::InvalidValue, "BitPackReader::readVarUInt: unterminated varint");
    }

    [[nodiscard]] SerializationResult<std::vector<u8>> readBytes(usize count) {
        m_reader.alignToByte();
        if (static_cast<u64>(count) * 8u > m_reader.bitsRemaining()) {
            return makeError(SerializationErrorCode::UnexpectedEnd, "BitPackReader::readBytes: unexpected end");
        }
        std::vector<u8> out(count);
        for (usize i = 0; i < count; ++i) {
            out[i] = static_cast<u8>(m_reader.read(8));
        }
        return out;
    }

    void alignToByte() noexcept { m_reader.alignToByte(); }
    [[nodiscard]] u64 bitsRemaining() const noexcept { return m_reader.bitsRemaining(); }

private:
    axiontela::BitReader m_reader;
};

} // namespace serivexa::inline SERIVEXA_ABI_NAMESPACE::binary
