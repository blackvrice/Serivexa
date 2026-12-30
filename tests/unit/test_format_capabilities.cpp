// Serivexa v1.0.0 단위 테스트: FormatCapabilities 및 안전한 포맷 자동 감지
#include <doctest/doctest.h>

#include <serivexa/base/FormatCapabilities.hpp>

#include <string_view>
#include <vector>

using namespace serivexa;

namespace {
std::vector<u8> toBytes(std::string_view s) {
    return std::vector<u8>(reinterpret_cast<const u8*>(s.data()), reinterpret_cast<const u8*>(s.data()) + s.size());
}
} // namespace

TEST_CASE("FormatCapabilities: metadata and strict detectFormat") {
    constexpr auto jsonCap = formatCapabilities(FormatKind::Json);
    CHECK_FALSE(jsonCap.isBinary);
    CHECK(jsonCap.supportsComments);
    CHECK_FALSE(jsonCap.supportsBinaryValue);

    constexpr auto svxbCap = formatCapabilities(FormatKind::Svxb);
    CHECK(svxbCap.isBinary);
    CHECK(svxbCap.supportsBinaryValue);
    CHECK(svxbCap.supportsDataVersion);

    constexpr auto cborCap = formatCapabilities(FormatKind::Cbor);
    CHECK(cborCap.isBinary);
    CHECK(cborCap.supportsNonFiniteFloat);

    constexpr auto csvCap = formatCapabilities(FormatKind::Csv);
    CHECK_FALSE(csvCap.isBinary);
    CHECK(csvCap.supportsStreaming);

    // SVXB 정상 매직
    CHECK(detectFormat(toBytes("SVXB\x01\x00")) == FormatKind::Svxb);
    // 손상된 SVXB 헤더는 다른 포맷으로 오인하지 않고 Unknown
    CHECK(detectFormat(toBytes("SVX?")) == FormatKind::Unknown);
    CHECK(detectFormat(toBytes("SVX")) == FormatKind::Unknown);

    // JSON (공백 / UTF-8 BOM 포함)
    CHECK(detectFormat(toBytes("  {\"a\":1}")) == FormatKind::Json);
    CHECK(detectFormat(toBytes("\xEF\xBB\xBF[1,2,3]")) == FormatKind::Json);

    // CBOR Self-Described Tag (55799 = D9 D9 F7)
    const std::vector<u8> cborTagged{0xD9u, 0xD9u, 0xF7u, 0xA0u};
    CHECK(detectFormat(cborTagged) == FormatKind::Cbor);

    // 모호한 입력 및 빈 입력 -> Unknown
    CHECK(detectFormat({}) == FormatKind::Unknown);
    CHECK(detectFormat(toBytes("   \t\n ")) == FormatKind::Unknown);
    CHECK(detectFormat(toBytes("a,b,c\n1,2,3\n")) == FormatKind::Unknown);
}
