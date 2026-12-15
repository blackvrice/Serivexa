#pragma once
// 포맷 독립 최소 바이트 스트림 추상화 (Base 모듈).
//
// Axiontela v0.3.0 IO 모듈에 범용 바이트 스트림 추상화가 아직 없으므로, 직렬화/역직렬화 스트리밍에 필요한 최소한의
// ByteInputStream / ByteOutputStream 인터페이스와 메모리 · 버퍼링 · std::iostream 어댑터를 제공한다.
// 범용 파일 시스템 SDK 를 중복 구현하지 않는다 — 파일은 std::ifstream / std::ofstream 을 StdIStreamAdapter /
// StdOStreamAdapter 로 감싸거나 사용자 정의 스트림을 구현해 연결한다.
//
// 특징
// - Partial Read / Partial Write 를 정상 동작으로 지원 (네트워크 스트림 · 파이프 호환).
// - readAll / readExact / writeAll 헬퍼가 루프 처리와 CancelToken 검사를 담당한다.
// - 예외를 외부로 전파하지 않고 SerializationResult / Status (IoError · Cancelled · UnexpectedEnd) 로 보고한다.
// - 스레드 안전: 스트림 인스턴스 하나는 단일 스레드 전용.

#include <algorithm>
#include <cstring>
#include <istream>
#include <ostream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <serivexa/base/Error.hpp>
#include <serivexa/base/Options.hpp>

namespace serivexa::inline SERIVEXA_ABI_NAMESPACE {

// --- 추상 인터페이스 ---------------------------------------------------------------

class ByteInputStream {
public:
    ByteInputStream() = default;
    ByteInputStream(const ByteInputStream&) = default;
    ByteInputStream& operator=(const ByteInputStream&) = default;
    ByteInputStream(ByteInputStream&&) = default;
    ByteInputStream& operator=(ByteInputStream&&) = default;
    virtual ~ByteInputStream() = default;

    // 최대 dst.size() 바이트를 읽고 실제로 읽은 바이트 수를 돌려준다.
    // 0 을 돌려주면 EOF (더 이상 데이터 없음). partial read (0 < n < dst.size()) 는 정상이다.
    [[nodiscard]] virtual SerializationResult<usize> read(std::span<u8> dst) = 0;
};

class ByteOutputStream {
public:
    ByteOutputStream() = default;
    ByteOutputStream(const ByteOutputStream&) = default;
    ByteOutputStream& operator=(const ByteOutputStream&) = default;
    ByteOutputStream(ByteOutputStream&&) = default;
    ByteOutputStream& operator=(ByteOutputStream&&) = default;
    virtual ~ByteOutputStream() = default;

    // 최대 src.size() 바이트를 쓰고 실제로 쓴 바이트 수를 돌려준다. partial write 는 정상이다.
    [[nodiscard]] virtual SerializationResult<usize> write(std::span<const u8> src) = 0;
    // 버퍼링된 데이터를 하부 대상에 내보낸다.
    [[nodiscard]] virtual Status flush() { return {}; }
};

// --- 공통 I/O 헬퍼 -----------------------------------------------------------------

// src 전체를 다 쓸 때까지 write() 를 반복한다 (partial write · 취소 처리).
[[nodiscard]] inline Status writeAll(ByteOutputStream& out, std::span<const u8> src, CancelToken cancel = {}) {
    usize offset = 0;
    while (offset < src.size()) {
        if (cancel.isCancelled()) {
            return makeError(SerializationErrorCode::Cancelled, "stream write cancelled");
        }
        auto n = out.write(src.subspan(offset));
        if (!n) {
            return std::unexpected(std::move(n.error()));
        }
        if (*n == 0) {
            return makeError(SerializationErrorCode::IoError, "output stream made no progress on write");
        }
        offset += *n;
    }
    return {};
}

[[nodiscard]] inline Status writeAll(ByteOutputStream& out, std::string_view text, CancelToken cancel = {}) {
    return writeAll(out, std::span<const u8>(reinterpret_cast<const u8*>(text.data()), text.size()), cancel);
}

// dst.size() 바이트를 정확히 채울 때까지 read() 를 반복한다. 중간에 EOF 면 UnexpectedEnd.
[[nodiscard]] inline Status readExact(ByteInputStream& in, std::span<u8> dst, CancelToken cancel = {}) {
    usize offset = 0;
    while (offset < dst.size()) {
        if (cancel.isCancelled()) {
            return makeError(SerializationErrorCode::Cancelled, "stream read cancelled");
        }
        auto n = in.read(dst.subspan(offset));
        if (!n) {
            return std::unexpected(std::move(n.error()));
        }
        if (*n == 0) {
            return makeError(SerializationErrorCode::UnexpectedEnd, "unexpected end of input stream");
        }
        offset += *n;
    }
    return {};
}

// --- 메모리 스트림 -----------------------------------------------------------------

// 비소유 메모리 버퍼에서 읽는 스트림. 원본 span 은 스트림 사용 동안 살아 있어야 한다.
class MemoryInputStream final : public ByteInputStream {
public:
    explicit MemoryInputStream(std::span<const u8> data) noexcept : m_data(data) {}
    explicit MemoryInputStream(std::string_view text) noexcept
        : m_data(reinterpret_cast<const u8*>(text.data()), text.size()) {}

