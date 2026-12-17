set(_win_flags "")
if (MSVC)
    set(_win_flags "-DCMAKE_C_FLAGS=/D_CRT_DECLARE_NONSTDC_NAMES=0")
endif()

add_cmake_project(libdwarf
    URL "https://github.com/davea42/libdwarf-code/releases/download/v2.3.4/libdwarf-2.3.4.tar.xz"
    URL_HASH SHA256=099e338ee44e4e34817c8ecce5a88c591dc03a60abeb86f9180f0b89357821a8
    PATCH_COMMAND ${PATCH_CMD} ${CMAKE_CURRENT_LIST_DIR}/libdwarf.patch
    CMAKE_ARGS
        -DBUILD_DWARFDUMP=FALSE
        ${_win_flags}
)

set(DEP_libdwarf_DEPENDS zstd)
