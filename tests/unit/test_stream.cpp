#include <doctest/doctest.h>

#include <atomic>
#include <sstream>
#include <string>
#include <vector>

#include <serivexa/base/Context.hpp>
#include <serivexa/base/Error.hpp>
#include <serivexa/base/Stream.hpp>

using namespace serivexa;

namespace {

// 매 호출마다 최대 chunkLimit 바이트만 읽고 쓰는 partial I/O 테스트용 스트림
class PartialInputStream final : public ByteInputStream {
public:
    PartialInputStream(std::span<const u8> data, usize chunkLimit) : m_data(data), m_limit(chunkLimit) {}
    SerializationResult<usize> read(std::span<u8> dst) override {
        if (m_pos >= m_data.size() || dst.empty()) {
            return usize{0};
        }
        const usize n = std::min({dst.size(), m_limit, m_data.size() - m_pos});
        std::memcpy(dst.data(), m_data.data() + m_pos, n);
        m_pos += n;
        return n;
    }

private:
    std::span<const u8> m_data;
    usize m_limit;
    usize m_pos = 0;
};

class PartialOutputStream final : public ByteOutputStream {
public:
    PartialOutputStream(std::vector<u8>& out, usize chunkLimit) : m_out(out), m_limit(chunkLimit) {}
    SerializationResult<usize> write(std::span<const u8> src) override {
        if (src.empty()) {
            return usize{0};
        }
        const usize n = std::min(src.size(), m_limit);
        m_out.insert(m_out.end(), src.begin(), src.begin() + static_cast<std::ptrdiff_t>(n));
        return n;
    }

private:
    std::vector<u8>& m_out;
    usize m_limit;
};

struct MockCancelToken {
    bool cancelled = false;
    [[nodiscard]] bool isCancelled() const noexcept { return cancelled; }
};

} // namespace

TEST_CASE("Base v0.2: new error codes, context, and builders") {
    SerializationError err;
    err.code = SerializationErrorCode::ValidationFailed;
    err.message = "level out of range";
    err.withPath("/player/level").withSource("save.json").withContext("range [1, 100]").withOffset(42).withLineColumn(3, 12);

    CHECK(errorCodeName(SerializationErrorCode::Cancelled) == "Cancelled");
    CHECK(errorCodeName(SerializationErrorCode::ValidationFailed) == "ValidationFailed");
    CHECK(errorCodeName(SerializationErrorCode::MigrationFailed) == "MigrationFailed");
    CHECK(errorCodeName(SerializationErrorCode::IoError) == "IoError");
    CHECK(toAxiontelaCode(SerializationErrorCode::Cancelled) == axiontela::ErrorCode::Cancelled);
    CHECK(toAxiontelaCode(SerializationErrorCode::IoError) == axiontela::ErrorCode::IoError);

    const std::string desc = err.describe();
    CHECK(desc.find("ValidationFailed") != std::string::npos);
    CHECK(desc.find("(range [1, 100])") != std::string::npos);
    CHECK(desc.find("save.json:3:12") != std::string::npos);
    CHECK(desc.find("/player/level") != std::string::npos);
}

TEST_CASE("Base v0.2: CancelToken with atomic flag and custom token") {
    std::atomic<bool> flag{false};
    CancelToken t1 = CancelToken::fromFlag(flag);
    CHECK(t1.canBeCancelled());
    CHECK_FALSE(t1.isCancelled());

    SerializationOptions opts;
    opts.cancel = t1;
    DeserializationContext ctx(opts);
    CHECK(ctx.enter().has_value());
    ctx.leave();

    flag.store(true);
    CHECK(t1.isCancelled());
    auto enterRes = ctx.enter();
    REQUIRE_FALSE(enterRes.has_value());
    CHECK(enterRes.error().code == SerializationErrorCode::Cancelled);

    auto allocRes = ctx.allocate(16);
    REQUIRE_FALSE(allocRes.has_value());
    CHECK(allocRes.error().code == SerializationErrorCode::Cancelled);

    MockCancelToken mock{true};
    CancelToken t2 = CancelToken::from(mock);
    CHECK(t2.isCancelled());
}

TEST_CASE("Base v0.2: Memory, Partial, Buffered, and std::iostream streams") {
    const std::string payload = "Hello, Serivexa v0.2.0 streaming world! 0123456789abcdef";
    const auto span = std::span<const u8>(reinterpret_cast<const u8*>(payload.data()), payload.size());

    // Partial write & read
    std::vector<u8> written;
    PartialOutputStream pout(written, 3);
    REQUIRE(writeAll(pout, span).has_value());
    CHECK(written.size() == payload.size());

    PartialInputStream pin(written, 5);
    std::vector<u8> readBack(payload.size());
    REQUIRE(readExact(pin, readBack).has_value());
    CHECK(readBack == written);

    // Buffered output -> Buffered input
    std::vector<u8> bufStorage;
    MemoryOutputStream memOut(bufStorage);
    BufferedOutputStream bout(memOut, 64);
    REQUIRE(writeAll(bout, span).has_value());
    REQUIRE(bout.flush().has_value());
    CHECK(bout.totalBytesWritten() == payload.size());
    CHECK(bufStorage == written);

    MemoryInputStream memIn(bufStorage);
    BufferedInputStream bin(memIn, 64);
    u8 first = 0;
    auto peeked = bin.peekByte(first);
    REQUIRE(peeked.has_value());
    CHECK(*peeked);
    CHECK(first == static_cast<u8>('H'));

    std::vector<u8> out2(payload.size());
    REQUIRE(readExact(bin, out2).has_value());
    CHECK(out2 == written);

    // std::stringstream adapters
    std::stringstream ss;
    StdOStreamAdapter oAdapter(ss);
    REQUIRE(writeAll(oAdapter, payload).has_value());
    REQUIRE(oAdapter.flush().has_value());

    StdIStreamAdapter iAdapter(ss);
    std::vector<u8> out3(payload.size());
    REQUIRE(readExact(iAdapter, out3).has_value());
    CHECK(std::string(reinterpret_cast<const char*>(out3.data()), out3.size()) == payload);
}
