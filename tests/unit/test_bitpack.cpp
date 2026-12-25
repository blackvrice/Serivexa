#include <doctest/doctest.h>

#include <serivexa/binary/BitPack.hpp>

#include <cmath>
#include <limits>
#include <vector>

using namespace serivexa;
using namespace serivexa::binary;

TEST_CASE("BitPack: quantizeBits and dequantizeBits accuracy and bounds") {
    auto q0 = quantizeBits(-10.0, -10.0, 10.0, 10);
    REQUIRE(q0.has_value());
    CHECK(*q0 == 0);

    auto qMax = quantizeBits(10.0, -10.0, 10.0, 10);
    REQUIRE(qMax.has_value());
    CHECK(*qMax == 1023);

    auto qMid = quantizeBits(0.0, -10.0, 10.0, 12);
    REQUIRE(qMid.has_value());
    auto dMid = dequantizeBits(*qMid, -10.0, 10.0, 12);
    REQUIRE(dMid.has_value());
    CHECK(std::fabs(*dMid - 0.0) < 0.01);

    // 범위 밖 값은 클램핑
    auto qClamped = quantizeBits(999.0, -1.0, 1.0, 8);
    REQUIRE(qClamped.has_value());
    CHECK(*qClamped == 255);

    // 잘못된 인자 거부
    CHECK_FALSE(quantizeBits(0.0, 1.0, 1.0, 8).has_value());
    CHECK_FALSE(quantizeBits(0.0, 0.0, 1.0, 0).has_value());
    CHECK_FALSE(quantizeBits(std::numeric_limits<f64>::quiet_NaN(), 0.0, 1.0, 8).has_value());
    CHECK_FALSE(dequantizeBits(300, 0.0, 1.0, 8).has_value());
}

TEST_CASE("BitPack: Writer and Reader full roundtrip") {
    std::vector<u8> buf;
    {
        BitPackWriter w(buf);
        REQUIRE(w.writeBool(true).has_value());
        REQUIRE(w.writeBool(false).has_value());
        REQUIRE(w.writeBits(5, 3).has_value());
        REQUIRE(w.writeSignedBits(-42, 8).has_value());
        REQUIRE(w.writeQuantizedFloat(3.14159, 0.0, 6.28318, 16).has_value());
        REQUIRE(w.writeVarUInt(300000).has_value());
        const std::vector<u8> raw{0xDE, 0xAD, 0xBE, 0xEF};
        REQUIRE(w.writeBytes(raw).has_value());
        REQUIRE(w.flush().has_value());
    }

    BitPackReader r(buf);
    auto b1 = r.readBool();
    auto b2 = r.readBool();
    auto u = r.readBits(3);
    auto s = r.readSignedBits(8);
    auto qf = r.readQuantizedFloat(0.0, 6.28318, 16);
    auto vu = r.readVarUInt();
    auto rawOut = r.readBytes(4);

    REQUIRE(b1.has_value());
    REQUIRE(b2.has_value());
    REQUIRE(u.has_value());
    REQUIRE(s.has_value());
    REQUIRE(qf.has_value());
    REQUIRE(vu.has_value());
    REQUIRE(rawOut.has_value());

    CHECK(*b1 == true);
    CHECK(*b2 == false);
    CHECK(*u == 5u);
    CHECK(*s == -42);
    CHECK(std::fabs(*qf - 3.14159) < 0.001);
    CHECK(*vu == 300000u);
    CHECK(*rawOut == std::vector<u8>{0xDE, 0xAD, 0xBE, 0xEF});

    // 끝을 넘어 읽기 -> UnexpectedEnd
    CHECK(r.readBits(8).error().code == SerializationErrorCode::UnexpectedEnd);
}
