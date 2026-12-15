// 결정적 변형 퍼저 (libFuzzer 없이 CI 에서 도는 회귀). 시드 문서를 무작위로 변형해 각 디코더에 넣고,
// 크래시가 없을 것과 함께 "받아들인 입력은 정규형으로 왕복한다" 를 검사한다. 사용법: SerivexaFuzzSmoke [반복 횟수] [시드]
#include "support/RandomValue.hpp"

#include <serivexa/archive/Migration.hpp>
#include <serivexa/binary/Binary.hpp>
#include <serivexa/binary/BinaryStream.hpp>
#include <serivexa/binary/LegacyCodec.hpp>
#include <serivexa/json/Json.hpp>
#include <serivexa/json/JsonStream.hpp>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

using namespace serivexa;
namespace bin = serivexa::binary;
namespace json = serivexa::json;
using serivexa::test::Rng;

namespace {

int g_failures = 0;

void fail(const char* what, usize iteration) {
    std::fprintf(stderr, "fuzz: property violated: %s (iteration %zu)\n", what, iteration);
    ++g_failures;
}

template <class Bytes>
void mutate(Bytes& b, Rng& rng) {
    const u64 ops = 1 + rng.below(4);
    for (u64 k = 0; k < ops; ++k) {
        switch (rng.below(6)) {
        case 0:
            if (!b.empty()) {
                b[rng.below(b.size())] = static_cast<typename Bytes::value_type>(rng.next());
            }
            break;
        case 1:
            if (!b.empty()) {
                b[rng.below(b.size())] ^= static_cast<typename Bytes::value_type>(1u << rng.below(8));
            }
            break;
        case 2:
            b.insert(b.begin() + static_cast<std::ptrdiff_t>(rng.below(b.size() + 1)),
                     static_cast<typename Bytes::value_type>(rng.next()));
            break;
        case 3:
            if (!b.empty()) {
                b.erase(b.begin() + static_cast<std::ptrdiff_t>(rng.below(b.size())));
            }
            break;
        case 4:
            b.resize(rng.below(b.size() + 1));
            break;
        default:
            if (b.size() >= 2) { // 구간 복제 (중첩 · 반복 구조를 만든다)
                const usize from = rng.below(b.size());
                const usize len = 1 + rng.below(std::min<usize>(8, b.size() - from));
                Bytes piece(b.begin() + static_cast<std::ptrdiff_t>(from),
                            b.begin() + static_cast<std::ptrdiff_t>(from + len));
                b.insert(b.begin() + static_cast<std::ptrdiff_t>(rng.below(b.size() + 1)), piece.begin(), piece.end());
            }
            break;
        }
    }
}

struct Legacy {
    std::vector<i32> a;
    std::string s;
    bool flag = false;
    std::array<f32, 2> v{};
    template <class A>
    void serialize(A& ar) {
        ar.field("a", a);
        ar.field("s", s);
        ar.field("flag", flag);
        ar.field("v", v);
    }
};

} // namespace

