# Genesyra (Sandbox) 직렬화 분석

대상: `github.com/blackvrice/Sandbox` (Genesyra), Axiontela 통합 판 `1157d83` (2026-12-09). 목적: 무엇을 SDK 로 옮기고
무엇을 Genesyra 에 남길지 가른다. 이 문서는 읽기 분석이며 Sandbox 코드는 바꾸지 않았다.

## 1. 현재 구조

| 위치 | 역할 |
|---|---|
| `core/ecs/Reflection.hpp` | `reflect(V&, T&)` 관례, `Hint` (Position · Angle · EntityRef · Color · Percent · PrefabRef · BehaviorRef), `FieldMeta` (범위 · 양자화 비트 · 단위), `Reflectable`, `visitConst` |
| `core/serialization/FieldCodec.hpp` | 지원 필드 타입 집합 (스칼라 · enum · Vec2 · Vec2i · EntityId · FixedString · std::array · SmallVector) |
| `core/serialization/BinaryCodec.hpp` | 컴포넌트 ↔ 바이트 (복제 · 와이어). 자체 `ByteWriter`/`ByteReader`, `EntityRefCodec` (EntityId ↔ NetEntityId), 시퀀스 상한 4096 |
| `core/serialization/JsonVisitor.hpp` | 컴포넌트 ↔ `nlohmann::json`. 없는 키 = 기본값, 모르는 키 · 타입 불일치 · 범위 밖 = 오류, 오류 문맥 `"ctx.field"` |
| `core/serialization/HashVisitor.hpp` | 결정론 해시 (FNV-1a, float 은 round(x·1024)) |
| `core/serialization/FieldAccess.hpp` | 이름으로 필드 하나 읽기/쓰기 (규칙 · 검증기) |
| `core/persist/WorldSave.cpp`, `Migration.*` | 월드 세이브 (world.json `schemaVersion`, entities.jsonl, 청크), 컴포넌트 마이그레이션 체인 (JSON 단계) |
| `network/protocol/BitStream.*`, `CommandCodec`, `Messages` | 와이어 비트스트림 (LSB-first, LEB128, zigzag, 상한 있는 문자열) |
| 콘텐츠 · 패키지 · 프로젝트 · 에디터 (`core/content`, `core/package`, `core/project`, `editor/…`) | 약 150개 파일이 nlohmann 으로 각자 JSON 을 읽고 쓴다 (`.at()` · `.value()` · `ordered_json`) |

문서: `docs/09-SERIALIZATION.md` (원칙 S1–S5, 버전 체계, 세이브 · 리플레이 · 비트스트림 · 마이그레이션 · 패키지).

## 2. 다섯 갈래 분류

### A. 범용 — SDK 로 옮겼다 (v0.1.0)

| Genesyra | Serivexa |
|---|---|
| BinaryCodec 의 와이어 규칙 (bool 1바이트, varint, zigzag, f32/f64 비트, 길이 + 바이트, 상한) | `binary::legacy` — 바이트 동일 (오라클) |
| `reflect(V&, T&)` 방문 관례 | Archive 의 `field(name, value)` — 같은 모양이라 reflect 를 그대로 부를 수 있다 |
| JsonVisitor 의 읽기 규칙 (없는 키 유지, 모르는 키 오류) | `MissingFieldPolicy::KeepDefault`, `UnknownFieldPolicy::Error` |
| nlohmann `dump()` / `dump(2)` 출력 | `json::write` (`sortKeys`, `NlohmannCompatible`) |
| 손으로 쓴 JSON 검증 (`.at()` 예외 → Error 변환) | 엄격 파서 + 객체 매핑 + `SerializationError` (경로 · 줄:열) |
| 각 로더의 크기 · 깊이 상한 (흩어져 있음) | `SerializationLimits` 한 곳 |

### B. 범용 — SDK 로 옮길 예정 (로드맵)

| Genesyra | 계획 |
|---|---|
| 컴포넌트 마이그레이션 체인 (이름, from → from+1, JSON 단계) | v0.2 `Migration` — 타입 · 버전별 `Value` 변환 단계 등록, 빠진 단계 = 오류 |
| BitStream (비트 단위 와이어) | v0.3 비트 패킹 포맷 (Axiontela BitWriter 개선 요청 3번 이후) |
| HashVisitor 의 결정론 해시 | v0.2 `HashSink` (Archive 위의 해시 포맷, float 양자화 정책 포함) |
| entities.jsonl (줄 단위 스트리밍) | v0.2 JSON Lines 읽기/쓰기 |
| `FieldMeta` 범위 검증 | v0.2 필드 검증기 (FieldOptions 의 범위 · 사용자 검증 콜백) |

### C. Axiontela 의 일

Sandbox 자체 `ByteWriter`/`ByteReader` (BinaryCodec 안) 는 Axiontela `ByteStream` 과 겹친다 — Serivexa 는 Axiontela 것을
쓴다. UTF-8 엄격 검증, 빅 엔디안, 스트림 추상화는 Axiontela 개선 요청으로 기록했다 ([DEPENDENCIES](../DEPENDENCIES.md)).

### D. Genesyra 에 남긴다 (게임 도메인)

ECS 데이터 모델 (`EntityId`, `World`, Component 등록 · `ComponentCatalog`), `Hint` 의 의미 (EntityRef → saveId/NetEntityId
재매핑), `EntityRefCodec`, 월드 세이브 폴더 구조 · `WorldVersion` · `SchemaVersion`, 리플레이, `.sbpkg` 게임 패키지,
콘텐츠 스키마 (Prefab · Behavior), 네트워크 메시지 정의. SDK 에는 이들을 표현할 **확장점** (TypeAdapter ·
CustomSerializer · `userData` 문맥 · DataVersion) 만 둔다.

### E. 옮기지 않는다 / 바꾸지 않는다

- nlohmann 을 SDK 공개 API 에 노출하지 않는다 (테스트 오라클로만). Genesyra 의 nlohmann 사용 코드는 이전 계획에 따라 점진적으로 바꾼다.
- 예외 기반 흐름 (`json::at` 예외) — SDK 는 오류 값만.
- HashVisitor 의 정확한 해시 값 — 리플레이 · 골든과 묶여 있어 Genesyra 쪽에 남긴다 (v0.2 HashSink 는 별도 형식).

## 3. 위험

- 세이브 · 리플레이 golden 은 바이트 비교다 → 이전은 출력 바이트가 같은지 오라클로 확인하며 단계적으로 한다 (MIGRATION).
- `ordered_json` 과 `json` 이 섞여 있다 → 파일마다 `sortKeys` 를 맞춰야 한다.
- 범위 검증 (`FieldMeta.range`) 이 아직 SDK 에 없다 → 이전 전에 v0.2 검증기가 필요하거나 Genesyra 쪽에 남긴다.
