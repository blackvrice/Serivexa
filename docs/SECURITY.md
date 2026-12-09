# 보안

## 1. 위협 모델

모든 디코더 (JSON 해석, SVXB, legacy, 객체 매핑) 의 입력은 **신뢰할 수 없다** 고 가정한다: 네트워크 · 사용자 파일 ·
모드 · 세이브. 목표는 다음이 **일어나지 않는 것**:

- 크래시 · 정의되지 않은 동작 (범위 밖 읽기, 정수 오버플로, 스택 소진)
- 입력 크기에 비례하지 않는 메모리 · 시간 (길이 주장 폭탄, 깊은 중첩, 해시 충돌 폭탄)
- 잘못된 데이터의 조용한 수용 (잘못된 UTF-8, 범위 밖 정수, 남는 바이트, 중복 키)

목표가 **아닌 것**: 인증 · 무결성 (FNV-1a 체크섬은 우발적 손상 검출일 뿐 — 위조를 막지 못한다; 서명 · MAC 은
상위 계층에서), 기밀성, 시간 부채널.

## 2. 방어

| 공격 | 방어 | 오류 |
|---|---|---|
| 큰 입력 | `maxInputBytes` (기본 64 MiB) | `LimitExceeded` |
| 깊은 중첩 | `maxDepth` (기본 128) — 해석 · 쓰기 · 객체 매핑 모두. 재귀 깊이가 상한에 묶인다 | `LimitExceeded` |
| 길이 · 개수 주장 | 할당 전에 남은 바이트 수 및 `maxStringBytes` · `maxBinaryBytes` · `maxArrayElements` · `maxObjectMembers` 와 비교 | `UnexpectedEnd` / `LimitExceeded` |
| 작은 할당 다수 | 문서 전체 `maxTotalAllocation` 예산 | `LimitExceeded` |
| 출력 폭발 | `maxOutputBytes` | `LimitExceeded` |
| 정수 | 모든 변환에 범위 검사 (`as<T>`, 객체 매핑, legacy) | `OutOfRange` |
| 텍스트 | 엄격 UTF-8 (과잉 길이, 서로게이트, > U+10FFFF 거절) — 해석과 쓰기 모두 | `InvalidUtf8` |
| 모호성 | 중복 키 (기본 오류), 남는 바이트, 비정규 varint (SVXB), 모르는 필드 (기본 오류) | 각 코드 |
| 해시 충돌 | 객체 색인은 키 비교로 확정 (해시는 후보 찾기만) | — |

`SerializationLimits::trusted()` 는 상한을 크게 푼다 — 자신이 만든 데이터에만 쓴다.

## 3. 검증

- `tests/security/` — 모든 잘림 위치, 거대한 길이 주장, 깊이 10만 중첩, 무작위 바이트 2만 개, 잘못된 UTF-8, 상한별 경계.
- `tests/fuzz/fuzz_smoke.cpp` — 결정적 변형 퍼저 (CI 에서 2만 회): 크래시 없음 + "받아들인 입력은 안정적으로 다시
  쓰인다" (SVXB 정규형, JSON write ∘ parse).
- Sandbox 오라클 — legacy 코덱의 수용 / 거절이 원본과 같다 (변형 입력 2만 개).
- CI: Linux Clang ASan + UBSan 프리셋 (`linux-clang-asan`).

## 4. 알려진 한계 (v0.1.0)

- SVXB 체크섬은 payload 만 덮는다 (헤더의 dataVersion 변조는 검출하지 않는다).
- legacy 코덱은 Sandbox 와 같게 문자열의 UTF-8 을 검사하지 않고, 과잉 길이 varint 를 받아들인다 (호환 우선).
  legacy 읽기가 실패하면 대상 객체가 일부 바뀌었을 수 있다 — 결과를 버린다.
- libFuzzer · OSS-Fuzz 통합, 커버리지 기반 퍼징은 v0.2 계획.

## 5. 보고

취약점은 공개 이슈 대신 GitHub Security Advisory (저장소의 Security 탭 → Report a vulnerability) 로 보고해 주세요.
