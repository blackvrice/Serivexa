# AGENTS.md — 이 저장소에서 일하는 사람 · 에이전트를 위한 규칙

## 빌드 · 테스트

```powershell
.\build.cmd --preset windows-msvc ["-DSERIVEXA_SANDBOX_DIR=<Sandbox checkout>"]
.\build.cmd --build --preset windows-msvc-debug
.\build.cmd ctest --preset windows-msvc-debug
cmake -DPRESET=windows-msvc -P tools/package.cmake                      # Debug + Release 빌드 뒤
cmake "-DPACKAGE_DIR=out/packages/Serivexa-0.1.0-windows-x64-msvc" -P tools/test_consumer.cmake   # build.cmd 로 감쌀 때 -D 인자는 따옴표로
```

`build.cmd` 는 VS 2022 개발자 환경 안에서 인자를 실행한다 (`vswhere.exe` 경고는 무해). Linux/macOS 는 프리셋을 직접.

## 규칙

1. **모듈 그래프는 `cmake/SerivexaModuleGraph.cmake` 하나.** 새 모듈 · 의존은 거기에만 적는다. 포맷 모듈 (Binary · Json)
   은 서로 include 하지 않는다. 공개 헤더에 OS 헤더 · 서드파티 헤더 (nlohmann 등) 금지. `ctest -L lint` 가 검사한다.
2. **Axiontela 에 있는 것은 다시 만들지 않는다** (ByteStream, FNV-1a, UTF-8, FixedString …). 부족하면
   `docs/DEPENDENCIES.md` 의 개선 요청 목록에 적는다. Axiontela 버전은 `axiontela.lock.json` 으로만 바꾼다.
3. **Genesyra (Sandbox) 의 게임 데이터 모델 (ECS · World · Component) 을 SDK 에 들이지 않는다.** 확장점만.
4. **모든 입력은 신뢰할 수 없다.** 새 디코드 경로는 `SerializationLimits` 를 지키고, 길이는 할당 전에 남은 바이트와
   비교하고, 오류는 `SerializationError` (코드 · 경로 · 위치) 로. 예외 금지.
5. **결정론.** 같은 입력은 같은 바이트. 해시 순서 · 포인터 값 · 로캘에 기대지 않는다.
6. **형식 고정.** SVXB v1 · legacy 바이트 · JSON 배치를 바꾸면 golden 테스트가 실패한다 — 의도한 변경이면 형식 버전을
   올리고 `docs/FORMAT_SPECIFICATION.md` 와 CHANGELOG 를 함께 고친다.
7. **스텁 · 가짜 완료 금지.** 구현하지 않은 기능은 문서에 "계획" 으로만 적는다. 실행하지 않은 테스트를 통과했다고 쓰지 않는다.
8. 테스트: 새 기능마다 단위 테스트, 디코더 변경은 `tests/security` · 퍼저에도. C++23, `/W4 /WX` (MSVC) · `-Wall -Wextra -Werror`.
9. 커밋은 작업 단위로. 기존 저장소 (Axiontela · Sandbox) 의 master 에 직접 병합하지 않는다.
