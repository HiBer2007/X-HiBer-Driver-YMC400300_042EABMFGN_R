# -----------------------------------------------------------------------------
# X-HiBer-Driver-YMC400300_042EABMFGN_R
#
# 4.2" 400x300 黑白红三色电子纸面板驱动（SSD1683），C++17，默认 OBJECT 对象库。
# 依赖：X-HiBer-Driver-SSD1683（控制器）、X-HiBer-Module-TextLib（BitmapSink 接口）、
#       X-HiBer-OS（状态码/延时）。可执行文件需链接 xhiber_ssd1683、xhiber_textlib、
#       xhiber_os，以及 STM32 HAL 生成的 stm32cubemx。
#
# 若上游目标尚未加入，会自动尝试 sibling 路径：
#   ../X-HiBer-Driver-SSD1683, ../X-HiBer-Module-TextLib
# -----------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.20)

project(X-HiBer-Driver-YMC400300_042EABMFGN_R VERSION 0.1.0 LANGUAGES CXX)

set(XH_YMC400300_LIB_TYPE "OBJECT" CACHE STRING "library type: OBJECT or STATIC")
set_property(CACHE XH_YMC400300_LIB_TYPE PROPERTY STRINGS OBJECT STATIC)
option(XH_YMC400300_BUILD_TESTS "Build host unit tests" OFF)
option(XH_YMC400300_ENABLE_PARTIAL "Enable experimental partial-window refresh API (OFF: no fast partial on tested BWR glass)" OFF)
set(XH_SSD1683_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../X-HiBer-Driver-SSD1683" CACHE PATH "SSD1683 driver root")
set(XH_TEXT_LIB_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../X-HiBer-Module-TextLib" CACHE PATH "TextLib root")

if(NOT XH_YMC400300_LIB_TYPE MATCHES "^(OBJECT|STATIC)$")
    message(FATAL_ERROR "X-HiBer-Driver-YMC400300_042EABMFGN_R: XH_YMC400300_LIB_TYPE must be OBJECT or STATIC")
endif()

if(NOT TARGET xhiber_ssd1683)
    if(EXISTS "${XH_SSD1683_ROOT}/CMakeLists.txt")
        add_subdirectory("${XH_SSD1683_ROOT}" "${CMAKE_BINARY_DIR}/xhiber_ssd1683" EXCLUDE_FROM_ALL)
    else()
        message(FATAL_ERROR "X-HiBer-Driver-YMC400300_042EABMFGN_R: target xhiber_ssd1683 not found; add X-HiBer-Driver-SSD1683 first")
    endif()
endif()
if(NOT TARGET xhiber_textlib)
    if(EXISTS "${XH_TEXT_LIB_ROOT}/CMakeLists.txt")
        add_subdirectory("${XH_TEXT_LIB_ROOT}" "${CMAKE_BINARY_DIR}/xhiber_textlib" EXCLUDE_FROM_ALL)
    else()
        message(FATAL_ERROR "X-HiBer-Driver-YMC400300_042EABMFGN_R: target xhiber_textlib not found; add X-HiBer-Module-TextLib first")
    endif()
endif()

add_library(xhiber_ymc400300 ${XH_YMC400300_LIB_TYPE}
    ${CMAKE_CURRENT_SOURCE_DIR}/src/xh_driver_ymc400300_042eabmfgn_r.cpp
)
add_library(XH::ymc400300_042eabmfgn_r ALIAS xhiber_ymc400300)

target_include_directories(xhiber_ymc400300 PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

set_target_properties(xhiber_ymc400300 PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
    POSITION_INDEPENDENT_CODE OFF
)

target_compile_definitions(xhiber_ymc400300 PUBLIC
    XH_YMC400300_VERSION_STRING="${PROJECT_VERSION}"
)
if(XH_YMC400300_ENABLE_PARTIAL)
    target_compile_definitions(xhiber_ymc400300 PUBLIC XH_YMC400300_ENABLE_PARTIAL=1)
endif()

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(xhiber_ymc400300 PRIVATE -Wall -Wextra -Wpedantic)
endif()

target_link_libraries(xhiber_ymc400300 PUBLIC xhiber_ssd1683 xhiber_textlib)
if(TARGET xhiber_os)
    target_link_libraries(xhiber_ymc400300 PUBLIC xhiber_os)
endif()

if(XH_YMC400300_BUILD_TESTS)
    if(CMAKE_CROSSCOMPILING)
        message(WARNING "X-HiBer-Driver-YMC400300_042EABMFGN_R: host tests skipped while cross-compiling")
    else()
        enable_testing()
        add_executable(test_ymc400300 ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_ymc400300.cpp)
        target_link_libraries(test_ymc400300 PRIVATE xhiber_ymc400300)
        set_target_properties(test_ymc400300 PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
            target_compile_options(test_ymc400300 PRIVATE -Wall -Wextra -Wpedantic)
        endif()
        add_test(NAME test_ymc400300 COMMAND test_ymc400300)
    endif()
endif()

message(STATUS "X-HiBer-Driver-YMC400300_042EABMFGN_R: type=${XH_YMC400300_LIB_TYPE}")
