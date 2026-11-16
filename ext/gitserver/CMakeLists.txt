# tgit-gitserver.exe: a real git program (main() as in git's common-main.c)
# that serves one working copy per process to gitdll.dll over the pipe
# protocol in ext/gitdll/gitserver_protocol.h. See doc/GitServer.md.
#
# It links libgit.lib and nothing of TortoiseGit's: never gitdll, tgitlib or
# libgit2, which would put two git implementations into one image.
#
# C only, so it links with the C linker and stays out of `import std`.
add_executable(tgit-gitserver)

target_sources(tgit-gitserver
    PRIVATE
        gitserver.c
        # The wire format; included by relative path, so ext/gitdll (with its
        # own version.h) never lands on this target's include path.
        "${CMAKE_SOURCE_DIR}/ext/gitdll/gitserver_protocol.h"
)

# git's headers include compat headers by these roots, as ext/gitdll did when
# it linked libgit. Never the tgit-libgit root itself: git's version.h would
# shadow ours. tgit-libgit-defines.h is the first #include of gitserver.c
# (as it was in gitdll.c), not a /FI: it decides struct layouts.
set(_tgit_libgit_inc "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/include/tgit-libgit")
target_include_directories(tgit-gitserver
    PRIVATE
        "${_tgit_libgit_inc}/compat/poll"
        "${_tgit_libgit_inc}/compat/fnmatch"
        "${_tgit_libgit_inc}/compat/regex"
        "${_tgit_libgit_inc}/compat/win32"
        "${_tgit_libgit_inc}/compat/vcbuild/include"
)

# Full path rather than the bare name gitdll used: a bare name gives ninja no
# file dependency, so a rebuilt port would not relink the server.
set(_tgit_libgit_lib
    "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/$<$<CONFIG:Debug>:debug/>lib/libgit.lib")
target_link_libraries(tgit-gitserver
    PRIVATE
        ${_tgit_libgit_lib}
        ZLIB::ZLIB
        # git's own CMakeLists links exactly these two into git.exe; the
        # defines header also names them with #pragma comment(lib).
        ws2_32
        ntdll
)

# git's link line for its programs (contrib/buildsystems/CMakeLists.txt:798).
# /ENTRY is load-bearing: the CRT must call compat/mingw.c's wmain() (UTF-8
# argv, std handle redirection, fscache/pinfo critical sections, _O_BINARY),
# which then calls our main(). Without it the linker would pick
# mainCRTStartup and skip all of that.
# /SUBSYSTEM:CONSOLE creates no console: the proxy spawns with
# DETACHED_PROCESS.
target_link_options(tgit-gitserver
    PRIVATE
        /IGNORE:4217
        /IGNORE:4049
        /ENTRY:wmainCRTStartup
        /SUBSYSTEM:CONSOLE
        invalidcontinue.obj
)

# git.exe gets its supportedOS manifest from git.res (git.rc.in); without one
# GetVersion() reports 6.2 build 9200, and compat/mingw.c's wmain then sets
# TERM=cygwin for every child (filters, hooks), never adds
# SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE, and uname() says Windows 6.2.
# TortoiseGit's own compatibility manifest declares the same Windows 10/11.
tgit_app_manifests(tgit-gitserver)

# The output lands in the shared ${CMAKE_BINARY_DIR}/bin (root
# CMAKE_RUNTIME_OUTPUT_DIRECTORY), beside gitdll.dll, where the proxy looks
# for it. Installed beside it too: gitdll's install(TARGETS) names the same
# RUNTIME DESTINATION, and the proxy finds the server only in its own directory.
install(TARGETS tgit-gitserver RUNTIME DESTINATION bin)

# ext/gitdll/CMakeLists.txt owns add_dependencies(gitdll tgit-gitserver): the
# proxy is useless without the server, so anything linking gitdll builds it.
