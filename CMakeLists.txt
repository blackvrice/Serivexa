cmake_minimum_required(VERSION 3.28)
project(Serivexa VERSION 1.0.0 DESCRIPTION "Cross-platform C++23 serialization SDK" LANGUAGES C CXX)

# Serivexa — 독립 C++23 직렬화 SDK (Axiontela 기반). docs/ARCHITECTURE.md
# 모듈 그래프: cmake/SerivexaModuleGraph.cmake (단일 진실원)

set(SERIVEXA_IS_TOP_LEVEL ${PROJECT_IS_TOP_LEVEL})

option(SERIVEXA_BUILD_TESTS "Build Serivexa tests" ${SERIVEXA_IS_TOP_LEVEL})
option(SERIVEXA_BUILD_EXAMPLES "Build Serivexa examples" ${SERIVEXA_IS_TOP_LEVEL})
option(SERIVEXA_BUILD_BENCHMARKS "Build Serivexa benchmarks" OFF)
option(SERIVEXA_BUILD_C_SHARED "Build the C11 ABI shared library (serivexa_c, target Serivexa::C)" ON)
option(SERIVEXA_INSTALL "Generate Serivexa install rules" ON)
option(SERIVEXA_WARNINGS_AS_ERRORS "Treat warnings as errors" OFF)
option(SERIVEXA_ENABLE_SANITIZERS "Build with ASan + UBSan (GCC/Clang) or ASan (MSVC)" OFF)
option(SERIVEXA_ENABLE_FUZZING "Build Clang libFuzzer targets (requires Clang with libFuzzer)" OFF)
# Sandbox (Genesyra) 체크아웃 — 있으면 Sandbox 의 실제 BinaryCodec · JsonVisitor 헤더로 바이트 호환성을 직접 비교한다
set(SERIVEXA_SANDBOX_DIR "" CACHE PATH "Sandbox (Genesyra) checkout with SBX_USE_AXIONTELA forwarding headers (optional, tests only)")

# 정적 라이브러리가 기본이다. BUILD_SHARED_LIBS=ON 이면 모듈마다 동적 라이브러리 (Axiontela 와 같은 규칙):
# Windows 는 WINDOWS_EXPORT_ALL_SYMBOLS — 공개 헤더에 내보내야 하는 전역 데이터를 두지 않는다.
# 동적 라이브러리 바이너리 패키지는 [계획] v0.7 — tools/package.cmake 는 정적만 만든다.
if(BUILD_SHARED_LIBS)
    set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
    if(NOT CMAKE_RUNTIME_OUTPUT_DIRECTORY)
        set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/bin")
    endif()
endif()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(cmake/SerivexaModuleGraph.cmake)
include(cmake/SerivexaCompilerSettings.cmake)
include(cmake/SerivexaModules.cmake)

# --- Axiontela ---------------------------------------------------------------
# PACKAGE (기본): axiontela.lock.json 의 정확한 버전 · SHA-256 으로 바이너리 패키지를 받는다 (최신을 자동으로 받지 않는다).
# SYSTEM: 설치된 패키지 (CMAKE_PREFIX_PATH). SOURCE: 로컬 체크아웃 add_subdirectory (SDK 개발 전용).
set(SERIVEXA_AXIONTELA_MODE "PACKAGE" CACHE STRING "How to obtain Axiontela (PACKAGE | SYSTEM | SOURCE)")
set_property(CACHE SERIVEXA_AXIONTELA_MODE PROPERTY STRINGS PACKAGE SYSTEM SOURCE)
set(_serivexa_axiontela_default "${PROJECT_SOURCE_DIR}/../Axiontela")
if(NOT EXISTS "${_serivexa_axiontela_default}/CMakeLists.txt" AND EXISTS "${PROJECT_SOURCE_DIR}/../CoreSDK/CMakeLists.txt")
    set(_serivexa_axiontela_default "${PROJECT_SOURCE_DIR}/../CoreSDK")
