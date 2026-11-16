# gitdll.dll is a proxy (doc\GitServer.md): it keeps every gitdll.h export and
# forwards the git work over two pipes to tgit-gitserver.exe (ext\gitserver),
# one server per working copy. It links neither libgit nor zlib - real git lives
# only in the server - and it includes no git header. The exclude-list verbs,
# mailmap lookups, commit parsing and git_mkdir run in process, so TortoiseShell
# (inside explorer.exe) and TGitCache never start a server.
#
# Still SHARED: every consumer imports gitdll.dll, and the proxy finds the
# server beside its own module (GetModuleFileNameW on __ImageBase).
add_library(gitdll SHARED)

target_sources(gitdll
    PRIVATE
        die.cpp
        gitdll_proxy.cpp
        gitdll_exclude.cpp
        gitdll_internal.h
        gitdll.h
        gitserver_protocol.h        # shared with tgit-gitserver (plain C), the wire format
        gitdll.rc
        resource.h
)

# 1. Declare public headers and base include directory
target_sources(gitdll
    PUBLIC
        FILE_SET HEADERS
        BASE_DIRS .
        FILES gitdll.h
)

# 2. Install the target and its file sets. RUNTIME DESTINATION spelled out (it
# is CMake's default) because ext/gitserver installs tgit-gitserver.exe to the
# same one: the proxy looks for the server only beside gitdll.dll.
install(TARGETS gitdll
    EXPORT tgit_ext
    RUNTIME DESTINATION bin
    FILE_SET HEADERS DESTINATION .
)

target_include_directories(gitdll
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}"
)

target_compile_definitions(gitdll
    PRIVATE
        GITDLL_EXPORTS
)

# Every export is extern "C" and throws std::exception (the gitdll.h contract).
# Under the default /EHsc the compiler assumes extern "C" functions never throw
# and drops their unwind code, so a throw from git_init() skipped the round-trip
# lock's destructor: the mutex stayed owned and the next call reported a
# re-entrant call (doc\GitServer.md, open question 5). /EHc- keeps /EHs and
# drops only that assumption. Consumers still compile with /EHsc.
target_compile_options(gitdll
    PRIVATE
        /EHc-
)

# kernel32 and advapi32 (pipe DACL: ConvertSidToStringSid,
# ConvertStringSecurityDescriptorToSecurityDescriptor, GetTokenInformation)
# are all the proxy needs; wil is header-only from the vcpkg include directory.
target_link_libraries(gitdll
    PRIVATE
        advapi32
)

# The proxy is useless without the server it spawns: building anything that
# links gitdll builds tgit-gitserver.exe too. The root CMakeLists.txt must
# add_subdirectory(ext/gitserver) (next to ext/gitdll) for this target to exist.
add_dependencies(gitdll tgit-gitserver)
