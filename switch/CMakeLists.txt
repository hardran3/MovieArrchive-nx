cmake_minimum_required(VERSION 3.18)

set(BOREALIS_LIBRARY ${CMAKE_CURRENT_SOURCE_DIR}/library/borealis/library)

# build options
include(${BOREALIS_LIBRARY}/cmake/commonOption.cmake)

option(USE_SHARED_LIB "Whether to use shared libs provided by system" OFF)
cmake_dependent_option(USE_SYSTEM_FMT "" OFF "NOT USE_SHARED_LIB" ON)
cmake_dependent_option(USE_SYSTEM_TINYXML2 "" OFF "NOT USE_SHARED_LIB" ON)
cmake_dependent_option(USE_SYSTEM_TWEENY "" OFF "NOT USE_SHARED_LIB" ON)
cmake_dependent_option(USE_SYSTEM_GLFW "" OFF "NOT USE_SHARED_LIB" ON)

# toolchain (sets PLATFORM_* handling, USE_GLFW/USE_DEKO3D defaults)
include(${BOREALIS_LIBRARY}/cmake/toolchain.cmake)

project(MovieArchive)

set(VERSION_MAJOR "0")
set(VERSION_MINOR "1")
set(VERSION_ALTER "0")
set(PROJECT_TITLEID "010ff000ffff4d41")
set(PROJECT_AUTHOR "movie-archive")
set(PROJECT_ICON ${CMAKE_CURRENT_SOURCE_DIR}/resources/icon/icon.jpg)
set(PROJECT_RESOURCES ${CMAKE_CURRENT_SOURCE_DIR}/resources)

add_subdirectory(library)

find_package(Threads REQUIRED)
list(APPEND APP_PLATFORM_LIB ${CMAKE_THREAD_LIBS_INIT})

file(GLOB_RECURSE MAIN_SRC CONFIGURE_DEPENDS src/*.cpp)

if (PLATFORM_SWITCH)
    if (USE_DEKO3D)
        set(APP_PLATFORM_LIB
            deko3d
            mbedtls mbedx509 mbedcrypto wslay
            nx m
        )
    else ()
        set(APP_PLATFORM_LIB
            glfw3 EGL glapi drm_nouveau
            mbedtls mbedx509 mbedcrypto wslay
            nx m
        )
    endif ()
    list(APPEND MAIN_SRC ${BOREALIS_LIBRARY}/lib/platforms/switch/switch_wrapper.c)

    # libcurl for cover downloads (switch-curl in the devkitPro image).
    find_package(PkgConfig REQUIRED)
    pkg_search_module(LIBCURL REQUIRED libcurl)
    link_directories(${LIBCURL_LIBRARY_DIRS})
    list(APPEND APP_PLATFORM_INCLUDE ${LIBCURL_INCLUDE_DIRS})
    list(APPEND APP_PLATFORM_LIB ${LIBCURL_LIBRARIES})

    # libmpv for playback. This is not the stock portlib: build-mpv.sh builds
    # averne's mpv fork with the nvtegra hwdec and the hos audio output. The
    # image's pkg-config keeps its own search path, so link it by path and copy
    # the library list from its mpv.pc.
    set(MPV_PREFIX ${CMAKE_CURRENT_SOURCE_DIR}/third_party/mpv-install)
    if (NOT EXISTS ${MPV_PREFIX}/lib/libmpv.a)
        message(FATAL_ERROR "${MPV_PREFIX}/lib/libmpv.a is missing: run ./build-mpv.sh first")
    endif ()
    list(APPEND APP_PLATFORM_INCLUDE ${MPV_PREFIX}/include)
    list(APPEND APP_PLATFORM_LIB
        ${MPV_PREFIX}/lib/libmpv.a
        ${MPV_PREFIX}/lib/libuam.a
        deko3d
        avfilter swscale postproc avformat jpeg avcodec dav1d swresample avutil
        archive ass nx fribidi freetype bz2 png16 harfbuzz placebo m z lzma zstd)
endif ()

program_target(${PROJECT_NAME} "${MAIN_SRC}")
set_target_properties(${PROJECT_NAME} PROPERTIES CXX_STANDARD 17)
target_include_directories(${PROJECT_NAME} PRIVATE src third_party/json ${APP_PLATFORM_INCLUDE})
target_compile_options(${PROJECT_NAME} PRIVATE -ffunction-sections -fdata-sections ${APP_PLATFORM_OPTION})
target_link_libraries(${PROJECT_NAME} PRIVATE borealis ${APP_PLATFORM_LIB})

# nanovg for deko3d loads precompiled shaders from romfs.
if (PLATFORM_SWITCH AND USE_DEKO3D)
    set(SHADER_SRC ${BOREALIS_LIBRARY}/lib/extern/nanovg/deko3d/shaders)
    set(SHADER_OUT ${CMAKE_CURRENT_SOURCE_DIR}/resources/shaders)
    file(MAKE_DIRECTORY ${SHADER_OUT})
    set(SHADER_FILES)
    foreach(shader fill_vsh)
        add_custom_command(OUTPUT ${SHADER_OUT}/${shader}.dksh
            COMMAND uam -s vert -o ${SHADER_OUT}/${shader}.dksh ${SHADER_SRC}/${shader}.glsl
            DEPENDS ${SHADER_SRC}/${shader}.glsl)
        list(APPEND SHADER_FILES ${SHADER_OUT}/${shader}.dksh)
    endforeach()
    foreach(shader fill_fsh fill_aa_fsh)
        add_custom_command(OUTPUT ${SHADER_OUT}/${shader}.dksh
            COMMAND uam -s frag -o ${SHADER_OUT}/${shader}.dksh ${SHADER_SRC}/${shader}.glsl
            DEPENDS ${SHADER_SRC}/${shader}.glsl)
        list(APPEND SHADER_FILES ${SHADER_OUT}/${shader}.dksh)
    endforeach()
    add_custom_target(MovieArchiveShaders ALL DEPENDS ${SHADER_FILES})
endif ()

if (PLATFORM_SWITCH)
    add_custom_target(${PROJECT_NAME}.nro DEPENDS ${PROJECT_NAME}
        # The static mpv carries debug info; strip it before packing the romfs.
        COMMAND ${CMAKE_STRIP} ${PROJECT_NAME}.elf
        COMMAND ${NX_NACPTOOL_EXE} --create "${PROJECT_NAME}" "${PROJECT_AUTHOR}" "${VERSION_MAJOR}.${VERSION_MINOR}.${VERSION_ALTER}" ${PROJECT_NAME}.nacp --titleid=${PROJECT_TITLEID}
        COMMAND ${CMAKE_COMMAND} -E copy_directory ${PROJECT_RESOURCES} ${CMAKE_BINARY_DIR}/resources
        COMMAND ${CMAKE_COMMAND} -E remove_directory ${CMAKE_BINARY_DIR}/resources/font
        COMMAND ${NX_ELF2NRO_EXE} ${PROJECT_NAME}.elf ${PROJECT_NAME}.nro --icon=${PROJECT_ICON} --nacp=${PROJECT_NAME}.nacp --romfsdir=${CMAKE_BINARY_DIR}/resources
    )
    if (USE_DEKO3D)
        add_dependencies(${PROJECT_NAME}.nro MovieArchiveShaders)
    endif ()
endif ()
