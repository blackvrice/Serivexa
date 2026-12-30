# 테스트. 모듈별 단위 테스트 실행 파일 SerivexaTests<Module> 은 그 모듈 (과 의존) 만 링크한다 — 모듈 독립 사용 검증.
# 새 테스트는 tests/<종류>/test_<주제>.cpp 를 만들고 아래 표에 넣는다.

set(SERIVEXA_TESTS_Base      unit/test_error.cpp unit/test_base64.cpp unit/test_utf8.cpp unit/test_stream.cpp unit/test_format_capabilities.cpp)
set(SERIVEXA_TESTS_DataModel unit/test_value.cpp unit/test_value_view.cpp unit/test_delta.cpp)
set(SERIVEXA_TESTS_Archive   unit/test_archive.cpp unit/test_migration_validation_hash.cpp unit/test_schema_batch.cpp)
set(SERIVEXA_TESTS_Binary    unit/test_binary.cpp unit/test_legacy_codec.cpp unit/test_binary_stream.cpp unit/test_bitpack.cpp)
set(SERIVEXA_TESTS_Json      unit/test_json_parse.cpp unit/test_json_write.cpp unit/test_json_pointer_patch.cpp
    unit/test_json_serialize.cpp unit/test_json_stream.cpp unit/test_json_schema.cpp)
set(SERIVEXA_TESTS_Cbor      unit/test_cbor.cpp)
set(SERIVEXA_TESTS_Csv       unit/test_csv.cpp)

add_library(serivexa_doctest_main STATIC main.cpp)
target_include_directories(serivexa_doctest_main SYSTEM PUBLIC third_party)
target_compile_definitions(serivexa_doctest_main PUBLIC DOCTEST_CONFIG_USE_STD_HEADERS)
target_compile_features(serivexa_doctest_main PUBLIC cxx_std_23)
target_compile_options(serivexa_doctest_main PUBLIC "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")
target_link_libraries(serivexa_doctest_main PUBLIC serivexa_sanitizers)