    [[nodiscard]] SerializationResult<usize> read(std::span<u8> dst) override {
        if (m_pos >= m_data.size() || dst.empty()) {
            return usize{0};
        }
        const usize n = std::min(dst.size(), m_data.size() - m_pos);
        std::memcpy(dst.data(), m_data.data() + m_pos, n);
        m_pos += n;
        return n;
    }

    [[nodiscard]] usize position() const noexcept { return m_pos; }
    [[nodiscard]] usize remaining() const noexcept { return m_data.size() - m_pos; }

private:
    std::span<const u8> m_data;
    usize m_pos = 0;
};

// std::vector<u8> 끝에 덧붙이는 메모리 출력 스트림.
class MemoryOutputStream final : public ByteOutputStream {
public:
    explicit MemoryOutputStream(std::vector<u8>& out, usize maxBytes = ~usize{0}) noexcept
        : m_out(out), m_maxBytes(maxBytes) {}

    [[nodiscard]] SerializationResult<usize> write(std::span<const u8> src) override {
        if (src.empty()) {
            return usize{0};
        }
        if (src.size() > m_maxBytes || m_written > m_maxBytes - src.size()) {
            return makeError(SerializationErrorCode::LimitExceeded, "memory output stream exceeds maxOutputBytes");
        }
        m_out.insert(m_out.end(), src.begin(), src.end());
        m_written += src.size();
        return src.size();
    }

    [[nodiscard]] usize bytesWritten() const noexcept { return m_written; }

private:
    std::vector<u8>& m_out;
    usize m_maxBytes;
    usize m_written = 0;
};

// std::string 끝에 덧붙이는 메모리 출력 스트림.
class StringOutputStream final : public ByteOutputStream {
public:
    explicit StringOutputStream(std::string& out, usize maxBytes = ~usize{0}) noexcept
        : m_out(out), m_maxBytes(maxBytes) {}

    [[nodiscard]] SerializationResult<usize> write(std::span<const u8> src) override {
        if (src.empty()) {
            return usize{0};
        }
        if (src.size() > m_maxBytes || m_written > m_maxBytes - src.size()) {
            return makeError(SerializationErrorCode::LimitExceeded, "string output stream exceeds maxOutputBytes");
        }
        m_out.append(reinterpret_cast<const char*>(src.data()), src.size());
        m_written += src.size();
        return src.size();
    }

    [[nodiscard]] usize bytesWritten() const noexcept { return m_written; }

private:
    std::string& m_out;
    usize m_maxBytes;
    usize m_written = 0;
};

// --- 버퍼링 스트림 -----------------------------------------------------------------

class BufferedInputStream final : public ByteInputStream {
public:
    static constexpr usize kDefaultBufferSize = 8192;

    explicit BufferedInputStream(ByteInputStream& inner, usize bufferSize = kDefaultBufferSize)
        : m_inner(inner), m_buf(std::max<usize>(bufferSize, 64)) {}

    [[nodiscard]] SerializationResult<usize> read(std::span<u8> dst) override {
        if (dst.empty()) {
            return usize{0};
        }
        if (m_pos == m_end) {
            if (dst.size() >= m_buf.size()) {
                auto n = m_inner.read(dst);
                if (n) {
                    m_totalRead += *n;
                }
                return n;
            }
            auto filled = refill();
            if (!filled) {
                return std::unexpected(std::move(filled.error()));
            }
            if (*filled == 0) {
                return usize{0};
            }
        }
        const usize n = std::min(dst.size(), m_end - m_pos);
        std::memcpy(dst.data(), m_buf.data() + m_pos, n);
        m_pos += n;
        m_totalRead += n;
        return n;
    }

    // 다음 1바이트를 소비하지 않고 본다. EOF 이면 false.
    [[nodiscard]] SerializationResult<bool> peekByte(u8& out) {
        if (m_pos == m_end) {
            auto filled = refill();
            if (!filled) {
                return std::unexpected(std::move(filled.error()));
            }
            if (*filled == 0) {
                return false;
            }
        }
        out = m_buf[m_pos];
        return true;
    }

