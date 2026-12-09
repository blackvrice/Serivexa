#include <doctest/doctest.h>

#include <serivexa/base/Context.hpp>
#include <serivexa/base/Error.hpp>
#include <serivexa/base/Options.hpp>

using namespace serivexa;

TEST_CASE("Error: describe includes source, line, offset and field path") {
    SerializationError e;
    e.code = SerializationErrorCode::TypeMismatch;
    e.message = "expected integer";
    e.source = "config.json";
    e.line = 3;
    e.column = 7;
    e.byteOffset = 21;
    e.fieldPath = "/level";
    CHECK(e.describe() == "TypeMismatch: expected integer [config.json:3:7, offset 21, at /level]");
    SerializationError bare;
    bare.code = SerializationErrorCode::UnexpectedEnd;
    bare.message = "truncated";
    CHECK(bare.describe() == "UnexpectedEnd: truncated");
}

TEST_CASE("Error: converts to Axiontela error codes") {
    CHECK(toAxiontelaCode(SerializationErrorCode::InvalidSyntax) == axiontela::ErrorCode::ParseError);
    CHECK(toAxiontelaCode(SerializationErrorCode::LimitExceeded) == axiontela::ErrorCode::OutOfRange);
    CHECK(toAxiontelaCode(SerializationErrorCode::Unsupported) == axiontela::ErrorCode::Unsupported);
    CHECK(toAxiontelaCode(SerializationErrorCode::VersionMismatch) == axiontela::ErrorCode::VersionMismatch);
    SerializationResult<int> r = makeError(SerializationErrorCode::MissingField, "x");
    auto a = toAxiontelaResult(std::move(r));
    REQUIRE(!a);
    CHECK(a.error().code == axiontela::ErrorCode::ValidationFailed);
    CHECK(a.error().message == "MissingField: x");
    // 모든 코드에 이름이 있다
    for (u16 c = 0; c <= static_cast<u16>(kLastSerializationErrorCode); ++c) {
        CHECK(errorCodeName(static_cast<SerializationErrorCode>(c)) != "");
    }
}

TEST_CASE("Context: field path renders as JSON Pointer with escaping") {
    FieldPath p;
    CHECK(p.toPointer().empty());
    p.pushKey("players");
    p.pushIndex(0);
    p.pushKey("a/b~c");
    CHECK(p.toPointer() == "/players/0/a~1b~0c");
    p.pop();
    CHECK(p.toPointer() == "/players/0");
}

TEST_CASE("Context: depth and allocation limits") {
    SerializationOptions opt;
    opt.limits.maxDepth = 2;
    opt.limits.maxTotalAllocation = 100;
    DeserializationContext ctx(opt);
    CHECK(ctx.enter());
    CHECK(ctx.enter());
    auto third = ctx.enter();
    REQUIRE(!third);
    CHECK(third.error().code == SerializationErrorCode::LimitExceeded);
    CHECK(ctx.allocate(60));
    CHECK(!ctx.allocate(41));
    CHECK(ctx.allocate(40));
    CHECK(!ctx.allocate(std::numeric_limits<usize>::max()));
}

TEST_CASE("Options: TypeId is a stable FNV-1a of the name") {
    CHECK(TypeId::fromName("Player").value == axiontela::fnv1a64("Player"));
    CHECK(TypeId::fromName("") .value == 0xcbf29ce484222325ull);
    CHECK(formatName(FormatType::Json) == "json");
    CHECK(DataVersion{2} > DataVersion{1});
}