foreach(module IN LISTS SERIVEXA_ENABLED_MODULES)
    if(NOT SERIVEXA_TESTS_${module})
        message(FATAL_ERROR "Serivexa: module ${module} has no unit tests (tests/CMakeLists.txt)")
    endif()
    set(exe SerivexaTests${module})
    add_executable(${exe} ${SERIVEXA_TESTS_${module}})
    target_link_libraries(${exe} PRIVATE Serivexa::${module} serivexa_doctest_main serivexa_warnings)
    if(module STREQUAL "Archive" AND TARGET Axiontela::Task)
        target_link_libraries(${exe} PRIVATE Axiontela::Task)
    endif()
    target_include_directories(${exe} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    set_target_properties(${exe} PROPERTIES FOLDER "Serivexa/Tests")
    add_test(NAME ${module} COMMAND ${exe} --no-intro=true)
    set_tests_properties(${module} PROPERTIES LABELS "unit;${module}")
endforeach()

# 순수 C11 ABI 테스트 (Serivexa::C)
if(TARGET SerivexaC)
    add_executable(SerivexaTestsCAbi c_abi/test_serivexa_c.c)
    set_target_properties(SerivexaTestsCAbi PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON FOLDER "Serivexa/Tests")
    target_compile_options(SerivexaTestsCAbi PRIVATE "$<$<C_COMPILER_ID:MSVC>:/utf-8>")
    target_link_libraries(SerivexaTestsCAbi PRIVATE Serivexa::C)
    add_test(NAME CAbi COMMAND SerivexaTestsCAbi)
    set_tests_properties(CAbi PROPERTIES LABELS "unit;CAbi")
    if(WIN32)
        add_custom_command(TARGET SerivexaTestsCAbi POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:SerivexaC>" "$<TARGET_FILE_DIR:SerivexaTestsCAbi>")
    endif()
endif()

# 여러 모듈을 함께 쓰는 테스트 (호환성 · 보안 · 회귀 · 결정론)
if(TARGET SerivexaBinary AND TARGET SerivexaJson)
    set(SERIVEXA_DATA_DIR "${CMAKE_CURRENT_SOURCE_DIR}/data")

    add_executable(SerivexaTestsCompatibility
        compatibility/test_legacy_golden.cpp
        compatibility/test_nlohmann_interop.cpp
        compatibility/test_genesyra_golden_files.cpp)
    target_link_libraries(SerivexaTestsCompatibility PRIVATE Serivexa::Binary Serivexa::Json Axiontela::Math serivexa_doctest_main serivexa_warnings)
    target_include_directories(SerivexaTestsCompatibility PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_include_directories(SerivexaTestsCompatibility SYSTEM PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/third_party/nlohmann")
    target_compile_definitions(SerivexaTestsCompatibility PRIVATE SERIVEXA_TEST_DATA_DIR="${SERIVEXA_DATA_DIR}")
    add_test(NAME Compatibility COMMAND SerivexaTestsCompatibility --no-intro=true)
    set_tests_properties(Compatibility PROPERTIES LABELS "compatibility")

    add_executable(SerivexaTestsSecurity security/test_malformed_input.cpp security/test_limits.cpp)
    target_link_libraries(SerivexaTestsSecurity PRIVATE Serivexa::Binary Serivexa::Json serivexa_doctest_main serivexa_warnings)
    target_include_directories(SerivexaTestsSecurity PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    # MSVC Debug+ASan 프레임 팽창 시 128단계 재귀 보안 테스트가 기본 1MB 스택을 초과하지 않도록 4MB 예약
    target_link_options(SerivexaTestsSecurity PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/STACK:4194304>")
    add_test(NAME Security COMMAND SerivexaTestsSecurity --no-intro=true)
    set_tests_properties(Security PROPERTIES LABELS "security")

    add_executable(SerivexaTestsIntegration integration/test_roundtrip.cpp integration/test_determinism.cpp
        integration/test_property.cpp)
    target_link_libraries(SerivexaTestsIntegration PRIVATE Serivexa::Core serivexa_doctest_main serivexa_warnings)
    target_include_directories(SerivexaTestsIntegration PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_compile_definitions(SerivexaTestsIntegration PRIVATE SERIVEXA_TEST_DATA_DIR="${SERIVEXA_DATA_DIR}")
    add_test(NAME Integration COMMAND SerivexaTestsIntegration --no-intro=true)
    set_tests_properties(Integration PROPERTIES LABELS "integration")

    # 결정적 퍼저 (libFuzzer 없이도 도는 무작위 변형 회귀) — fuzz/README.md
    add_executable(SerivexaFuzzSmoke fuzz/fuzz_smoke.cpp)
    target_link_libraries(SerivexaFuzzSmoke PRIVATE Serivexa::Binary Serivexa::Json serivexa_warnings)
    target_include_directories(SerivexaFuzzSmoke PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME FuzzSmoke COMMAND SerivexaFuzzSmoke 20000)
    set_tests_properties(FuzzSmoke PROPERTIES LABELS "fuzz")

    if(SERIVEXA_ENABLE_FUZZING)
        if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
            message(FATAL_ERROR "SERIVEXA_ENABLE_FUZZING requires Clang with libFuzzer")
        endif()
        add_executable(SerivexaLibFuzzer fuzz/fuzz_libfuzzer.cpp)
        target_link_libraries(SerivexaLibFuzzer PRIVATE Serivexa::Binary Serivexa::Json serivexa_warnings)
        target_compile_options(SerivexaLibFuzzer PRIVATE -fsanitize=fuzzer,address,undefined)
        target_link_options(SerivexaLibFuzzer PRIVATE -fsanitize=fuzzer,address,undefined)
    endif()

    # Sandbox (Genesyra) 의 실제 BinaryCodec · JsonVisitor 헤더와 바이트 단위 비교 (체크아웃이 있을 때만)
    if(SERIVEXA_SANDBOX_DIR)
        if(NOT EXISTS "${SERIVEXA_SANDBOX_DIR}/core/serialization/BinaryCodec.hpp")
            message(FATAL_ERROR "SERIVEXA_SANDBOX_DIR=${SERIVEXA_SANDBOX_DIR} is not a Sandbox checkout")
        endif()
        add_executable(SerivexaTestsSandboxOracle compatibility/test_sandbox_oracle.cpp)
        target_link_libraries(SerivexaTestsSandboxOracle PRIVATE Serivexa::Binary Serivexa::Json Axiontela::Math
            serivexa_doctest_main)
        target_include_directories(SerivexaTestsSandboxOracle PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
        target_include_directories(SerivexaTestsSandboxOracle SYSTEM PRIVATE "${SERIVEXA_SANDBOX_DIR}"
            "${SERIVEXA_SANDBOX_DIR}/external/nlohmann_json/include")
        target_compile_definitions(SerivexaTestsSandboxOracle PRIVATE SBX_USE_AXIONTELA=1 JSON_USE_IMPLICIT_CONVERSIONS=0
            SERIVEXA_TEST_DATA_DIR="${SERIVEXA_DATA_DIR}")
        add_test(NAME SandboxOracle COMMAND SerivexaTestsSandboxOracle --no-intro=true)
        set_tests_properties(SandboxOracle PROPERTIES LABELS "compatibility")
        message(STATUS "Serivexa: Sandbox oracle test enabled (${SERIVEXA_SANDBOX_DIR})")
    endif()
endif()

# 모듈 의존 검사 (include 방향 · 포맷 간 금지 · 공개 헤더의 OS 헤더) — cmake/SerivexaModuleGraph.cmake 와 비교
add_test(NAME ModuleDependencies
    COMMAND ${CMAKE_COMMAND} -DSERIVEXA_ROOT=${PROJECT_SOURCE_DIR} -P ${PROJECT_SOURCE_DIR}/tools/check_module_deps.cmake)
set_tests_properties(ModuleDependencies PROPERTIES LABELS "lint")
add_test(NAME ModuleDependenciesSelftest
    COMMAND ${CMAKE_COMMAND} -DSERIVEXA_ROOT=${PROJECT_SOURCE_DIR} -P ${PROJECT_SOURCE_DIR}/tools/check_module_deps_selftest.cmake)
set_tests_properties(ModuleDependenciesSelftest PROPERTIES LABELS "lint")
