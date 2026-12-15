# Serivexa 통합 버전 로드맵

기존 `ROADMAP.md` 와 v1.0.0 장기 버전별 개발 계획을 통합 관리한다.

## 완료된 버전

### v0.1.0 — 기반 (완료, 2026-12-09)
- Base · DataModel · Archive · Binary (SVXB v1 + Genesyra Legacy Codec) · Json (RFC 8259 SAX/DOM, JSONC, Pointer/Patch/Merge Patch)
- Axiontela 0.1.0 고정 의존, Windows 바이너리 패키지, Sandbox 오라클 호환성 검증

### v0.2.0 — Schema Evolution, Validation, HashSink & Streaming (완료, 2026-12-15)
- Axiontela `0.3.0` 의존성 업그레이드, ABI `serivexa::abi_v0_2`
- Base: 오류 코드 확장(`Cancelled`/`ValidationFailed`/`MigrationFailed`/`IoError`), `CancelToken`, 최소 `ByteInputStream`/`ByteOutputStream`
- DataModel: `Object` ≥16 해시 색인, `Value::visit`, 결정론적 `Value::hash()`, 비소유 `ValueView`/`MutableValueView`
- Archive: `std::list`/`std::deque`/`StaticVector`/`FlatMap`/`FlatSet`, `FieldOptions` (`required`/`aliases`/`deprecated`)
- Schema Migration (`MigrationRegistry` + SVXB `dataVersion` 연동)
- Field Validation (`ObjectValidator`, `ValueValidator`, `validators::range` 등)
- Deterministic `HashSink` (`FloatHashPolicy::ExactIeee` / `CanonicalZeroAndNaN` / `Quantized`)
- Streaming JSON (`StreamJsonWriter`, `IncrementalJsonParser`, JSON Lines) & Streaming Binary (`BinaryStream`, `BinaryValueView`)
- 성능 최적화 (1 MB JSON Write 2.14x 가속, 할당 889x 감소), Release 벤치마크, 강화된 퍼저 + libFuzzer 타깃

## 예정된 버전

### v0.3.0 — Binary Format Expansion
- Bit-packed Serialization (Axiontela `BitWriter`/`BitReader` 연동, 비트 정수, 양자화 부동소수점, Enum/Bool 패킹, Optional 필드 마스크)
- MessagePack 또는 CBOR 중 1종 우선 구현 (공식 테스트 벡터 상호 운용성 검증)
- Binary Schema 기반 인코딩 및 Format Capability Detection

### v0.4.0 — Schema & Reflection
- Schema Definition · Field/Type Descriptor 확장 · Schema Registry
- JSON Schema Export · Schema Compatibility Analysis
- 컴파일/런타임 메타데이터 (기존 Archive · `describeFields` 기반)

### v0.5.0 — High-performance Serialization
- Arena/PMR 기반 Zero-copy 파싱 및 Lazy 파싱
- SIMD JSON 스캐닝 · UTF-8 검증 · 고속 숫자 파싱/포맷팅
- 대규모 배치 병렬 직렬화/역직렬화 파이프라인 (`Axiontela::JobSystem` 연동)

### v0.6.0 — Data Compatibility & Delta
- Delta Serialization · Object/Array/Binary Diff & Patch · Incremental Snapshot
- Forward/Backward Compatibility 및 Unknown Field Preservation

### v0.7.0 — Text Format Extension
- 수요 기반 추가 텍스트 포맷 (TOML / YAML / XML / CSV)

### v0.8.0 — Security & Reliability
- 파서 시간 복잡도 검증 · Property-based & Differential Testing 확대 · 대용량 스트레스 테스트

### v0.9.0 — C ABI & Language Interoperability
- Opaque Handle 기반 C ABI, 메모리 소유권 경계, Nova FFI / C# / Python / Rust 바인딩 예제

### v0.10.0 — Packaging & Platform Expansion
- Static/Shared 패키지, Windows/Linux ARM64, 오프라인 캐시 및 Package SDK 연동

### v1.0.0 — Stable Release
- 공개 API · ABI (`abi_v1`) 안정화, SVXB v1 영구 호환 보장, 전체 플랫폼 검증 및 장기 유지보수 정책 확립
