#include <doctest/doctest.h>

#include <serivexa/base/Base64.hpp>

using namespace serivexa;

namespace {
std::vector<u8> bytesOf(std::string_view s) { return {s.begin(), s.end()}; }
} // namespace

TEST_CASE("Base64: RFC 4648 test vectors") {
    CHECK(encodeBase64(bytesOf("")) == "");
    CHECK(encodeBase64(bytesOf("f")) == "Zg==");
    CHECK(encodeBase64(bytesOf("fo")) == "Zm8=");
    CHECK(encodeBase64(bytesOf("foo")) == "Zm9v");
    CHECK(encodeBase64(bytesOf("foob")) == "Zm9vYg==");
    CHECK(encodeBase64(bytesOf("fooba")) == "Zm9vYmE=");
    CHECK(encodeBase64(bytesOf("foobar")) == "Zm9vYmFy");
    for (std::string_view s : {"", "f", "fo", "foo", "foob", "fooba", "foobar"}) {
        auto d = decodeBase64(encodeBase64(bytesOf(s)));
        REQUIRE(d);
        CHECK(*d == bytesOf(s));
    }
}

TEST_CASE("Base64: strict decoding rejects non-canonical input") {
    CHECK(!decodeBase64("Zg="));     // 길이
    CHECK(!decodeBase64("Zg"));      // 패딩 없음
    CHECK(!decodeBase64("Zh=="));    // 남는 비트가 0 이 아님
    CHECK(!decodeBase64("Zm9=Zm9v")); // 중간 패딩
    CHECK(!decodeBase64("Zm 9"));    // 공백
    CHECK(!decodeBase64("Zm-_"));    // URL 알파벳
    std::vector<u8> all(256);
    for (usize i = 0; i < 256; ++i) {
        all[i] = static_cast<u8>(i);
    }
    auto back = decodeBase64(encodeBase64(all));
    REQUIRE(back);
    CHECK(*back == all);
}
