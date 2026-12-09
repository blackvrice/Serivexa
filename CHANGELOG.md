# Changelog

형식: [Keep a Changelog](https://keepachangelog.com/), 버전: [SemVer](https://semver.org/) (0.x 는 MINOR 가 호환을 깰 수 있다).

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
