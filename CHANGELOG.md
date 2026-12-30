# Changelog

형식: [Keep a Changelog](https://keepachangelog.com/), 버전: [SemVer](https://semver.org/) (1.x 는 MAJOR 기준 ABI 호환, 0.x 는 MINOR 가 호환을 깰 수 있다).

## [1.0.0] — 2026-12-30 (Release Candidate)

SemVer 1.x ABI 동결 (`serivexa::abi_v1`, `SERIVEXA_ABI_TAG="1"`, `SameMajorVersion`) 및 Axiontela `1.0.2` (`abi_v1`) 호환.

### Added
- **Base (`FormatCapabilities.hpp`)**: `FormatKind`, `formatCapabilities()`, 안전한 `detectFormat()` (손상된 SVXB 헤더·모호한 입력은 `Unknown` 반환).
- **Archive (`SchemaRegistry.hpp`, `BatchCodec.hpp`)**: `TypeDescriptor`, `SchemaRegistry`(중복·별칭 충돌 검출), 양방향 `analyzeCompatibility(old, new)`, 선택적 `Axiontela::JobSystem*` 주입 결정론 배치 처리(`runBatchSequential`/`runBatchParallel`).
- **DataModel (`Delta.hpp`)**: 공통 `Value` 차이 계산/적용(`diffValue`, `applyDelta`, `apply(A, diff(A, B)) == B`), 해시·예산 검증 시 원본 보존, 자동 Full/Incremental 선택 `IncrementalSnapshot`.
- **Binary (`BitPack.hpp`) & Cbor (`Cbor.hpp`) & Json (`JsonSchema.hpp`)**: v0.3 확장 모듈 통합 및 단일 매핑 3종 포맷 왕복 예제(`examples/multi_format_roundtrip.cpp`).
- **Csv (`Serivexa::Csv`, `csv/Csv.hpp`)**: 선택적 RFC 4180 CSV 파서/라이터 (BOM, 따옴표 이스케이프, 필드 내 줄바꿈, 중복 열/열 수 불일치 검출, 행 단위 스트리밍, 기본 문자열 보존 및 명시적 `inferTypes`).
- **C11 ABI (`Serivexa::C`, `serivexa_c.h`)**: 순수 C11 공유 라이브러리(불투명 `svx_value`, JSON/SVXB/CBOR 왕복, 결정론 해시, 한도, 스레드 로컬 오류 메시지), `COMPONENTS C` / `OPTIONAL_COMPONENTS C` 지원, Python(`ctypes` 실측 완료)/C#/Rust/Nova FFI 예제(`examples/ffi/`).
- **Packaging**: SPDX 2.3 SBOM (`sbom.spdx.json`), `manifest.json` C ABI 메타데이터, 6종 소비자 검증(`Json`/`Binary`/`Cbor`/`Csv`/`Core`/`C11`) 및 설치 폴더 이동 독립 재빌드 검증.

### Changed
- **ABI**: `serivexa::abi_v0_3` → **`serivexa::abi_v1`** (`SERIVEXA_ABI_TAG = "1"`, `SameMajorVersion`).
- **의존성**: Axiontela 1.x `SameMajorVersion` 검증 지원 (`Axiontela 1.0.2` `SOURCE` 및 `SYSTEM` 로컬 패키지 검증 완료).

## [0.2.0] — 2026-12-15

스키마 진화 · 필드 검증 · 결정론적 해시 · 스트리밍 직렬화 · Axiontela v0.3.0 연동.

### Added

- **Base**:
  - `SerializationErrorCode` 확장 (`Cancelled`, `ValidationFailed`, `MigrationFailed`, `IoError`; 기존 코드 값 불변).
  - `SerializationError::context` 및 체인 빌더 (`withPath`, `withSource`, `withContext`, `withOffset`, `withLineColumn`), `makeErrorAt(..., line, column)`.
  - 경량 비소유 취소 토큰 `CancelToken` (`fromFlag`, `from<T>` — `axiontela::CancellationToken` 등 0-overhead 연동) 및 `SerializationOptions::cancel`.
  - `base/Stream.hpp`: 포맷 독립 최소 바이트 스트림 추상화 (`ByteInputStream`, `ByteOutputStream`, `MemoryInputStream`, `MemoryOutputStream`, `StringOutputStream`, `BufferedInputStream`, `BufferedOutputStream`, `StdIStreamAdapter`, `StdOStreamAdapter`, `readExact`, `writeAll`).
- **DataModel**:
  - `Object` 16개 이상 오픈-어드레싱 해시 색인 (`find`/`set`/`insert`/`erase`/`sortKeys` 일관성 유지, 삽입 순서 보존).
  - `Value::visit`, 결정론적 `Value::hash()` / `hashValue()` / `std::hash<Value>`, 제자리 수정 헬퍼 (`ensureObject`, `ensureArray`, `set`, `pushBack`, `erase`, `atKey`, `atIndex`), non-const 스칼라 접근자.
  - `datamodel/ValueView.hpp`: 비소유 뷰 `ConstValueView` (`ValueView`) · `MutableValueView` (수명 규칙 명시, `toOwned()` 소유권 분리).
- **Archive**:
  - 컨테이너 확장: `std::list`, `std::deque`, `axiontela::StaticVector<T, N>`, `axiontela::FlatMap<K, V>`, `axiontela::FlatSet<K>`.
  - `FieldOptions` 확장: `required`, `deprecated`, `aliases` (별칭 기반 역직렬화 fallback) 및 `FieldDescriptor` 반영.
  - `archive/Migration.hpp`: `MigrationRegistry`, `MigrationStep`, `TypeVersion`, 최단 체인 탐색 (`v1 → v2 → v3`), 누락 단계/미래 버전 거부, 후행 검증기, 필드 변환 헬퍼 (`renameField`, `removeField`, `addFieldWithDefault`, `convertField`, `migrateNestedObject`, `migrateArrayElements`, `detectVersion`).
  - `archive/Validation.hpp`: `ObjectValidator`, `ValueValidator`, `ValidationReport`, 내장 검증기 (`range`, `stringLength`, `nonEmptyString`, `arrayLength`, `enumIn`, `custom`), 중첩 경로 JSON Pointer 보고.
  - `archive/HashSink.hpp`: Archive 기반 결정론적 FNV-1a 64 `HashSink` / `hashObject` (정규 필드 순서, `FloatHashPolicy::ExactIeee` / `CanonicalZeroAndNaN` / `Quantized`).
- **Json**:
  - `json/JsonStream.hpp`: `StreamJsonWriter`, `serializeStream`, `writeStream`, `IncrementalJsonParser`, `parseStream`, `deserializeStream`, `JsonLinesWriter`, `JsonLinesReader` (NDJSON).
- **Binary**:
  - `binary/BinaryStream.hpp`: 다중 SVXB 프레임 경계 안전 `writeStream` / `serializeStream` / `readStream` / `deserializeStream`, SVXB `dataVersion` 연동 `deserializeMigrated<T>`, 복사 없는 `BinaryValueView`.
- **성능 · 테스트 · 벤치마크**:
  - `benchmarks/`: 자체 경량 Release 벤치마크 하네스 (Serivexa JSON vs nlohmann/json 3.12.0 vs SVXB Binary, JSON Lines, Axiontela `JobSystem` 4스레드 병렬 배치).
  - `tests/fuzz/`: `fuzz_smoke.cpp` v0.2.0 신규 경로 확대 및 `SERIVEXA_ENABLE_FUZZING` libFuzzer 타깃 (`fuzz_libfuzzer.cpp`).

### Changed

- **의존성**: Axiontela `0.1.0` → **`0.3.0`** (`axiontela.lock.json`, `SerivexaConfig`, `manifest.json`).
- **ABI**: `serivexa::abi_v0_1` → **`serivexa::abi_v0_2`** (`SERIVEXA_ABI_TAG = "0.2"`).
- **성능 최적화**: `json::appendDouble`/`appendExponent` 스택 버퍼 전환 및 `FieldPath::pushKey` 비할당 `std::string_view` 전환으로 1 MB JSON 직렬화 힙 할당 31,107회 → 35회(889배 감소), 처리량 80.7 → 172.9 MB/s (2.14x 향상).

## [0.1.0] — 2026-12-09

첫 릴리스.

### Added

- **Base**: `SerializationError` (코드 23종 · JSON Pointer 경로 · 출처 · 바이트 오프셋 · 줄:열, Axiontela `Error` 다리),
  `SerializationLimits` (입력 · 깊이 · 문자열 · binary · 배열 · 객체 · 총 할당 · 출력), `SerializationOptions`
  (결정론, 모르는 / 없는 필드 정책), 문맥 · `DepthGuard`, 엄격 UTF-8 검증, RFC 4648 Base64, 생성 `Version.hpp`.
- **DataModel**: `Value` (null · bool · i64 · u64 · f64 · string · binary · array · object), 순서 보존 `Object`
  (16개부터 해시 색인), 손실 없는 접근자, 재귀 키 정렬.
- **Archive**: 포맷 독립 매핑 — 멤버 / 자유 `serialize`, `TypeAdapter`, `CustomSerializer`, std 타입 전반
  (optional · variant · monostate · pair · tuple · array · vector · set · unordered_set · map · unordered_map · span),
  Axiontela `FixedString` · `SmallVector`, `fieldOr` · 선택 필드, 필드 정책, 할당 예산, `toValue` / `fromValue`,
  `describeFields`.
- **Binary**: SVXB v1 (헤더 · dataVersion · FNV-1a64 체크섬 · 정규형 디코딩 · 상한), Genesyra legacy 코덱
  (Sandbox `BinaryCodec` 과 바이트 동일), 엔디안 · zigzag 헬퍼.
- **Json**: 엄격 RFC 8259 파서 (SAX + DOM, JSONC 옵션, 중복 키 · 큰 정수 정책, 오류 줄:열 + JSON Pointer),
  nlohmann `dump()` 배치의 작성기 (`DoubleFormat::Shortest` / `NlohmannCompatible`, ensureAscii, 비유한 수 · binary
  정책), 객체 매핑, JSON Pointer · Patch (원자적) · Merge Patch.
- Axiontela 0.1.0 고정 의존 (`axiontela.lock.json`, PACKAGE / SYSTEM / SOURCE), 소비자용 `SerivexaDependency.cmake`.
- 바이너리 패키지 (`tools/package.cmake`: Debug + Release, manifest · checksums · 심볼), 소비자 검증
  (`tools/test_consumer.cmake`: find_package 와 잠금 파일 두 경로).
- 테스트: 단위 (모듈별), Sandbox 오라클, nlohmann 상호 운용, Genesyra golden, 보안 · 상한, 통합 · 결정론 · 속성,
  결정적 퍼저, 예제, 모듈 의존 검사.
- 문서: README, API, QUICKSTART, ARCHITECTURE, FORMAT_SPECIFICATION, SECURITY, COMPATIBILITY, DEPENDENCIES,
  MIGRATION, Genesyra 분석, ROADMAP, DEVELOPMENT_LOG.
