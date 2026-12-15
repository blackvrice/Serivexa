#include <doctest/doctest.h>

#include <atomic>
#include <string>
#include <vector>

#include <serivexa/json/JsonStream.hpp>

using namespace serivexa;

namespace {

struct LogEntry {
    u64 id = 0;
    std::string message;
    i32 severity = 0;

    template <class A>
    void serialize(A& ar) {
        ar.field("id", id);
        ar.field("message", message);
        ar.field("severity", severity);
    }
    friend bool operator==(const LogEntry&, const LogEntry&) = default;
};

} // namespace

TEST_CASE("Json v0.2: StreamJsonWriter and parseStream/deserializeStream") {
    LogEntry src{42, "streaming hello 한국어", 2};
    std::string outText;
    StringOutputStream outStream(outText);

    json::WriteOptions wopts;
    wopts.indent = 2;
    REQUIRE(json::serializeStream(outStream, src, wopts).has_value());
    CHECK_FALSE(outText.empty());

    MemoryInputStream inStream(outText);
    auto restored = json::deserializeStream<LogEntry>(inStream, {}, 7); // 7바이트 작은 청크로 분할 읽기
    REQUIRE(restored.has_value());
    CHECK(*restored == src);
}

TEST_CASE("Json v0.2: IncrementalJsonParser byte-by-byte UTF-8 and nested chunks") {
    const std::string text = R"({"msg":"안녕하세요 🌍","nums":[1,2,3.5,true,null]})";
    json::IncrementalJsonParser parser;
    // 1바이트씩 공급 (멀티바이트 UTF-8 중간 분할 포함)
    for (const char c : text) {
        REQUIRE(parser.feed(std::string_view(&c, 1)).has_value());
    }
    auto val = parser.finish();
    REQUIRE(val.has_value());
    CHECK(*(*val)["msg"].asString() == "안녕하세요 🌍");
    CHECK((*val)["nums"].size() == 5);
}

TEST_CASE("Json v0.2: JsonLinesWriter and JsonLinesReader streaming") {
    std::vector<LogEntry> entries{
        {1, "boot", 0},
        {2, "connect", 1},
        {3, "ready", 2},
    };

    std::string ndjson;
    StringOutputStream out(ndjson);
    json::JsonLinesWriter writer(out);
    for (const auto& e : entries) {
        REQUIRE(writer.writeRecord(e).has_value());
    }
    REQUIRE(writer.flush().has_value());
    CHECK(writer.recordsWritten() == 3);

    // 빈 줄과 CRLF 섞여도 정상 처리
    ndjson += "\r\n  \n";

    MemoryInputStream in(ndjson);
    json::JsonLinesReader reader(in);
    std::vector<LogEntry> decoded;
    while (true) {
        auto item = reader.next<LogEntry>();
        REQUIRE(item.has_value());
        if (!item->has_value()) {
            break;
        }
        decoded.push_back(std::move(**item));
    }
    CHECK(decoded == entries);
    CHECK(reader.recordsRead() == 3);

    // 취소 테스트
    std::atomic<bool> cancelFlag{true};
    json::ParseOptions popts;
    popts.serialization.cancel = CancelToken::fromFlag(cancelFlag);
    MemoryInputStream in2(ndjson);
    json::JsonLinesReader cancelledReader(in2, popts);
    auto cRes = cancelledReader.nextValue();
    REQUIRE_FALSE(cRes.has_value());
    CHECK(cRes.error().code == SerializationErrorCode::Cancelled);
}
