#include <doctest/doctest.h>

#include <serivexa/base/Utf8.hpp>

using namespace serivexa;

TEST_CASE("Utf8: accepts valid sequences including a real U+FFFD") {
    CHECK(isValidUtf8(""));
    CHECK(isValidUtf8("plain ascii"));
    CHECK(isValidUtf8("\xed\x95\x9c\xea\xb8\x80")); // 한글
    CHECK(isValidUtf8("\xf0\x9f\x98\x80"));         // U+1F600
    CHECK(isValidUtf8("\xef\xbf\xbd"));             // U+FFFD 자체
    CHECK(isValidUtf8("\xf4\x8f\xbf\xbf"));         // U+10FFFF
}

TEST_CASE("Utf8: rejects malformed sequences at the right offset") {
    CHECK(findInvalidUtf8("ab\x80") == 2);          // 단독 이어짐 바이트
    CHECK(findInvalidUtf8("\xc0\xaf") == 0);        // 과잉 길이 '/'
    CHECK(findInvalidUtf8("x\xe0\x80\xaf") == 1);   // 과잉 길이
    CHECK(findInvalidUtf8("\xed\xa0\x80") == 0);    // 서로게이트 U+D800
    CHECK(findInvalidUtf8("\xf4\x90\x80\x80") == 0); // U+110000
    CHECK(findInvalidUtf8("\xe2\x82") == 0);        // 잘림
    CHECK(findInvalidUtf8("\xff") == 0);
    CHECK(findInvalidUtf8("ok\xf0\x9f\x98") == 2);
}
