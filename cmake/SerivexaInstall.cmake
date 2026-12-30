# 설치 · export. 빌드 트리와 설치 트리가 같은 타깃 이름 (Serivexa::<Module>, Serivexa::Core) 을 쓴다.

set(SERIVEXA_CMAKE_INSTALL_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/Serivexa")

get_property(_serivexa_targets GLOBAL PROPERTY SERIVEXA_BUILT_TARGETS)
if(TARGET SerivexaC)
    list(APPEND _serivexa_targets SerivexaC)
endif()
install(TARGETS ${_serivexa_targets} SerivexaCore
    EXPORT SerivexaTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT Development
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT Development
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT Development
    INCLUDES DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")

foreach(_module IN LISTS SERIVEXA_ENABLED_MODULES)
    serivexa_module_dir(${_module} _dir)
    install(DIRECTORY "${PROJECT_SOURCE_DIR}/include/serivexa/${_dir}"
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/serivexa" COMPONENT Development
        FILES_MATCHING PATTERN "*.hpp")
endforeach()
install(FILES "${SERIVEXA_GENERATED_INCLUDE_DIR}/serivexa/base/Version.hpp"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/serivexa/base" COMPONENT Development)
if(TARGET SerivexaC)
    install(FILES "${PROJECT_SOURCE_DIR}/include/serivexa/serivexa_c.h"
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/serivexa" COMPONENT Development)
endif()

if(MSVC)
    install(DIRECTORY "${PROJECT_BINARY_DIR}/pdb/$<CONFIG>/"
        DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT Symbols
        FILES_MATCHING PATTERN "*.pdb")
endif()

install(EXPORT SerivexaTargets
    NAMESPACE Serivexa::
    DESTINATION "${SERIVEXA_CMAKE_INSTALL_DIR}"
    COMPONENT Development)

set(SERIVEXA_INSTALLED_MODULES ${SERIVEXA_ENABLED_MODULES})
if(TARGET SerivexaC)
    set(SERIVEXA_INSTALLED_C_ABI ON)
else()
    set(SERIVEXA_INSTALLED_C_ABI OFF)
endif()
list(JOIN SERIVEXA_AXIONTELA_COMPONENTS " " SERIVEXA_AXIONTELA_COMPONENTS_STR)
configure_package_config_file(cmake/SerivexaConfig.cmake.in
    "${PROJECT_BINARY_DIR}/SerivexaConfig.cmake"
    INSTALL_DESTINATION "${SERIVEXA_CMAKE_INSTALL_DIR}")
if(PROJECT_VERSION_MAJOR GREATER_EQUAL 1)
    set(_serivexa_compat SameMajorVersion)
else()
    set(_serivexa_compat SameMinorVersion)
endif()
write_basic_package_version_file("${PROJECT_BINARY_DIR}/SerivexaConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY ${_serivexa_compat})
install(FILES
    "${PROJECT_BINARY_DIR}/SerivexaConfig.cmake"
    "${PROJECT_BINARY_DIR}/SerivexaConfigVersion.cmake"
    DESTINATION "${SERIVEXA_CMAKE_INSTALL_DIR}"
    COMPONENT Development)

install(FILES LICENSE THIRD_PARTY_NOTICES.md DESTINATION "." COMPONENT Development)
install(FILES docs/API.md docs/QUICKSTART.md docs/FORMAT_SPECIFICATION.md DESTINATION "docs" COMPONENT Development)
# 소비자가 PACKAGE 모드로 Serivexa (+ Axiontela) 를 받는 도구
install(FILES packaging/consumer/SerivexaDependency.cmake cmake/AxiontelaDependency.cmake axiontela.lock.json
    DESTINATION "${SERIVEXA_CMAKE_INSTALL_DIR}/consumer" COMPONENT Development)

include(cmake/SerivexaPlatformId.cmake)
serivexa_platform_id(_serivexa_platform)
string(REGEX MATCH "^[a-z]+" _serivexa_os "${_serivexa_platform}")
string(REGEX REPLACE "^[a-z]+-([a-z0-9_]+)-.*$" "\\1" _serivexa_arch "${_serivexa_platform}")
if(MSVC)
    set(_serivexa_is_msvc 1)
else()
    set(_serivexa_is_msvc "")
endif()
file(WRITE "${PROJECT_BINARY_DIR}/CMakeFiles/serivexa-package-info.txt"
"VERSION=${PROJECT_VERSION}
PLATFORM=${_serivexa_platform}
OS=${_serivexa_os}
ARCH=${_serivexa_arch}
COMPILER_ID=${CMAKE_CXX_COMPILER_ID}
COMPILER_VERSION=${CMAKE_CXX_COMPILER_VERSION}
ABI_TAG=${SERIVEXA_ABI_TAG}
GIT_COMMIT=${SERIVEXA_GIT_COMMIT}
MODULES=${SERIVEXA_ENABLED_MODULES}
HAS_C_ABI=${SERIVEXA_INSTALLED_C_ABI}
MSVC=${_serivexa_is_msvc}
AXIONTELA_VERSION=${SERIVEXA_AXIONTELA_VERSION}
AXIONTELA_MODE=${SERIVEXA_AXIONTELA_MODE}
AXIONTELA_COMPONENTS=${SERIVEXA_AXIONTELA_COMPONENTS}
")
