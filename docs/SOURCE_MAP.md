# Serivexa Source Map

AI 에이전트와 개발자가 전체 저장소를 불필요하게 탐색하지 않고 필요한 파일로 즉시 이동하기 위한 지도.

## 루트 설정 · 빌드 · 패키징

| 경로 | 역할 |
|---|---|
| `CMakeLists.txt` | 프로젝트 버전 (`0.2.0`), 옵션, Axiontela 의존성, 모듈 및 테스트/벤치마크/설치 진입점 |
| `CMakePresets.json` | Windows MSVC / ASan / Axiontela SOURCE / Linux GCC·Clang / macOS AppleClang 프리셋 |
| `axiontela.lock.json` | 고정된 Axiontela 버전 (`0.3.0`) 및 플랫폼 패키지 URL · SHA-256 |
| `cmake/SerivexaModuleGraph.cmake` | 모듈 의존 그래프 단일 진실원 (타깃 생성 + 린트 검사) |
| `cmake/Version.hpp.in` | 생성 버전 헤더 및 ABI 인라인 이름공간 (`serivexa::abi_v0_2`) |
| `tools/package.cmake` | Debug + Release 통합 바이너리 SDK 패키지 및 `manifest.json` · `checksums.sha256` 생성 |
| `tools/test_consumer.cmake` | 외부 소비자 프로젝트 검증 (`find_package` + `LOCKFILE` 모드) |
| `tools/check_module_deps.cmake` | 모듈 간 include 방향 · 포맷 격리 · 공개 헤더 청정성 검사 |

## 공개 헤더 (`include/serivexa/`) 및 구현 (`src/`)

| 모듈 | 공개 헤더 | 구현 |
|---|---|---|
| **Base** | `Types.hpp`, `Error.hpp`, `Options.hpp`, `Context.hpp`, `Stream.hpp`, `Utf8.hpp`, `Base64.hpp`, (생성) `Version.hpp` | `src/base/Error.cpp`, `Base64.cpp` |
| **DataModel** | `Value.hpp`, `ValueView.hpp` | `src/datamodel/Value.cpp` |
| **Archive** (헤더 전용) | `Traits.hpp`, `Archive.hpp`, `ValueArchive.hpp`, `FieldDescriptor.hpp`, `Migration.hpp`, `Validation.hpp`, `HashSink.hpp` | — |
| **Binary** | `Binary.hpp`, `BinaryStream.hpp`, `Endian.hpp`, `LegacyCodec.hpp` | `src/binary/Binary.cpp` |
| **Json** | `Json.hpp`, `JsonReader.hpp`, `JsonWriter.hpp`, `JsonPointer.hpp`, `JsonStream.hpp` | `src/json/Parser.cpp`, `Writer.cpp`, `Pointer.cpp`, `Grisu2.inl` |

## 테스트 · 벤치마크 · 문서

- `tests/unit/`: 모듈별 독립 단위 테스트 (`test_error`, `test_base64`, `test_utf8`, `test_stream`, `test_value`, `test_value_view`, `test_archive`, `test_migration_validation_hash`, `test_binary`, `test_legacy_codec`, `test_binary_stream`, `test_json_parse`, `test_json_write`, `test_json_pointer_patch`, `test_json_serialize`, `test_json_stream`)
- `tests/compatibility/`: Genesyra golden, Legacy golden, nlohmann 3.12 상호 운용, Sandbox 오라클
- `tests/security/`: 비정상 입력 (`test_malformed_input`), 한도 (`test_limits`)
- `tests/integration/`: 왕복 (`test_roundtrip`), 결정론 (`test_determinism`), 속성 (`test_property`)
- `tests/fuzz/`: 결정적 변형 퍼저 (`fuzz_smoke.cpp`), libFuzzer 엔트리 (`fuzz_libfuzzer.cpp`)
- `tests/consumer/`: 패키지만으로 빌드되는 외부 소비자 프로젝트
- `benchmarks/`: Release 성능 벤치마크 (`bench_main.cpp`)
- `docs/`: `API.md`, `ARCHITECTURE.md`, `COMPATIBILITY.md`, `DEPENDENCIES.md`, `FORMAT_SPECIFICATION.md`, `SECURITY.md`, `MIGRATION.md`, `DEVELOPMENT_LOG.md`, `performance/BENCHMARK_RESULTS.md`, `roadmap/VERSION_ROADMAP.md`
