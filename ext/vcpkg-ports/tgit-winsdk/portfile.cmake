# The Windows SDK, made reachable without a Developer Command Prompt.
#
# A compile command replayed from compile_commands.json carries its flags but
# not the environment it ran in, so INCLUDE and LIB - which is all vcvars ever
# provided for the SDK - are gone. The SDK's directories have to be on the
# command line itself, and they should be stable, version-free paths inside the
# installed tree rather than "C:/Windows Kits/10/Include/10.0.28000.0" spelled
# into every target.
#
# This port therefore ships no SDK content - only a record of WHICH SDK. vcpkg
# runs every portfile inside vcvars, so WindowsSdkDir and WindowsSDKVersion here
# are vcpkg's own choice, the same SDK every other port was compiled against.
#
# The links themselves are made by tgit-winsdk-config.cmake at the consumer's
# configure time, not here. Measured with a probe port (2026-11-28, vcpkg
# 2026-09-26): a junction in CURRENT_PACKAGES_DIR is silently dropped on install
# ("The tag present in the reparse point buffer is invalid", reported as
# success), and a directory symlink survives install but the binary cache
# archives *through* it, so a cache restore yields a copy of the whole SDK
# include tree instead of a link. A package is files; a link is not one.
#
# The SDK version is not part of the package ABI. After an SDK upgrade the
# config script reports the recorded directory as missing; bump port-version in
# vcpkg.json to re-record (a plain reinstall would just restore the cached one).
set(VCPKG_POLICY_EMPTY_INCLUDE_FOLDER enabled)

if(NOT DEFINED ENV{WindowsSdkDir} OR NOT DEFINED ENV{WindowsSDKVersion})
    message(FATAL_ERROR "WindowsSdkDir/WindowsSDKVersion are not set; vcpkg did not build this port inside vcvars.")
endif()

file(TO_CMAKE_PATH "$ENV{WindowsSdkDir}" TGIT_WINSDK_ROOT)
string(REGEX REPLACE "/+$" "" TGIT_WINSDK_ROOT "${TGIT_WINSDK_ROOT}")
string(REGEX REPLACE "[\\/]+$" "" TGIT_WINSDK_VERSION "$ENV{WindowsSDKVersion}")
# The SDK's Lib subdirectories are named by architecture exactly as vcpkg names
# it (x64, arm64), so the triplet's value is the directory name.
set(TGIT_WINSDK_ARCH "${VCPKG_TARGET_ARCHITECTURE}")

foreach(probe IN ITEMS
        "Include/${TGIT_WINSDK_VERSION}/um/Windows.h"
        "Lib/${TGIT_WINSDK_VERSION}/um/${TGIT_WINSDK_ARCH}/kernel32.lib")
    if(NOT EXISTS "${TGIT_WINSDK_ROOT}/${probe}")
        message(FATAL_ERROR "vcvars selected SDK ${TGIT_WINSDK_VERSION}, but ${TGIT_WINSDK_ROOT}/${probe} does not exist.")
    endif()
endforeach()

configure_file(
    "${CMAKE_CURRENT_LIST_DIR}/tgit-winsdk-config.cmake.in"
    "${CURRENT_PACKAGES_DIR}/share/${PORT}/tgit-winsdk-config.cmake"
    @ONLY)

file(WRITE "${CURRENT_PACKAGES_DIR}/share/${PORT}/copyright"
"This package contains no Windows SDK content. It records the location of the
Windows SDK installed on the build machine; that SDK is licensed by Microsoft
under its own terms (see ${TGIT_WINSDK_ROOT}/Licenses).
")
