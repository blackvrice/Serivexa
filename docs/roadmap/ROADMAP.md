# 로드맵

버전마다 구현 → 테스트 → 보고 → 다음 버전. 날짜는 약속이 아니다.

## v0.1.0 — 기반 (이번 릴리스)

Base · DataModel · Archive · Binary (SVXB + Genesyra legacy) · Json (파서 · 작성기 · Pointer · Patch · Merge Patch),
Axiontela 0.1.0 고정 의존 (PACKAGE/SYSTEM/SOURCE, 잠금 파일 + SHA-256), Windows 바이너리 패키지, 소비자 검증,
Sandbox 오라클 호환 테스트, 보안 · 퍼즈 스모크. → [CHANGELOG](../../CHANGELOG.md)

## v0.2.0 — 스키마 진화 · 스트리밍

- `Migration`: 타입 · DataVersion 별 `Value` 변환 체인 (빠진 단계 = 오류), SVXB `dataVersion` 과 연결
- 필드 검증기: 범위 (`FieldMeta.range` 대응) · 사용자 콜백, 오류에 경로
- 스트리밍: Axiontela 스트림 추상화 (개선 요청 4) 위의 증분 JSON 작성 · SAX 객체 매핑, JSON Lines
- `HashSink`: Archive 위의 결정론 해시 (float 양자화 정책)
- 벤치마크 (`benchmarks/`, Google Benchmark 없이 자체 하네스) · nlohmann 대비 수치
- libFuzzer 타깃 (`SERIVEXA_ENABLE_FUZZING`) + 말뭉치
- Linux · macOS 바이너리 패키지 (CI 릴리스 작업)

## v0.3.0 — 포맷 확장 (완료 — 2026-12-25)

- ✅ 비트 패킹 와이어 포맷 (`include/serivexa/binary/BitPack.hpp`: `BitPackWriter`/`BitPackReader`, `quantizeBits`/`dequantizeBits`)
- ✅ 스키마 기술 · 생성 (`include/serivexa/json/JsonSchema.hpp`: `describeFields` → Draft 2020-12 JSON Schema 출력)
- ✅ CBOR (RFC 8949) 포맷 모듈 (`Serivexa::Cbor`: `encode`/`decode`/`serialize`/`deserialize`, 보안 제한·UTF-8 검증)
- ✅ Axiontela `0.3.1` (`SameMinorVersion` ABI 호환) 연동, Debug/Release 15/15 전체 통과 및 바이너리 패키징 완료

## v1.0.0 — 안정화

공개 API · ABI 고정 (`abi_v1`), SVXB v1 영구 지원 약속, 문서 완성, Genesyra 이전 완료 (MIGRATION 6단계).

## 미정 / 하지 않을 것

- 리플렉션 매크로 · 코드 생성기 (C++26 리플렉션을 기다린다)
- 예외 기반 API
- nlohmann 등 서드파티 JSON 라이브러리를 공개 API 에 노출
