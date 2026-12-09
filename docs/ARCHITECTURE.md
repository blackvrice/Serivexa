# 아키텍처

## 1. 계층

```text
  사용자 타입 ── serialize(Archive&) / TypeAdapter / CustomSerializer
        │
  Archive (헤더 전용)  writeValue / readValue — 타입 → Sink 호출, Source → 타입. 경로 · 깊이 · 정책 · 할당 예산
        │                       ▲
        ├── ValueSink / ValueSource (DataModel 의 Value 와 오간다)
        ├── binary::BinarySink + Decoder (SVXB)        ── 포맷 모듈끼리는 서로 모른다
        ├── json::JsonWriter + Parser/DomBuilder (JSON)
        └── binary::legacy (Genesyra 와이어 — 같은 serialize 를 쓰는 별도 아카이브)
  DataModel  Value · Object · Array
  Base       오류 · 옵션 · 상한 · 문맥 · UTF-8 · Base64 · 버전
  ───────────────────────────────────────────────────────────────
  Axiontela  Error/Result · ByteWriter/ByteReader (LEB128 · zigzag · LE) · FNV-1a · UTF-8 · FixedString · SmallVector
```

- 모듈 그래프는 `cmake/SerivexaModuleGraph.cmake` 한 곳에만 있다. `tools/check_module_deps.cmake` 가 include 방향,
  포맷 모듈 사이의 include 금지, 공개 헤더의 OS 헤더 · 서드파티 헤더 금지, Sandbox 경로 금지를 검사한다 (ctest `lint`).
- 각 모듈은 독립 정적 라이브러리 (`SerivexaBase` …; Debug 접미사 `d`). Archive 는 INTERFACE.
- 공개 헤더: `include/serivexa/<module>/`. 구현: `src/<module>/` (예: Grisu2 는 `src/json/Grisu2.inl` 로 숨긴다).
- ABI: `namespace serivexa::inline abi_v0_1` + `#pragma detect_mismatch` (MSVC) — 다른 MINOR 의 바이너리가 섞이면 링크 오류.

## 2. Sink / Source 프로토콜

포맷은 다음만 구현한다 (전체 목록은 `archive/Archive.hpp` 머리 주석):

- Sink: `writeNull` `writeBool` `writeInt` `writeUInt` `writeF32` `writeF64` `writeString` `writeBinary`
  `beginArray(n, kind)` `endArray` `beginObject(n, kind)` `writeKey` `endObject`, `context()`, `kNeedsFieldCount`
  (개수를 먼저 써야 하는 포맷은 true — 구조체에 대해 `FieldCounter` 사전 순회가 돈다).
- Source: 대응하는 `read*`, `peekNull`, `beginArray(kind, expected)` → 개수, `beginObject` / `nextKey` / `endObject`,
  `findField` (구조체 필드 이름 탐색), 선택적 `readDataValue`.

`writeValue` / `readValue` 는 `SerializationTraits<T>::kind` (컴파일 시 분류) 로 분기한다. 첫 오류에서 멈추고
(sticky) 오류에 `FieldPath` (JSON Pointer) 를 붙인다.

## 3. 오류 모델

`SerializationError` 하나로 모든 포맷의 오류를 표현한다: 코드 · 메시지 · 필드 경로 · 출처 · 바이트 오프셋 · 줄:열.
예외를 던지지 않는다 (`std::bad_alloc` 제외 — 할당은 상한으로 먼저 막는다). `toAxiontelaError()` 로 Axiontela 의
`Error` 와 오갈 수 있다.

## 4. 결정론

- 같은 입력 → 같은 바이트. 플랫폼 · 컴파일러 무관 (`test_determinism` 의 고정 다이제스트, CI 3개 플랫폼).
- 해시 컨테이너는 항상 정렬해 쓴다. `deterministic` / `sortKeys` 는 모든 객체 키를 정렬한다.
- double 텍스트는 `std::to_chars` (최단, 구현 독립) 또는 Grisu2 (nlohmann 호환) — 둘 다 플랫폼 독립.

## 5. 성능 메모 (v0.1.0)

- JSON 해석: 이스케이프 없는 문자열은 복사 없이 핸들러로 넘긴다. 객체 중복 키 검사는 16개부터 해시 색인.
  오류 경로는 성공 경로에서 위치만 기록하고 오류 때 만든다.
- SVXB 구조체 쓰기는 필드 개수를 먼저 세는 순회가 한 번 더 돈다 (`kNeedsFieldCount`). 정렬 · 결정론 모드는 `Value`
  를 거친다 (복사 비용).
- 벤치마크는 v0.2 계획 ([ROADMAP](roadmap/ROADMAP.md)).
