cmake_minimum_required(VERSION 3.24)
project(sindre_pack_cpp LANGUAGES CXX)

if(MSVC AND CMAKE_SIZEOF_VOID_P LESS 8)
    message(FATAL_ERROR "This project now produces the x64 release only")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>" CACHE STRING
    "Use the static MSVC runtime for distributable builder/SFX binaries")

add_library(pack_core STATIC
    src/pack_core.cpp
    src/runtime_assets.cpp
)
target_include_directories(pack_core PUBLIC include)

add_executable(sindre-pack-gui WIN32
    src/main.cpp
    resources/main.rc
)
target_link_libraries(sindre-pack-gui PRIVATE pack_core user32 gdi32 comdlg32 shell32 comctl32 version ole32 advapi32)
if(MSVC)
    target_compile_options(pack_core PRIVATE $<$<CONFIG:Release>:/W4 /WX /EHsc /utf-8 /GS->)
    target_compile_options(sindre-pack-gui PRIVATE $<$<CONFIG:Release>:/W4 /WX /EHsc /utf-8 /GS->)
    # The original WCS tool exposes UPX compression. Disable MSVC Control Flow
    # Guard for the portable builder image so legacy UPX 3.x can pack it.
    target_link_options(sindre-pack-gui PRIVATE $<$<CONFIG:Release>:/GUARD:NO>)
    target_compile_definitions(pack_core PRIVATE UNICODE _UNICODE NOMINMAX)
    target_compile_definitions(sindre-pack-gui PRIVATE UNICODE _UNICODE NOMINMAX)
endif()

# Runtime assets are declared before both GUI targets so each front end embeds
# the same verified x64 7-Zip backend.
set(SINDRE_PACK_RUNTIME_ARCH x64)
set(SINDRE_PACK_RUNTIME_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/../runtime/${SINDRE_PACK_RUNTIME_ARCH}")
configure_file(resources/7z_runtime.rc.in "${CMAKE_CURRENT_BINARY_DIR}/7z_runtime.rc" @ONLY)

# Modern Qt Widgets front end. The legacy Win32 target remains available while
# the Qt front end is being validated against the original workflow.
find_package(Qt5 COMPONENTS Widgets QUIET)
if(Qt5Widgets_FOUND)
    add_executable(sindre-pack-qt WIN32
        src/qt_main.cpp
        resources/main.rc
    )
    target_link_libraries(sindre-pack-qt PRIVATE pack_core Qt5::Widgets)
    target_sources(sindre-pack-qt PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/7z_runtime.rc")
    target_compile_definitions(sindre-pack-qt PRIVATE UNICODE _UNICODE NOMINMAX)
    if(MSVC)
        target_compile_options(sindre-pack-qt PRIVATE $<$<CONFIG:Release>:/W4 /EHsc /utf-8>)
        target_link_options(sindre-pack-qt PRIVATE $<$<CONFIG:Release>:/SUBSYSTEM:WINDOWS>)
    endif()
    add_custom_command(TARGET sindre-pack-qt POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory
                "$<TARGET_FILE_DIR:sindre-pack-qt>/runtime/${SINDRE_PACK_RUNTIME_ARCH}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${SINDRE_PACK_RUNTIME_SOURCE}/7z.exe"
                "$<TARGET_FILE_DIR:sindre-pack-qt>/runtime/${SINDRE_PACK_RUNTIME_ARCH}/7z.exe"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${SINDRE_PACK_RUNTIME_SOURCE}/7z.dll"
                "$<TARGET_FILE_DIR:sindre-pack-qt>/runtime/${SINDRE_PACK_RUNTIME_ARCH}/7z.dll"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/../runtime/7zsd_All_${SINDRE_PACK_RUNTIME_ARCH}.sfx"
                "$<TARGET_FILE_DIR:sindre-pack-qt>/runtime/${SINDRE_PACK_RUNTIME_ARCH}/7zsd_All_${SINDRE_PACK_RUNTIME_ARCH}.sfx"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/../runtime/NOTICE-7ZIP.txt"
                "$<TARGET_FILE_DIR:sindre-pack-qt>/runtime/NOTICE-7ZIP.txt"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/../runtime/7z-backend-manifest.json"
                "$<TARGET_FILE_DIR:sindre-pack-qt>/runtime/7z-backend-manifest.json"
        VERBATIM)
endif()

# Stage the verified 7-Zip CLI+DLL sidecar beside the native builder. The
# compression adapter validates this absolute runtime and embeds the matching
# files into the native 7z output. The release intentionally stages x64 only.
set(SINDRE_PACK_RUNTIME_ARCH x64)
set(SINDRE_PACK_RUNTIME_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/../runtime/${SINDRE_PACK_RUNTIME_ARCH}")
configure_file(resources/7z_runtime.rc.in "${CMAKE_CURRENT_BINARY_DIR}/7z_runtime.rc" @ONLY)
target_sources(sindre-pack-gui PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/7z_runtime.rc")
add_custom_command(TARGET sindre-pack-gui POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory
            "$<TARGET_FILE_DIR:sindre-pack-gui>/runtime/${SINDRE_PACK_RUNTIME_ARCH}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${SINDRE_PACK_RUNTIME_SOURCE}/7z.exe"
            "$<TARGET_FILE_DIR:sindre-pack-gui>/runtime/${SINDRE_PACK_RUNTIME_ARCH}/7z.exe"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${SINDRE_PACK_RUNTIME_SOURCE}/7z.dll"
            "$<TARGET_FILE_DIR:sindre-pack-gui>/runtime/${SINDRE_PACK_RUNTIME_ARCH}/7z.dll"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/../runtime/7zsd_All_${SINDRE_PACK_RUNTIME_ARCH}.sfx"
            "$<TARGET_FILE_DIR:sindre-pack-gui>/runtime/${SINDRE_PACK_RUNTIME_ARCH}/7zsd_All_${SINDRE_PACK_RUNTIME_ARCH}.sfx"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/../runtime/NOTICE-7ZIP.txt"
            "$<TARGET_FILE_DIR:sindre-pack-gui>/runtime/NOTICE-7ZIP.txt"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/../runtime/7z-backend-manifest.json"
            "$<TARGET_FILE_DIR:sindre-pack-gui>/runtime/7z-backend-manifest.json"
    VERBATIM)





