cmake_minimum_required(VERSION 3.16)

project(engraving_app LANGUAGES CXX)

set(CMAKE_INCLUDE_CURRENT_DIR ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(MU_ROOT ${CMAKE_CURRENT_LIST_DIR}/../..)
set(MUSE_FRAMEWORK_PATH ${MU_ROOT})

set(CMAKE_MODULE_PATH
    ${MU_ROOT}/buildscripts
    ${MU_ROOT}/buildscripts/cmake
    ${MU_ROOT}/src/framework/cmake
    ${CMAKE_MODULE_PATH}
)

include(SetupBuildEnvironment)
include(GetPlatformInfo)

include_directories(
    ${CMAKE_CURRENT_LIST_DIR}
    ${MU_ROOT}/thirdparty/dtl
)

set(THIRDPARTY_DIR ${MU_ROOT}/thirdparty)

set(MUSE_QT_SUPPORT OFF)
include(${MU_ROOT}/src/framework/cmake/MuseSetupConfiguration.cmake)

# Windows 2000 cross build (win2k/build.sh): zlib comes from the cross-built deps
if (MINGW AND WIN2K_DEPS)
    include_directories(${WIN2K_DEPS}/include)
    link_directories(${WIN2K_DEPS}/lib)
endif()

set(GLOBAL_NO_INTERNAL ON)
add_subdirectory(${MU_ROOT}/src/framework/global global)

set(DRAW_NO_INTERNAL ON)
add_subdirectory(${MU_ROOT}/src/framework/draw draw)

set(ENGRAVING_NO_INTERNAL ON)
set(ENGRAVING_NO_ACCESSIBILITY ON)
add_subdirectory(${MU_ROOT}/src/engraving engraving)

add_subdirectory(${MU_ROOT}/src/importexport/guitarpro guitarpro)

set(MUSICXML_NO_INTERNAL ON)
add_subdirectory(${MU_ROOT}/src/importexport/musicxml musicxml)

add_executable(engraving_app
    fontproviderstub.cpp
    fontproviderstub.h
    main.cpp
)

target_include_directories(engraving_app PUBLIC
    ${MU_ROOT}
    ${MU_ROOT}/src
    ${MU_ROOT}/src/framework
    ${MU_ROOT}/src/framework/global
)

target_link_libraries(engraving_app
    muse::global
    muse::draw
    engraving
    iex_guitarpro
    iex_musicxml
)

# --- score_layout_noqt: load a score, lay it out, write pages as SVG, all without Qt ---
#
# The normal app measures text with Qt (QFontProvider). Here MuseScore's own
# FreeType/HarfBuzz font engine (draw/internal/fontprovider etc.) is used instead,
# and file access goes through a std::filesystem IFileSystem (stdfilesystem.cpp).

include(${MU_ROOT}/src/framework/draw/cmake/SetupFreeType.cmake)
include(${MU_ROOT}/src/framework/draw/cmake/SetupHarfBuzz.cmake)

# Version recorded in saved files: version.cmake, and the git revision
include(${MU_ROOT}/version.cmake)
execute_process(COMMAND git rev-parse --short=10 HEAD WORKING_DIRECTORY ${MU_ROOT}
    OUTPUT_VARIABLE NOQT_APP_REVISION OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)

add_library(noqt_engine STATIC
    noqtengine.cpp
    noqtengine.h
    documentimpl.h
    textediting.cpp
    textformat.cpp
    handles.cpp
    scoreediting.cpp
    properties.cpp
    styles.cpp
    addnotation.cpp
    notationpalette.cpp
    slides.cpp
    presentation.cpp
    pptrecords.h
    renderstats.h
    stdfilesystem.cpp
    stdfilesystem.h
    engravingconfigurationstub.h
    applicationstub.h
    textoutliner.cpp
    textoutliner.h
    pdfexport.cpp
    pdfexport.h
    pngexport.cpp
    pngexport.h
    svgexport.cpp
    svgexport.h
    raster.cpp
    raster.h
    palette.cpp
    palette.h

    # MuseScore's FreeType font engine (not built by DRAW_NO_INTERNAL)
    ${MU_ROOT}/src/framework/draw/internal/fontprovider.cpp
    ${MU_ROOT}/src/framework/draw/internal/fontsdatabase.cpp
    ${MU_ROOT}/src/framework/draw/internal/fontsengine.cpp
    ${MU_ROOT}/src/framework/draw/internal/fontfaceft.cpp
    ${MU_ROOT}/src/framework/draw/internal/fontfacedu.cpp

    # SMuFL music font loading (not built by ENGRAVING_NO_INTERNAL)
    ${MU_ROOT}/src/engraving/internal/engravingfontsprovider.cpp
    ${MU_ROOT}/src/engraving/internal/engravingfont.cpp
)

target_compile_definitions(noqt_engine PRIVATE
    MU_SOURCE_ROOT="${MU_ROOT}"
    NOQT_APP_VERSION="${MUSE_APP_VERSION}"
    NOQT_APP_REVISION="${NOQT_APP_REVISION}"
    # Despite its name this only switches off the msdfgen glyph rendering path
    # (not built here); measuring and shaping stay FreeType/HarfBuzz.
    MUSE_MODULE_DRAW_USE_QTTEXTDRAW
)

target_include_directories(noqt_engine PRIVATE
    ${MU_ROOT}
    ${MU_ROOT}/src
    ${MU_ROOT}/src/framework
    ${MU_ROOT}/src/framework/global
    ${MU_ROOT}/src/engraving
    ${MU_ROOT}/src/engraving/infrastructure
    ${MU_ROOT}/src/framework/draw
    ${FREETYPE_INCLUDE_DIRS}
    ${HARFBUZZ_INCLUDE_DIRS}
)

target_link_libraries(noqt_engine PUBLIC
    engraving
    muse::draw
    muse::global
    ${FREETYPE_LIBRARIES}
    ${HARFBUZZ_LIBRARIES}
)

# Windows: shim for functions Windows 2000 lacks (see the file)
set(WIN2K_COMPAT_SOURCES )
if (WIN32)
    set(WIN2K_COMPAT_SOURCES win2k/win2kcompat.cpp)
endif()

add_executable(score_layout_noqt layoutmain.cpp ${WIN2K_COMPAT_SOURCES})
target_link_libraries(score_layout_noqt noqt_engine)

# noqt_edit_test: runs editing commands on a score and prints the notes (a check of
# the engine's editing without a UI)
add_executable(noqt_edit_test edittest.cpp ${WIN2K_COMPAT_SOURCES})
target_link_libraries(noqt_edit_test noqt_engine)

# --- composer: score editor on wxWidgets 2.8+ (no Qt) ---
#
# Configure with -DWX_CONFIG=/path/to/wx-config of a static Unicode wx build.
# The composer only includes noqtengine.h, never engine headers.

set(WX_CONFIG "" CACHE FILEPATH "wx-config of a wxWidgets 2.8+ build; enables composer")
if (WX_CONFIG)
    execute_process(COMMAND ${WX_CONFIG} --cxxflags OUTPUT_VARIABLE WX_CXXFLAGS OUTPUT_STRIP_TRAILING_WHITESPACE)
    execute_process(COMMAND ${WX_CONFIG} --libs aui,adv,core,base OUTPUT_VARIABLE WX_LIBS OUTPUT_STRIP_TRAILING_WHITESPACE)
    execute_process(COMMAND ${WX_CONFIG} --version OUTPUT_VARIABLE WX_VERSION OUTPUT_STRIP_TRAILING_WHITESPACE)
    separate_arguments(WX_CXXFLAGS UNIX_COMMAND "${WX_CXXFLAGS}")
    separate_arguments(WX_LIBS UNIX_COMMAND "${WX_LIBS}")
    list(TRANSFORM WX_CXXFLAGS REPLACE "^-I" "-isystem") # no warnings from wx 2.8's own headers
    message(STATUS "composer: wxWidgets ${WX_VERSION}")

    # The build number in Help > About: one more whenever anything the composer is made of
    # has changed (its sources, the engine), counted for all builds (Linux and Windows) in
    # the repository's builds folder
    set(COMPOSER_BUILD_COUNTER "${CMAKE_CURRENT_SOURCE_DIR}/../../builds/composer-build-number" CACHE FILEPATH
        "File with the composer's last build number")
    file(GLOB COMPOSER_INPUTS "${CMAKE_CURRENT_SOURCE_DIR}/composer/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/composer/*.h")
    add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/buildnumber.cpp"
        COMMAND "${CMAKE_COMMAND}" "-DCOUNTER=${COMPOSER_BUILD_COUNTER}" "-DOUT=${CMAKE_CURRENT_BINARY_DIR}/buildnumber.cpp"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/composer/buildnumber.cmake"
        DEPENDS ${COMPOSER_INPUTS} noqt_engine engraving muse_draw muse_global "${CMAKE_CURRENT_SOURCE_DIR}/composer/buildnumber.cmake"
        COMMENT "Composer build number"
        VERBATIM)

    add_executable(composer "${CMAKE_CURRENT_BINARY_DIR}/buildnumber.cpp" composer/composer.cpp composer/shortcuts.cpp composer/shortcuts.h composer/newscoredialog.cpp composer/newscoredialog.h
        composer/propertiespanel.cpp composer/propertiespanel.h
        composer/palettepanel.cpp composer/palettepanel.h composer/toolbaricons.cpp composer/toolbaricons.h
        composer/exportdialog.cpp composer/exportdialog.h composer/slidesdialog.cpp composer/slidesdialog.h
        composer/presentationdialog.cpp composer/presentationdialog.h
        composer/styledialog.cpp composer/styledialog.h composer/scorepropertiesdialog.cpp composer/scorepropertiesdialog.h
        composer/splitmeasuresdialog.cpp composer/splitmeasuresdialog.h
        composer/audio.cpp composer/audio.h ${WIN2K_COMPAT_SOURCES})
    target_compile_options(composer PRIVATE ${WX_CXXFLAGS} -Wno-deprecated-copy -Wno-deprecated-declarations)
    if (MINGW)
        # MuseScore builds MinGW code with -mno-ms-bitfields; wx was built with
        # the default, and its structs must have the same layout on both sides
        target_compile_options(composer PRIVATE -mms-bitfields)
    endif()
    target_link_libraries(composer noqt_engine ${WX_LIBS})

    # Sound (composer/audio.cpp): waveOut on Windows, PulseAudio on Linux if found
    if (WIN32)
        target_link_libraries(composer winmm)
    else()
        find_package(PkgConfig QUIET)
        if (PkgConfig_FOUND)
            pkg_check_modules(PULSE_SIMPLE QUIET libpulse-simple)
        endif()
        if (PULSE_SIMPLE_FOUND)
            target_compile_definitions(composer PRIVATE COMPOSER_HAVE_PULSE)
            target_include_directories(composer PRIVATE ${PULSE_SIMPLE_INCLUDE_DIRS})
            target_link_libraries(composer ${PULSE_SIMPLE_LIBRARIES} pthread)
            message(STATUS "composer: sound via PulseAudio")
        else()
            message(STATUS "composer: no PulseAudio (libpulse-simple), no sound")
        endif()
    endif()
    if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
        # wxGTK 2.8 calls Xlib directly; and keep our static FreeType/HarfBuzz
        # private, so GTK/Pango keep using the system ones
        target_link_libraries(composer X11)
        target_link_options(composer PRIVATE -Wl,--exclude-libs,ALL)
    endif()
endif()
