cmake_minimum_required(VERSION 4.4)

# before project() — the gate is read when the CXX toolchain is discovered
set(CMAKE_EXPERIMENTAL_CXX_IMPORT_STD "f35a9ac6-8463-4d38-8eec-5d6008153e7d")

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS ON)
set(CMAKE_MFC_FLAG 2)
set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<$<CONFIG:Debug,RelWithDebInfo>:Embedded>")

# The triplet is a project decision, not a per-machine one: static libraries
# over the dynamic CRT, which is what UseOfMfc=Dynamic and every target's
# MSVC_RUNTIME_LIBRARY MultiThreadedDLL already assume. It has to be set before
# project(), because that is when the vcpkg toolchain reads it and runs the
# manifest install. The toolchain FORCE-lifts this value into the cache, so a
# build directory configured under another triplet corrects itself on the next
# configure - and a -DVCPKG_TARGET_TRIPLET on the command line does not win;
# change this line instead.
#
# Left alone, the toolchain derives the triplet from the compiler's platform
# and lands on plain x64-windows - the *dynamic* triplet, under which every
# vcpkg library becomes a DLL. VCPKG_DEFAULT_TRIPLET in the environment does
# not change that; the toolchain never reads it.
set(VCPKG_HOST_TRIPLET "x64-windows-static-md" CACHE STRING "" FORCE)
set(VCPKG_TARGET_TRIPLET "x64-windows-static-md" CACHE STRING "" FORCE)


#set(CMAKE_C_COMPILER_LAUNCHER   "${CMAKE_CURRENT_LIST_DIR}/cl-shim.cmd")
#set(CMAKE_CXX_COMPILER_LAUNCHER "${CMAKE_CURRENT_LIST_DIR}/cl-shim.cmd")



project(TortoiseGit)

# One meta-application: everything below applies to every target. The
# per-directory CMakeLists.txt files were mechanically translated from the
# vcxproj files and each repeated all of it; now they only describe their target.
find_package(MFC REQUIRED)
find_package(ZLIB REQUIRED)
find_package(libgit2 CONFIG REQUIRED)
find_package(GTest CONFIG REQUIRED)
find_package(ogdf CONFIG REQUIRED)
find_package(tgit-winsdk CONFIG REQUIRED)

add_compile_options(
    -utf-8
    -W3
    -external:W0
    $<$<COMPILE_LANGUAGE:CXX>:-wd4102>  # decorative goto labels
    $<$<COMPILE_LANGUAGE:CXX>:-wd4996>  # depracation TODO: later
)

add_library(tgit_std STATIC)
target_sources(tgit_std PUBLIC
	FILE_SET CXX_MODULES
	BASE_DIRS "$ENV{VCToolsInstallDir}/modules"
	FILES     "$ENV{VCToolsInstallDir}/modules/std.ixx"     # add std.compat.ixx if you use it
)
# `import std;` for every target.
# * CMake finds MSVC's std.ixx by itself; for clang-cl it only knows libc++ and libstdc++
# * SARIF tumbstone
if(CMAKE_C_COMPILER_ID STREQUAL "MSVC")
    if(CMAKE_VERSION VERSION_LESS 4.5)
        set(CMAKE_CXX_MODULE_STD ON)             # pre-4.5: don't ask for the experimental std
    else()
	    unset(CMAKE_CXX_STDLIB_MODULES_JSON)     # 4.5+: suppress automatic import std
    endif()

    add_compile_options(
        -external:anglebrackets
        -permissive-
        # "-experimental:log${CMAKE_BINARY_DIR}/CMakeFiles/$<TARGET_PROPERTY:NAME>.dir/"     # Can't use this <- CLion
    )

    # CLion compiler probe workaround.
#    string(APPEND CMAKE_CXX_COMPILE_OBJECT " -experimental:log${CMAKE_BINARY_DIR}/CMakeFiles/$<TARGET_PROPERTY:NAME>.dir/")
else ()
    # don't track dependencies from .rc files in this toolset
    set(CMAKE_NINJA_CMCLDEPS_RC OFF CACHE BOOL "" FORCE)

    target_compile_options(tgit_std
        PRIVATE
            -Wno-include-angled-in-module-purview
    )
    # Just some compile de-noise
    add_compile_options(
            -Wno-unused-command-line-argument
            -Wno-microsoft-string-literal-from-predefined
            -Wno-reserved-module-identifier   # clang: "std" is reserved
            -Wno-non-pod-varargs
            -Wno-deprecated-volatile
            -Wno-logical-op-parentheses
            -Wno-warn_unused_label
    )
endif()



