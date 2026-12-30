// Serivexa v1.0.0 단위 테스트: CSV 선택 모듈 (RFC 4180, BOM, 줄바꿈, 스트리밍, 타입 추론)
#include <doctest/doctest.h>

#include <serivexa/csv/Csv.hpp>

using namespace serivexa;

TEST_CASE("Csv: RFC 4180 roundtrip, BOM, quotes, embedded newlines, errors, streaming, and type inference") {
    // 1. UTF-8 BOM + 따옴표 이스케이프 + 필드 내부 줄바꿈 + 빈 값
    const std::string input =
        "\xEF\xBB\xBFid,name,note\r\n"
        "1,\"Alice \"\"A\"\"\",\"line1\nline2\"\r\n"
        "2,Bob,\r\n";

    auto tbl = csv::parse(input);
    REQUIRE(tbl.has_value());
    REQUIRE(tbl->headers.size() == 3u);
    CHECK(tbl->headers[0] == "id");
    CHECK(tbl->headers[2] == "note");
    REQUIRE(tbl->rows.size() == 2u);
    CHECK(tbl->rows[0][1] == "Alice \"A\"");
    CHECK(tbl->rows[0][2] == "line1\nline2");
    CHECK(tbl->rows[1][2].empty());

    // 쓰기 후 재파싱 왕복 동치
    auto written = csv::write(*tbl);
    REQUIRE(written.has_value());
    auto reparsed = csv::parse(*written);
    REQUIRE(reparsed.has_value());
    CHECK(reparsed->headers == tbl->headers);
    CHECK(reparsed->rows == tbl->rows);

    // 2. 기본 문자열 보존 vs 명시적 타입 변환(inferTypes=true)
    auto strVal = csv::parseToValue("k,v,flag\n42,3.5,true\n");
    REQUIRE(strVal.has_value());
    CHECK((*strVal->getArray())[0].getObject()->find("k")->isString());

    csv::ReadOptions inferOpt;
    inferOpt.inferTypes = true;
    auto typedVal = csv::parseToValue("k,v,flag\n42,3.5,true\n", inferOpt);
    REQUIRE(typedVal.has_value());
    const auto& row0 = *(*typedVal->getArray())[0].getObject();
    CHECK(row0.find("k")->asInt() == 42);
    CHECK(row0.find("v")->asDouble() == doctest::Approx(3.5));
    CHECK(row0.find("flag")->asBool() == true);

    // 3. 중복 열 거부 & 열 수 불일치 거부
    auto dup = csv::parse("a,a\n1,2\n");
    REQUIRE_FALSE(dup.has_value());
    CHECK(dup.error().code == SerializationErrorCode::DuplicateKey);

    auto mismatch = csv::parse("a,b\n1,2,3\n");
    REQUIRE_FALSE(mismatch.has_value());
    CHECK(mismatch.error().code == SerializationErrorCode::ValidationFailed);

    // 4. 탭 구분자 + 헤더 없음
    csv::ReadOptions tsvOpt;
    tsvOpt.delimiter = '\t';
    tsvOpt.hasHeader = false;
    auto tsv = csv::parse("x\ty\n1\t2\n", tsvOpt);
    REQUIRE(tsv.has_value());
    CHECK(tsv->headers.empty());
    REQUIRE(tsv->rows.size() == 2u);

    // 5. 스트리밍 파싱 및 조기 중단
    const std::string streamData = "k,v\n1,a\n2,b\n3,c\n";
    MemoryInputStream mis(std::span<const u8>(
        reinterpret_cast<const u8*>(streamData.data()), streamData.size()));
    usize visited = 0;
    auto st = csv::parseStream(mis, [&](usize idx, const std::vector<std::string>&) {
        ++visited;
        return idx < 1u; // 2개 행(0, 1)만 읽고 조기 중단
    });
    REQUIRE(st.has_value());
    CHECK(visited == 2u);
}