int main(int argc, char** argv) {
    const usize iterations = argc > 1 ? static_cast<usize>(std::strtoull(argv[1], nullptr, 10)) : 10000;
    const u64 seed = argc > 2 ? std::strtoull(argv[2], nullptr, 10) : 0xF022;
    Rng rng(seed);
    usize acceptedBin = 0;
    usize acceptedJson = 0;

    for (usize i = 0; i < iterations; ++i) {
        const Value seedDoc = test::randomValue(rng, test::RandomValueOptions{.maxDepth = 4, .maxWidth = 4});

        // SVXB: 받아들였다면 디코드 → 인코드가 원래 payload 와 같아야 한다 (정규형)
        auto bytes = *bin::encode(seedDoc, bin::WriteOptions{.header = false});
        mutate(bytes, rng);
        if (auto d = bin::decode(bytes, bin::ReadOptions{.header = false})) {
            ++acceptedBin;
            auto again = bin::encode(d->value, bin::WriteOptions{.header = false});
            if (!again) {
                fail("SVXB accepted input cannot be re-encoded", i);
            } else if (auto d2 = bin::decode(*again, bin::ReadOptions{.header = false}); !d2 || *bin::encode(d2->value, bin::WriteOptions{.header = false}) != *again) {
                fail("SVXB re-encoding is not stable", i);
            } else if (std::find(bytes.begin(), bytes.end(), u8{0x06}) == bytes.end() && *again != bytes) {
                // F32 태그 (0x06) 는 Value 에서 f64 가 되어 F64 로 다시 쓰인다 — 그 밖에는 바이트가 정규형이어야 한다
                fail("SVXB accepted input is not canonical", i);
            }
        }
        auto framed = *bin::encode(seedDoc, bin::WriteOptions{.checksum = rng.chance(50)});
        mutate(framed, rng);
        (void)bin::decode(framed);

        // JSON: 받아들였다면 write → parse 가 같은 값
        std::string text = *json::write(seedDoc, json::WriteOptions{.indent = rng.chance(50) ? 2 : -1,
                                                                      .binary = json::BinaryPolicy::Base64String});
        mutate(text, rng);
        const json::ParseOptions po = rng.chance(30) ? json::ParseOptions::jsonc() : json::ParseOptions{};
        if (auto p = json::parse(text, po)) {
            ++acceptedJson;
            auto w = json::write(*p);
            if (!w) {
                fail("JSON accepted input cannot be written", i);
            } else if (auto p2 = json::parse(*w); !p2 || !(*p2 == *p)) {
                fail("JSON write/parse is not a round trip", i);
            }
        }

        // legacy 코덱 (Genesyra 와이어 형식)
        std::vector<u8> lb = *binary::legacy::serialize(Legacy{{1, -2}, "abc", true, {1.f, 2.f}});
        mutate(lb, rng);
        if (auto l = binary::legacy::deserialize<Legacy>(lb)) {
            auto again = binary::legacy::serialize(*l);
            if (!again) {
                fail("legacy accepted input cannot be written", i);
            }
        }

        // v0.2.0 신규 경로 퍼징 (스트리밍 JSON · JSON Lines · BinaryStream · BinaryValueView · JSON Patch · Migration)
        {
            // 1) IncrementalJsonParser (임의 청크 분할)
            json::IncrementalJsonParser inc(po);
            const usize step = 1 + rng.below(16);
            Status feedOk;
            for (usize pos = 0; pos < text.size(); pos += step) {
                feedOk = inc.feed(std::string_view(text).substr(pos, std::min(step, text.size() - pos)));
                if (!feedOk) {
                    break;
                }
            }
            if (feedOk) {
                (void)inc.finish();
            }

            // 2) JsonLinesReader
            MemoryInputStream jlin(text);
            json::JsonLinesReader jlr(jlin, po);
            for (int rec = 0; rec < 4; ++rec) {
                auto r = jlr.nextValue();
                if (!r || !r->has_value()) {
                    break;
                }
            }

            // 3) BinaryStream & BinaryValueView
            MemoryInputStream binIn(framed);
            (void)bin::readStream(binIn);
            if (auto view = bin::BinaryValueView::fromFrame(framed)) {
                (void)view->find("a");
                (void)view->at(0);
            }

            // 4) JSON Patch (변형 입력에 대한 크래시/예외 없음 검증)
            if (auto patchDoc = json::parse(text)) {
                Value target = seedDoc;
                (void)json::applyPatch(target, *patchDoc);
            }

            // 5) Schema Migration (임의 데이터에 대한 안전성 검증)
            if (i % 16 == 0) {
                MigrationRegistry reg;
                (void)reg.addStep("Fuzz", {1}, {2}, [](Value& d) -> Status {
                    (void)migration::renameField(d, "a", "b");
                    (void)migration::addFieldWithDefault(d, "extra", 1);
                    return {};
                });
                Value copy = seedDoc;
                (void)reg.migrate("Fuzz", copy, {1}, {2});
            }
        }
    }
    std::printf("fuzz smoke: %zu iterations, seed %llu, SVXB accepted %zu, JSON accepted %zu, failures %d\n", iterations,
                static_cast<unsigned long long>(seed), acceptedBin, acceptedJson, g_failures);
    return g_failures == 0 ? 0 : 1;
}
