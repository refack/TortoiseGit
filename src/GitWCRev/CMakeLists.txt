# What both executables do, and what the unit tests test.
add_library(GitWCRevLib STATIC)

target_sources(GitWCRevLib
    PUBLIC
        FILE_SET CXX_MODULES
        BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/modules"
    FILES
        modules/GitWCRev.ixx
        modules/WCStatus.ixx
)

target_link_libraries(GitWCRevLib PUBLIC tgitlib)


add_executable(GitWCRev
    main.cpp
    GitWCRev.rc
)

tgit_app_manifests(GitWCRev)
target_link_libraries(GitWCRev PRIVATE GitWCRevLib)


add_executable(GitWCRevCOM WIN32
    GitWCRevCOM.cpp     # #includes the MIDL output GitWCRevCOM_i.c, so that one is not compiled on its own
    GitWCRevCOM.rc
)

tgit_app_manifests(GitWCRevCOM)
tgit_midl(GitWCRevCOM GitWCRevCOM.idl TLB)
target_link_libraries(GitWCRevCOM PRIVATE GitWCRevLib runtimeobject)  # runtimeobject: winrt::hresult_error

# the .rc embeds the type library; rc's dependency scan does not see binary
# resources, so the edge is declared here
set_source_files_properties(GitWCRevCOM.rc PROPERTIES
    OBJECT_DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/GitWCRevCOM.tlb")