endif()
set(SERIVEXA_AXIONTELA_SOURCE_DIR "${_serivexa_axiontela_default}" CACHE PATH "Axiontela checkout (SOURCE mode)")
include(cmake/AxiontelaDependency.cmake)
# 테스트는 Genesyra 모양 컴포넌트 (Vec2) 를 위해 Axiontela::Math 도 쓴다 — 설치된 SerivexaConfig 의 의존에는 들어가지 않는다
set(_serivexa_axiontela_request ${SERIVEXA_AXIONTELA_COMPONENTS})
if(SERIVEXA_BUILD_TESTS)
    list(APPEND _serivexa_axiontela_request Math Task)
endif()
if(SERIVEXA_BUILD_BENCHMARKS)
    list(APPEND _serivexa_axiontela_request Task)
endif()
axiontela_dependency(
    MODE ${SERIVEXA_AXIONTELA_MODE}
    LOCKFILE "${PROJECT_SOURCE_DIR}/axiontela.lock.json"
    SOURCE_DIR "${SERIVEXA_AXIONTELA_SOURCE_DIR}"
    COMPONENTS ${_serivexa_axiontela_request})
file(READ "${PROJECT_SOURCE_DIR}/axiontela.lock.json" _serivexa_lock)
string(JSON SERIVEXA_AXIONTELA_VERSION GET "${_serivexa_lock}" sdks Axiontela version)
# 실제로 연결된 Axiontela 버전 (axiontela_dependency 는 함수라 Axiontela_VERSION 이 여기까지 오지 않는다)
if(SERIVEXA_AXIONTELA_MODE STREQUAL "SOURCE")
    file(STRINGS "${SERIVEXA_AXIONTELA_SOURCE_DIR}/CMakeLists.txt" _ax_project REGEX "^project\\(Axiontela VERSION")
    string(REGEX MATCH "VERSION ([0-9.]+)" _ax_match "${_ax_project}")
    set(Axiontela_VERSION "${CMAKE_MATCH_1}")
else()
    set(PACKAGE_FIND_VERSION "${SERIVEXA_AXIONTELA_VERSION}")
    include("${Axiontela_DIR}/AxiontelaConfigVersion.cmake")
    set(Axiontela_VERSION "${PACKAGE_VERSION}")
endif()
# 1.x Axiontela는 SameMajorVersion(abi_v1), 0.x는 SameMinorVersion으로 ABI 일치 여부를 검증한다.
string(REGEX MATCH "^([0-9]+)" _serivexa_ax_req_major "${SERIVEXA_AXIONTELA_VERSION}")
string(REGEX MATCH "^([0-9]+)" _serivexa_ax_got_major "${Axiontela_VERSION}")
if(_serivexa_ax_req_major GREATER_EQUAL 1)
    set(_serivexa_ax_got_abi "${_serivexa_ax_got_major}")
    set(_serivexa_ax_req_abi "${_serivexa_ax_req_major}")
else()
    string(REGEX REPLACE "^([0-9]+\\.[0-9]+).*$" "\\1" _serivexa_ax_got_abi "${Axiontela_VERSION}")
    string(REGEX REPLACE "^([0-9]+\\.[0-9]+).*$" "\\1" _serivexa_ax_req_abi "${SERIVEXA_AXIONTELA_VERSION}")
endif()
if(NOT _serivexa_ax_got_abi STREQUAL _serivexa_ax_req_abi)
    message(FATAL_ERROR "Serivexa: Axiontela ${Axiontela_VERSION} (ABI ${_serivexa_ax_got_abi}) found, lock file requires ABI ${_serivexa_ax_req_abi}")
endif()

# --- 버전 헤더 (설치된다) -------------------------------------------------
if(PROJECT_VERSION_MAJOR GREATER_EQUAL 1)
    set(SERIVEXA_ABI_TAG "${PROJECT_VERSION_MAJOR}")
    set(SERIVEXA_ABI_NAMESPACE "abi_v${PROJECT_VERSION_MAJOR}")
else()
    set(SERIVEXA_ABI_TAG "${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}")
    set(SERIVEXA_ABI_NAMESPACE "abi_v${PROJECT_VERSION_MAJOR}_${PROJECT_VERSION_MINOR}")
