# Genesyra 이전 계획

목표: Genesyra (Sandbox) 의 직렬화를 Serivexa 위로 옮기되, 세이브 · 리플레이 · 네트워크 바이트와 golden 파일을 한
바이트도 바꾸지 않는다. 각 단계는 독립 브랜치 · PR 이며 Sandbox `master` 에 직접 병합하지 않는다 (검토 후).
분석은 [analysis/GENESYRA_ANALYSIS.md](analysis/GENESYRA_ANALYSIS.md).

## 0. 전제

- Genesyra 는 이미 Axiontela 0.1.0 통합 판 (`SBX_USE_AXIONTELA=1`) 이 있다. Serivexa 0.1.0 은 같은 Axiontela 0.1.0 에 묶여 있다.
- 연결: Genesyra 의 잠금 파일에 `sdks.Serivexa` 를 더하고 `SerivexaDependency.cmake` 로 `Serivexa::Binary` · `Serivexa::Json` 을 링크.

## 1. 단계 1 — 오라클을 Genesyra CI 에 (위험 없음)

Serivexa 의 `test_sandbox_oracle` 과 같은 비교를 Genesyra 테스트로: 실제 컴포넌트 전부에 대해
`componentToBinary` == `legacy::serialize`, `componentToJson(...).dump(2)` == `json::serialize(..., {indent 2, sortKeys,
NlohmannCompatible})`. 아직 아무것도 바꾸지 않는다. 다른 컴포넌트가 있으면 여기서 드러난다.

## 2. 단계 2 — 리플렉션 다리

컴포넌트 코드는 그대로 두고 자유 함수 하나로 Serivexa 에 연결한다:

```cpp
// Genesyra 쪽 헤더 (SDK 가 아님)
template <class A, sbx::ecs::Reflectable T>
void serialize(A& ar, T& c) { SerivexaBridge<A> b{ar}; reflect(b, c); }   // Hint · FieldMeta 를 버리고 field(name, v)

template <> struct serivexa::TypeAdapter<sbx::Vec2>  { using Surrogate = std::array<f32, 2>; … };
template <> struct serivexa::TypeAdapter<sbx::Vec2i> { using Surrogate = std::array<i32, 2>; … };
template <> struct serivexa::CustomSerializer<sbx::ecs::EntityId> {   // EntityRefCodec 은 ar.userData() 로
    static Status write(legacy::OutputArchive& ar, const EntityId& e);  …
};
```

`tests/compatibility/GenesyraLikeComponents.hpp` 가 이 모양의 동작 예다 (Hint 가 없는 reflect 는 다리 없이 바로 된다).

## 3. 단계 3 — 바이너리 와이어 교체

`componentToBinary` / `componentFromBinary` 의 몸체를 `legacy::serializeTo` / `legacy::deserializeInto` 로 바꾼다.
같은 바이트 (단계 1 이 보장), 실패 시 의미도 같다 (bool > 1, 범위, 상한 4096, 남는 바이트). 얻는 것: 오류 위치
(필드 경로 · 오프셋), 설정 가능한 상한. Sandbox 자체 ByteWriter/ByteReader 는 이 단계 뒤 지울 수 있다.

## 4. 단계 4 — 컴포넌트 JSON

`componentToJson` / `componentFromJson` → `json::serialize` / `deserializeInto` (`MissingFieldPolicy::KeepDefault`).
남는 차이:
- `FieldMeta.range` 검사: Serivexa v0.2 검증기가 생길 때까지 Genesyra 가 역직렬화 뒤 따로 검사한다.
- 오류 문맥: `"ctx.field"` → JSON Pointer `/field` + 줄:열. 오류 메시지를 비교하는 테스트는 갱신한다.

## 5. 단계 5 — 로더들 (콘텐츠 · 패키지 · 프로젝트 · 설정)

파일마다: 구조체 + `serialize` 를 정의하고 `json::deserialize<T>` 로 바꾼다. `ordered_json` 으로 쓰던 파일은
`sortKeys = false`, `json` 은 `sortKeys = true`. 각 파일의 기존 golden 이 바이트 동일한지 확인하며 하나씩.
월드 세이브 (`world.json` · `entities.jsonl`) 는 마이그레이션 · JSON Lines 가 SDK 에 들어온 뒤 (v0.2).

## 6. 단계 6 — nlohmann 제거

공개 헤더에서 nlohmann 이 사라지면 `external/nlohmann_json` 을 테스트 오라클 전용으로 내린다.

## 되돌리기

각 단계는 함수 몸체 교체라 커밋 하나로 되돌릴 수 있다. Serivexa 버전은 잠금 파일로 고정되므로 SDK 업데이트가
Genesyra 를 갑자기 바꾸지 않는다.