    // 다음 1바이트를 읽는다. EOF 이면 false.
    [[nodiscard]] SerializationResult<bool> readByte(u8& out) {
        auto ok = peekByte(out);
        if (!ok || !*ok) {
            return ok;
        }
        ++m_pos;
        ++m_totalRead;
        return true;
    }

    [[nodiscard]] usize totalBytesRead() const noexcept { return m_totalRead; }

private:
    SerializationResult<usize> refill() {
        m_pos = 0;
        m_end = 0;
        auto n = m_inner.read(m_buf);
        if (!n) {
            return std::unexpected(std::move(n.error()));
        }
        m_end = *n;
        return *n;
    }

    ByteInputStream& m_inner;
    std::vector<u8> m_buf;
    usize m_pos = 0;
    usize m_end = 0;
    usize m_totalRead = 0;
};

class BufferedOutputStream final : public ByteOutputStream {
public:
    static constexpr usize kDefaultBufferSize = 8192;

    explicit BufferedOutputStream(ByteOutputStream& inner, usize bufferSize = kDefaultBufferSize,
                                  CancelToken cancel = {})
        : m_inner(inner), m_buf(std::max<usize>(bufferSize, 64)), m_cancel(cancel) {}

    [[nodiscard]] SerializationResult<usize> write(std::span<const u8> src) override {
        if (src.empty()) {
            return usize{0};
        }
        if (src.size() <= m_buf.size() - m_pos) {
            std::memcpy(m_buf.data() + m_pos, src.data(), src.size());
            m_pos += src.size();
            m_totalWritten += src.size();
            return src.size();
        }
        if (auto s = flush(); !s) {
            return std::unexpected(std::move(s.error()));
        }
        if (src.size() >= m_buf.size()) {
            if (auto s = writeAll(m_inner, src, m_cancel); !s) {
                return std::unexpected(std::move(s.error()));
            }
            m_totalWritten += src.size();
            return src.size();
        }
        std::memcpy(m_buf.data(), src.data(), src.size());
        m_pos = src.size();
        m_totalWritten += src.size();
        return src.size();
    }

    [[nodiscard]] Status flush() override {
        if (m_pos > 0) {
            const usize n = m_pos;
            m_pos = 0;
            if (auto s = writeAll(m_inner, std::span<const u8>(m_buf.data(), n), m_cancel); !s) {
                return s;
            }
        }
        return m_inner.flush();
    }

    [[nodiscard]] usize totalBytesWritten() const noexcept { return m_totalWritten; }

private:
    ByteOutputStream& m_inner;
    std::vector<u8> m_buf;
    usize m_pos = 0;
    usize m_totalWritten = 0;
    CancelToken m_cancel;
};

// --- std::istream / std::ostream 어댑터 (파일 · 스트링 스트림 연동) ------------------

class StdIStreamAdapter final : public ByteInputStream {
public:
    explicit StdIStreamAdapter(std::istream& stream) noexcept : m_stream(stream) {}

    [[nodiscard]] SerializationResult<usize> read(std::span<u8> dst) override {
        if (dst.empty()) {
            return usize{0};
        }
        if (m_stream.bad()) {
            return makeError(SerializationErrorCode::IoError, "std::istream is in bad state");
        }
        if (m_stream.eof()) {
            return usize{0};
        }
        m_stream.read(reinterpret_cast<char*>(dst.data()), static_cast<std::streamsize>(dst.size()));
        const auto got = m_stream.gcount();
        if (got == 0 && m_stream.bad()) {
            return makeError(SerializationErrorCode::IoError, "std::istream read error");
        }
        return static_cast<usize>(got);
    }

private:
    std::istream& m_stream;
};

class StdOStreamAdapter final : public ByteOutputStream {
public:
    explicit StdOStreamAdapter(std::ostream& stream) noexcept : m_stream(stream) {}

    [[nodiscard]] SerializationResult<usize> write(std::span<const u8> src) override {
        if (src.empty()) {
            return usize{0};
        }
        m_stream.write(reinterpret_cast<const char*>(src.data()), static_cast<std::streamsize>(src.size()));
        if (!m_stream) {
            return makeError(SerializationErrorCode::IoError, "std::ostream write error");
        }
        return src.size();
    }

    [[nodiscard]] Status flush() override {
        m_stream.flush();
        if (!m_stream) {
            return makeError(SerializationErrorCode::IoError, "std::ostream flush error");
        }
        return {};
    }

private:
    std::ostream& m_stream;
};

} // namespace serivexa
