# Serivexa

**Serivexa** is a standalone C++23 serialization SDK built on [Axiontela](https://github.com/blackvrice/Axiontela):
one mapping layer for your types, and strict, deterministic JSON and binary formats that are safe to feed with
untrusted input.

> 상태: **v1.0.0 (릴리스 후보)** (Axiontela **v1.0.2** `abi_v1` 기반). SemVer 1.x ABI 동결 (`serivexa::abi_v1`, `SERIVEXA_ABI_TAG="1"`, `SameMajorVersion`, C11 ABI `v1`).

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

## What you get (v1.0.0)

| Module | Target | What |
|---|---|---|
| Base | `Serivexa::Base` | `SerializationError`, `SerializationLimits`, `CancelToken`, `ByteInputStream`/`ByteOutputStream`, strict UTF-8 & Base64, **`FormatCapabilities` & `detectFormat`** |
| DataModel | `Serivexa::DataModel` | `Value` (ordered `Object`, `visit`, deterministic `hash()`), non-owning `ValueView`, **Common Value `Delta` / `diffValue` / `applyDelta` / `IncrementalSnapshot`** |
| Archive | `Serivexa::Archive` | Format-independent mapping (`serialize`, `FieldOptions`), `MigrationRegistry`, `Validation`, `HashSink`, **`SchemaRegistry` & bidirectional `analyzeCompatibility`**, **optional `JobSystem` `BatchCodec`** |
| Binary | `Serivexa::Binary` | **SVXB** self-describing binary, streaming SVXB, `BitPackWriter`/`BitPackReader` & `quantizeBits`, and **Genesyra legacy codec** |
| Json | `Serivexa::Json` | Strict RFC 8259 parser (SAX + DOM, JSONC), JSON Pointer / Patch / Merge Patch, **JSON Schema Draft 2020-12** (`JsonSchema.hpp`), Streaming JSON & JSON Lines |
| Cbor | `Serivexa::Cbor` | RFC 8949 CBOR encoder/decoder & object serialization (`Cbor.hpp`) |
| Csv | `Serivexa::Csv` | Optional RFC 4180 CSV parser/writer (BOM, quotes, embedded newlines, streaming, string-preserving or explicit `inferTypes`) |
| **C11 ABI** | `Serivexa::C` | Pure C11 shared library (`serivexa_c.h`, opaque `svx_value`, JSON/SVXB/CBOR roundtrip, deterministic hash, C#/Python/Rust/Nova FFI examples) |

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

or point `CMAKE_PREFIX_PATH` at unpacked Serivexa and Axiontela packages and `find_package(Serivexa 1.0 CONFIG REQUIRED)` (or `COMPONENTS C` for the pure C11 ABI).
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
