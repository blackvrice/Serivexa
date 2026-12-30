# Serivexa 모듈 의존 그래프 — 단일 진실원.
#
# CMakeLists.txt (타깃 생성) 와 tools/check_module_deps.cmake (include 검사) 가 같이 읽는다.
# 규칙
#   - SERIVEXA_MODULES 는 위상 순서다: 모듈은 자기보다 앞에 있는 모듈에만 의존할 수 있다 (순환 금지).
#   - SERIVEXA_MODULE_DEPS_<M>           : 직접 include 하는 Serivexa 모듈.
#   - SERIVEXA_MODULE_AXIONTELA_DEPS_<M> : 직접 include 하는 Axiontela 모듈 (Axiontela::<Name>).
#   - 포맷 모듈 (Binary · Json · …) 은 서로 의존하지 않는다. 포맷을 조합하는 것은 Conversion 만이다 ([계획] v0.5).
#   - 모듈 이름은 PascalCase (타깃 Serivexa::<Name>), 디렉터리는 소문자 (include/serivexa/<name>, src/<name>).
#   - Serivexa 는 Axiontela 에만 의존한다. Axiontela 는 Serivexa 를 모른다 (순환 금지).
#
# 구현된 모듈만 여기에 있다. 계획된 모듈 (Xml · Yaml · Toml · MessagePack · Cbor · Csv · Schema · Reflection ·
# Migration · Stream · Conversion) 은 docs/roadmap/ROADMAP.md 에 있고, 구현될 때 이 표에 들어온다 — 빈 타깃을 미리
# 만들지 않는다.

set(SERIVEXA_MODULES
    Base
    DataModel
    Archive
    Binary
    Json
    Cbor
    Csv
)

set(SERIVEXA_MODULE_DEPS_Base "")
set(SERIVEXA_MODULE_DEPS_DataModel Base)
set(SERIVEXA_MODULE_DEPS_Archive Base DataModel)
set(SERIVEXA_MODULE_DEPS_Binary Base DataModel Archive)
set(SERIVEXA_MODULE_DEPS_Json Base DataModel Archive)
set(SERIVEXA_MODULE_DEPS_Cbor Base DataModel Archive)
set(SERIVEXA_MODULE_DEPS_Csv Base DataModel)

set(SERIVEXA_MODULE_AXIONTELA_DEPS_Base Base Utility Text)
set(SERIVEXA_MODULE_AXIONTELA_DEPS_DataModel Base Utility)
set(SERIVEXA_MODULE_AXIONTELA_DEPS_Archive Base Collections Utility)
set(SERIVEXA_MODULE_AXIONTELA_DEPS_Binary Base Serialization Utility Text Collections)
set(SERIVEXA_MODULE_AXIONTELA_DEPS_Json Base Text)
set(SERIVEXA_MODULE_AXIONTELA_DEPS_Cbor Base Text)
set(SERIVEXA_MODULE_AXIONTELA_DEPS_Csv Base Text)

# 포맷 모듈 — 서로 include 할 수 없다 (tools/check_module_deps.cmake 가 검사)
set(SERIVEXA_FORMAT_MODULES Binary Json Cbor Csv)

# 이 SDK 가 쓰는 Axiontela 모듈 전체 (find_package COMPONENTS)
set(SERIVEXA_AXIONTELA_COMPONENTS Base Utility Text Serialization Collections Diagnostics)