endif()
set(SERIVEXA_GENERATED_INCLUDE_DIR "${PROJECT_BINARY_DIR}/generated/include")
if(NOT DEFINED SERIVEXA_GIT_COMMIT)
    find_package(Git QUIET)
    set(SERIVEXA_GIT_COMMIT "unknown")
    if(GIT_FOUND AND EXISTS "${PROJECT_SOURCE_DIR}/.git")
        execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse HEAD
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
            OUTPUT_VARIABLE SERIVEXA_GIT_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        if(NOT SERIVEXA_GIT_COMMIT)
            set(SERIVEXA_GIT_COMMIT "unknown")
        endif()
    endif()
endif()
configure_file(cmake/Version.hpp.in "${SERIVEXA_GENERATED_INCLUDE_DIR}/serivexa/base/Version.hpp" @ONLY)

# --- 모듈 ------------------------------------------------------------------
serivexa_resolve_enabled_modules()
foreach(module IN LISTS SERIVEXA_MODULES)
    if(module IN_LIST SERIVEXA_ENABLED_MODULES)
        serivexa_add_module(${module})
    endif()
endforeach()
target_include_directories(SerivexaBase PUBLIC "$<BUILD_INTERFACE:${SERIVEXA_GENERATED_INCLUDE_DIR}>")

# Serivexa::Core — 켜진 모든 모듈
add_library(SerivexaCore INTERFACE)
add_library(Serivexa::Core ALIAS SerivexaCore)
set_target_properties(SerivexaCore PROPERTIES EXPORT_NAME Core)
foreach(module IN LISTS SERIVEXA_ENABLED_MODULES)
    target_link_libraries(SerivexaCore INTERFACE Serivexa${module})
endforeach()

# Serivexa::C — 순수 C11 ABI 공유 라이브러리 (v0.9 / v1.0)
if(SERIVEXA_BUILD_C_SHARED AND EXISTS "${PROJECT_SOURCE_DIR}/src/ffi/SerivexaC.cpp"
   AND TARGET SerivexaBase AND TARGET SerivexaDataModel AND TARGET SerivexaJson AND TARGET SerivexaBinary)
    add_library(SerivexaC SHARED src/ffi/SerivexaC.cpp)
    add_library(Serivexa::C ALIAS SerivexaC)
    set_target_properties(SerivexaC PROPERTIES
        EXPORT_NAME C
        OUTPUT_NAME serivexa_c
        DEBUG_POSTFIX d
        POSITION_INDEPENDENT_CODE ON)
    target_compile_features(SerivexaC PRIVATE cxx_std_23)
    target_compile_definitions(SerivexaC PRIVATE SERIVEXA_C_BUILDING_DLL=1)
    target_include_directories(SerivexaC PUBLIC
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>"
        "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
    target_link_libraries(SerivexaC PRIVATE
        Serivexa::Base Serivexa::DataModel Serivexa::Json Serivexa::Binary serivexa_warnings)
    if(TARGET SerivexaCbor)
        target_link_libraries(SerivexaC PRIVATE Serivexa::Cbor)
        target_compile_definitions(SerivexaC PRIVATE SERIVEXA_C_HAS_CBOR=1)
    endif()
    if(MSVC)
        set_target_properties(SerivexaC PROPERTIES
            COMPILE_PDB_NAME serivexa_c
            COMPILE_PDB_NAME_DEBUG serivexa_cd
            COMPILE_PDB_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/pdb/$<CONFIG>")
    endif()
endif()

message(STATUS "Serivexa ${PROJECT_VERSION}: modules = ${SERIVEXA_ENABLED_MODULES}, Axiontela ${Axiontela_VERSION} (${SERIVEXA_AXIONTELA_MODE})")

# --- 테스트 · 예제 · 벤치마크 --------------------------------------------
if(SERIVEXA_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
if(SERIVEXA_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()
if(SERIVEXA_BUILD_BENCHMARKS)
    add_subdirectory(benchmarks)
endif()

# --- 설치 · 패키지 --------------------------------------------------------
if(SERIVEXA_INSTALL)
    include(cmake/SerivexaInstall.cmake)
endif()
