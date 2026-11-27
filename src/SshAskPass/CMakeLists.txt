add_executable(SshAskPass WIN32)  # GUI subsystem: entry point is _tWinMain, not main

target_sources(SshAskPass
    PRIVATE
        Resource.h
        SshAskPass.cpp
        SshAskPass.rc
)

target_link_libraries(SshAskPass
    PRIVATE
        UxTheme
        winhttp
        rpcrt4
        gdi32
        crypt32

        detours
        libtgit   # DarkModeHelper, DPIAware, RIAA, Registry; -I for <libtgit/version.h> in the .rc2
)
