# Serivexa

**Serivexa** is a standalone C++23 serialization SDK built on [Axiontela](https://github.com/blackvrice/Axiontela):
one mapping layer for your types, and strict, deterministic JSON and binary formats that are safe to feed with
untrusted input.

> 상태: **v0.2.0** (Axiontela **v0.3.0** 기반). 공개 API 는 0.x 동안 MINOR 마다 바뀔 수 있다 (ABI 이름공간 `serivexa::abi_v0_2`).

```cpp
#include <serivexa/json/Json.hpp>

struct Player {
    std::uint64_t id = 0;
    std::string name;
    int level = 1;

    template <class Archive>
    void serialize(Archive& ar) {
        ar.field("id", id);
        ar.field("name", name);
        ar.field("level", level);
    }
};

auto text = serivexa::json::serialize(Player{1, "Player", 10});      // {"id":1,"name":"Player","level":10}
auto back = serivexa::json::deserialize<Player>(*text);              // SerializationResult<Player>
```

## What you get (v0.2.0)

| Module | Target | What |
|---|---|---|
| Base | `Serivexa::Base` | `SerializationError` (code · context · JSON Pointer path · byte offset · line:column), `SerializationLimits`, `CancelToken`, minimal `ByteInputStream`/`ByteOutputStream` (`Stream.hpp`), strict UTF-8 and Base64 |
| DataModel | `Serivexa::DataModel` | `Value` (ordered `Object` with ≥16 hash index, `visit`, deterministic `hash()`), non-owning `ValueView` / `MutableValueView` |
| Archive | `Serivexa::Archive` | Format-independent mapping (`serialize`, `TypeAdapter`, `CustomSerializer`, std & Axiontela containers, `required`/`aliases`/`deprecated`), **Schema Migration** (`MigrationRegistry`), **Field Validation** (`Validation.hpp`), **Deterministic HashSink** (`HashSink.hpp`) |
| Binary | `Serivexa::Binary` | **SVXB** self-describing tagged binary (header, `dataVersion`, FNV-1a64 checksum, canonical decoding), streaming SVXB & `BinaryValueView`, `deserializeMigrated`, and **Genesyra legacy codec** |
| Json | `Serivexa::Json` | Strict RFC 8259 parser (SAX + DOM, optional JSONC), writer matching `nlohmann::json::dump()` layout, JSON Pointer / Patch / Merge Patch, **Streaming JSON** (`StreamJsonWriter`, `IncrementalJsonParser`, **JSON Lines**) |

Every decoder treats its input as hostile: depth, sizes, element counts and total allocation are bounded
(`SerializationLimits`), and errors are values (`std::expected`), never exceptions or crashes.

## Use it

Serivexa ships as a binary package (static libraries, Debug + Release) that pins the exact Axiontela version it was
built with. In your project, copy `SerivexaDependency.cmake` and `AxiontelaDependency.cmake` (in the package under
`lib/cmake/Serivexa/consumer/`) and pin both SDKs in a lock file:

```cmake
include(cmake/SerivexaDependency.cmake)
serivexa_dependency(MODE PACKAGE LOCKFILE ${CMAKE_SOURCE_DIR}/serivexa.lock.json COMPONENTS Json)
target_link_libraries(app PRIVATE Serivexa::Json)
```

or point `CMAKE_PREFIX_PATH` at unpacked Serivexa and Axiontela packages and `find_package(Serivexa 0.3 CONFIG REQUIRED)`.
See [docs/QUICKSTART.md](docs/QUICKSTART.md) and [docs/DEPENDENCIES.md](docs/DEPENDENCIES.md).

## Build from source

Requirements: CMake ≥ 3.28, Ninja, a C++23 compiler (MSVC 19.44 / VS 2022 17.14, GCC 14, Clang 19, AppleClang 16).

```powershell
.\build.cmd --preset windows-msvc                # Axiontela from the pinned package (axiontela.lock.json)
.\build.cmd --build --preset windows-msvc-debug
.\build.cmd ctest --preset windows-msvc-debug
```

`build.cmd` runs the commands inside a VS 2022 developer environment; on Linux/macOS use `cmake --preset linux-gcc`
etc. directly. Use the `windows-msvc-axiontela-source` preset to build against a local Axiontela checkout.

## Documentation

- [Quickstart](docs/QUICKSTART.md) · [API](docs/API.md) · [Architecture](docs/ARCHITECTURE.md)
- [Format specification (SVXB, JSON, legacy)](docs/FORMAT_SPECIFICATION.md) · [Security](docs/SECURITY.md) ·
  [Compatibility](docs/COMPATIBILITY.md)
- [Dependencies (Axiontela)](docs/DEPENDENCIES.md) · [Genesyra migration plan](docs/MIGRATION.md) ·
  [Genesyra analysis](docs/analysis/GENESYRA_ANALYSIS.md)
- [Roadmap](docs/roadmap/ROADMAP.md) · [Changelog](CHANGELOG.md) · [Development log](docs/DEVELOPMENT_LOG.md)

## License

MIT — see [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
