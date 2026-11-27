
# Prebuilt 64-bit MSVC libraries: not for MinGW (e.g. the Windows 2000 build)
if (OS_IS_WIN AND MSVC)
    include(FetchContent)
    FetchContent_Declare(
      musescore_prebuild_win_deps
      GIT_REPOSITORY https://github.com/musescore/musescore_prebuild_win_deps.git
      GIT_TAG        HEAD
    )
    FetchContent_MakeAvailable(musescore_prebuild_win_deps)
    set(DEPENDENCIES_DIR ${musescore_prebuild_win_deps_SOURCE_DIR})
    set(DEPENDENCIES_LIB_DIR ${DEPENDENCIES_DIR}/libx64)
    set(DEPENDENCIES_INC ${DEPENDENCIES_DIR}/include)
endif()