add_compile_definitions(
    _WIN64
    WIN64
    UNICODE
    _UNICODE
    _WINDOWS
    WINDOWS
    WINVER=0x0A00
    _WIN32_WINNT=0x0A00
    _WIN32_IE=0x0A00
    NOMINMAX            # make Windows.h sane
    _AFXDLL             # the shared MFC DLLs, matching the triplet's dynamic CRT
    GIT_DEPRECATE_HARD
    ENABLE_INTSAFE_SIGNED_FUNCTIONS

    $<$<CONFIG:Debug>:DEBUG>
    $<$<CONFIG:Release>:NDEBUG>
    $<$<STREQUAL:${CMAKE_CXX_COMPILER_ARCHITECTURE_ID},x64>:_AMD64_>
    $<$<STREQUAL:${CMAKE_CXX_COMPILER_ARCHITECTURE_ID},ARM64>:_ARM64_>
)

# The vcpkg toolchain adds neither. Its include directory only reaches a target
# through an imported target's interface (libgit2::libgit2package carries it), so
# targets that link none of those - GitWCRev, SharedMFC, test/Cache - would lose
# git2.h and gsl/. SYSTEM makes it -external:I, which is what -external:W0 is for.
# The import libraries are needed because targets link vcpkg libraries by bare
# name (detours, libgit, OGDF, Scintilla ...).
include_directories(SYSTEM "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/include")
link_directories(
    "$<$<CONFIG:Debug>:${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/debug/lib>"
    "$<$<CONFIG:Release>:${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/lib>"
)

# The Windows SDK on the command line, not only in vcvars' INCLUDE/LIB: an entry
# replayed from compile_commands.json (clang-tidy, cl-shim, a hand-run cl)
# carries its flags but not the environment it ran in. tgit-winsdk names the SDK
# vcpkg built every port with, by its real path - the spelling vcvars, Rider and
# clang arrive at on their own. (Not the vcpkg_installed/<triplet>/winsdk
# junctions: a second spelling of a header is a second file to a path-keyed
# indexer, and Rider split HWND in two across a module import.) -external:I and
# /LIBPATH are searched before INCLUDE/LIB, so inside a Developer Prompt these
# simply win over the same directories.
include_directories(SYSTEM ${TGIT_WINSDK_INCLUDE_DIRS})
link_directories(${TGIT_WINSDK_LIBRARY_DIRS})


# Every executable and DLL - tests included - shares one directory, as the MSBuild
# layout's bin\ did: TortoiseGitProc loads gitdll.dll and starts TGitCache.exe,
# SshAskPass.exe and its siblings from its own directory, and a test finds the DLL
# it was linked against where the linker's own build put it. (Tests used to sit in
# bin\tests with a POST_BUILD copy of $<TARGET_RUNTIME_DLLS>, which only ran when
# the test relinked - rebuilding gitdll alone left the test loading the old one.)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# Every binary embeds ext/ms-manifests/composite.manifest - applied at the bottom of
# this file to every collected executable and DLL, so a new target cannot be
# forgotten. It is merged with the linker's own (trustInfo, and the Common-Controls
# v6 dependency TortoiseProc.cpp requests with #pragma comment(linker)). CMake
# embeds a source only when its extension is .manifest; a .xml is silently ignored.
#
# Only the *process* manifest is read for supportedOS, dpiAwareness, longPathAware
# and activeCodePage: in a DLL they are inert, and TortoiseShell.dll inside
# explorer.exe runs under Explorer's settings - including its ANSI code page.
set(TGIT_MANIFEST "${CMAKE_SOURCE_DIR}/ext/ms-manifests/composite.manifest")

