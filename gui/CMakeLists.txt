cmake_minimum_required(VERSION 3.24)
project(sindre_pack_gui LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets)

set(PACK_CORE_LIBRARY "" CACHE FILEPATH
    "Path to the pack-core static/shared library built by Cargo")

add_executable(sindre-pack-gui
    src/main.cpp
)

target_include_directories(sindre-pack-gui PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(sindre-pack-gui PRIVATE Qt6::Widgets)

if(PACK_CORE_LIBRARY)
    target_compile_definitions(sindre-pack-gui PRIVATE PACK_GUI_HAS_CORE=1)
    target_link_libraries(sindre-pack-gui PRIVATE "${PACK_CORE_LIBRARY}")
endif()

