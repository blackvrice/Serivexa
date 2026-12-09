# Quickstart

## 1. 프로젝트에 연결

바이너리 패키지 (`Serivexa-0.1.0-<platform>.zip`) 는 자신이 빌드된 Axiontela 버전 (0.1.0) 을 정확히 요구한다.

**잠금 파일 방식 (권장)** — 패키지의 `lib/cmake/Serivexa/consumer/` 에서 `SerivexaDependency.cmake` 와
`AxiontelaDependency.cmake` 를 저장소의 `cmake/` 에 복사하고, 두 SDK 를 잠근다:

```json
{
  "format": 1,
  "sdks": {
    "Axiontela": { "version": "0.1.0", "packages": { "windows-x64-msvc": {
      "url": "https://github.com/blackvrice/Axiontela/releases/download/v0.1.0/Axiontela-0.1.0-windows-x64-msvc.zip",
      "sha256": "3bf6b08b484232eec4cd32c6b7fee3c743ff1d977d1d62f22ea14fd5a4791bca" } } },
    "Serivexa": { "version": "0.1.0", "packages": { "windows-x64-msvc": {
      "url": "https://github.com/blackvrice/Serivexa/releases/download/v0.1.0/Serivexa-0.1.0-windows-x64-msvc.zip",
      "sha256": "<패키지 .zip.sha256 의 값>" } } }
  }
}
```

```cmake
cmake_minimum_required(VERSION 3.28)
project(App LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
include(cmake/SerivexaDependency.cmake)
serivexa_dependency(MODE PACKAGE LOCKFILE ${CMAKE_SOURCE_DIR}/serivexa.lock.json COMPONENTS Json Binary)
add_executable(app main.cpp)
target_link_libraries(app PRIVATE Serivexa::Json Serivexa::Binary)
```

**설치된 패키지 방식** — 두 패키지를 풀고 `-DCMAKE_PREFIX_PATH="<Serivexa>;<Axiontela>"`, 그리고
`find_package(Serivexa 0.1 CONFIG REQUIRED)`.

## 2. 타입 기술 — 한 번

```cpp
#include <serivexa/json/Json.hpp>
#include <serivexa/binary/Binary.hpp>

struct Player {
    std::uint64_t id = 0;
    std::string name;
    int level = 1;
    std::optional<std::string> guild;
    std::vector<std::string> inventory;

    template <class Archive>
    void serialize(Archive& ar) {
        ar.field("id", id);
        ar.field("name", name);
        ar.field("level", level);
        ar.field("guild", guild);
        ar.fieldOr("inventory", inventory, std::vector<std::string>{});
    }
};
```

## 3. JSON

```cpp
namespace json = serivexa::json;
auto text = json::serialize(player, json::WriteOptions{.indent = 2});   // SerializationResult<std::string>
auto back = json::deserialize<Player>(*text);                         // SerializationResult<Player>
if (!back) {
    std::println("{}", back.error().describe());   // "TypeMismatch: … [player.json:1:30, offset 29, at /level]"
}
auto doc = json::parse(R"({"a": [1, 2]})");          // 동적 문서 (Value)
auto two = (*doc)["a"][1].asInt();                   // 2
```

## 4. 바이너리 (SVXB)

```cpp
namespace bin = serivexa::binary;
bin::WriteOptions w;
w.checksum = true;                              // FNV-1a64 — 손상 검출
w.dataVersion = serivexa::DataVersion{3};       // 응용의 스키마 버전
auto bytes = bin::serialize(player, w);         // SerializationResult<std::vector<u8>>
auto header = bin::readHeader(*bytes);          // dataVersion 으로 마이그레이션 분기
auto back = bin::deserialize<Player>(*bytes);
```

## 5. 신뢰할 수 없는 입력

기본 상한은 안전한 쪽이다 ([SECURITY.md](SECURITY.md)). 입력 성격에 맞게 더 조인다:

```cpp
json::ParseOptions o;
o.serialization.limits.maxInputBytes = 64 * 1024;
o.serialization.limits.maxDepth = 16;
o.serialization.unknownFields = serivexa::UnknownFieldPolicy::Error;   // 기본
o.serialization.source = "request";                                    // 오류 메시지의 출처
auto req = json::deserialize<Request>(body, o);
```

## 6. 예제

`examples/quickstart_json.cpp`, `examples/quickstart_binary.cpp` (빌드 · 실행이 테스트에 포함된다).