# MIDL, which the Ninja generator (unlike the Visual Studio one) does not run on
# its own. Everything it writes goes to the calling directory's binary dir: the
# vcxproj era left _h.h/_i.c/_p.c/dlldata.c in the source tree, and a build that
# listed those as sources configured only on machines that still had them.
# midl.exe ships beside rc.exe in the SDK's bin dir; /cpp_cmd hands it the
# configured C compiler instead of whichever cl.exe PATH happens to hold.
# PROXY and TLB declare the outputs an IDL actually produces - a declared output
# MIDL never writes would leave the command permanently dirty.
cmake_path(GET CMAKE_RC_COMPILER PARENT_PATH TGIT_SDK_BIN_DIR)
find_program(TGIT_MIDL midl HINTS "${TGIT_SDK_BIN_DIR}" REQUIRED)
function(tgit_midl target idl)
    cmake_parse_arguments(PARSE_ARGV 2 arg "PROXY;TLB" "" "")
    cmake_path(GET idl STEM name)
    set(dir "${CMAKE_CURRENT_BINARY_DIR}")
    set(outputs "${dir}/${name}_h.h" "${dir}/${name}_i.c")
    if(arg_PROXY)
        list(APPEND outputs "${dir}/${name}_p.c" "${dir}/dlldata.c")
    endif()
    if(arg_TLB)
        list(APPEND outputs "${dir}/${name}.tlb")
    endif()
    add_custom_command(
        OUTPUT ${outputs}
        COMMAND "${TGIT_MIDL}" /nologo /W1 /char signed /env x64
                /cpp_cmd "${CMAKE_C_COMPILER}" /out "${dir}"
                /h "${name}_h.h" /iid "${name}_i.c" /proxy "${name}_p.c" /dlldata dlldata.c /tlb "${name}.tlb"
                "${CMAKE_CURRENT_SOURCE_DIR}/${idl}"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${idl}"
        COMMENT "MIDL ${idl}"
        VERBATIM)
    # The header makes this target - and, through the order-only chain, anything
    # linking it - wait for MIDL. The .c outputs are the caller's to compile or #include.
    target_sources(${target} PRIVATE "${dir}/${name}_h.h")
    target_include_directories(${target} PUBLIC "${dir}")
endfunction()


# Real git, out of process: one tgit-gitserver.exe per working copy. gitdll is
# its proxy and depends on it (doc/GitServer.md).
add_subdirectory(ext/gitserver)
add_subdirectory(ext/gitdll)
add_subdirectory(ext/AsyncFramework)

add_subdirectory(src/IBugTraqProvider)
add_subdirectory(src/libtgit)
add_subdirectory(src/GitWCRev)

add_subdirectory(ext/ResizableLib)
add_subdirectory(src/SharedMFC)
add_subdirectory(src/SshAskPass)
add_subdirectory(src/TGitCache)
add_subdirectory(src/TortoiseProc)
add_subdirectory(src/TortoiseStub)

add_subdirectory(src/TortoiseGitBlame)
add_subdirectory(src/TortoiseShell)
add_subdirectory(src/TortoiseUDiff)


add_subdirectory(test/Cache)
add_subdirectory(test/ShellBench)
add_subdirectory(test/TgitUnitTests)


# Local CI is `ninja TGitUnitTests` + running it. Make that one target build every
# other target too: TortoiseProc, TortoiseShell, ... are linked by nothing the tests
# link, so without this a broken app binary goes unnoticed until someone builds `all`.
# Collected, not listed by hand, so a new target cannot be forgotten; EXCLUDE_FROM_ALL
# targets stay out, so the set is exactly what a plain `ninja` builds.
function(tgit_collect_buildsystem_targets out dir)
    get_property(targets DIRECTORY "${dir}" PROPERTY BUILDSYSTEM_TARGETS)
    get_property(subdirs DIRECTORY "${dir}" PROPERTY SUBDIRECTORIES)
    foreach(sub IN LISTS subdirs)
        tgit_collect_buildsystem_targets(sub_targets "${sub}")
        list(APPEND targets ${sub_targets})
    endforeach()
    set(${out} ${targets} PARENT_SCOPE)
endfunction()

tgit_collect_buildsystem_targets(tgit_all_targets "${CMAKE_SOURCE_DIR}")
set(tgit_ci_dependencies "")
foreach(t IN LISTS tgit_all_targets)
    get_target_property(type ${t} TYPE)
    get_target_property(excluded ${t} EXCLUDE_FROM_ALL)
    if(t STREQUAL "TGitUnitTests" OR type STREQUAL "INTERFACE_LIBRARY" OR excluded)
        continue()
    endif()
    list(APPEND tgit_ci_dependencies ${t})
endforeach()
add_dependencies(TGitUnitTests ${tgit_ci_dependencies})
message(STATUS "TGitUnitTests depends on every buildsystem target: ${tgit_ci_dependencies}")

# The one manifest (see TGIT_MANIFEST above), for every linked binary - test
# executables and EXCLUDE_FROM_ALL ones included.
set(tgit_manifested "")
foreach(t IN LISTS tgit_all_targets)
    get_target_property(type ${t} TYPE)
    if(type MATCHES "^(EXECUTABLE|SHARED_LIBRARY|MODULE_LIBRARY)$")
        target_sources(${t} PRIVATE "${TGIT_MANIFEST}")
        list(APPEND tgit_manifested ${t})
    endif()
endforeach()
message(STATUS "composite.manifest embedded in: ${tgit_manifested}")


string(TIMESTAMP CURRENT_TIME "%Y-%m-%d %H:%M:%S")
message(STATUS "configure timestamp: ${CURRENT_TIME}")
