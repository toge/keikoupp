cmake_minimum_required(VERSION 3.25)

set(KEIKOUPP_VERSION "0.1.0")
project(keikoupp VERSION ${KEIKOUPP_VERSION} LANGUAGES CXX)

option(KEIKOUPP_BUILD_TESTS "Enable tests" ${PROJECT_IS_TOP_LEVEL})
option(KEIKOUPP_INSTALL "Install keikoupp" ${PROJECT_IS_TOP_LEVEL})

if(PROJECT_IS_TOP_LEVEL)
    # wasip1/wasip2 では例外を無効化 (wasi-sdk は例外ランタイムを提供しない)
    if(CMAKE_SYSTEM_NAME STREQUAL "WASI")
        add_compile_options(-fno-exceptions)
    endif()

    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        add_compile_options(-Wall -Wextra -pedantic)
        add_compile_options($<$<CONFIG:Debug>:-g3>)
    endif()

    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
endif()

include(GNUInstallDirs)

add_library(keikoupp INTERFACE)
add_library(keikoupp::keikoupp ALIAS keikoupp)
target_compile_features(keikoupp INTERFACE cxx_std_23)

target_include_directories(keikoupp
    INTERFACE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

if(KEIKOUPP_INSTALL)
    install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
    install(FILES LICENSE README.md DESTINATION ${CMAKE_INSTALL_DATADIR}/keikoupp)
    install(TARGETS keikoupp EXPORT keikouppTargets)
    install(EXPORT keikouppTargets
        NAMESPACE keikoupp::
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/keikoupp
    )
    include(CMakePackageConfigHelpers)
    write_basic_package_version_file(
        ${CMAKE_CURRENT_BINARY_DIR}/keikouppConfigVersion.cmake
        VERSION ${KEIKOUPP_VERSION}
        COMPATIBILITY SameMajorVersion
    )
    configure_package_config_file(
        ${CMAKE_CURRENT_SOURCE_DIR}/cmake/keikouppConfig.cmake.in
        ${CMAKE_CURRENT_BINARY_DIR}/keikouppConfig.cmake
        INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/keikoupp
    )
    install(FILES
        ${CMAKE_CURRENT_BINARY_DIR}/keikouppConfig.cmake
        ${CMAKE_CURRENT_BINARY_DIR}/keikouppConfigVersion.cmake
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/keikoupp
    )
endif()

if(KEIKOUPP_BUILD_TESTS)
    enable_testing()
    add_subdirectory(test)
    add_subdirectory(example)
endif()
