cmake_minimum_required(VERSION 3.16)

project(psql_orm
    VERSION 0.0.1
    DESCRIPTION "C++ ORM for PostgreSQL in the style of sqlite_orm"
    HOMEPAGE_URL "https://psqlorm.org"
    LANGUAGES CXX)

if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
    set(PSQL_ORM_IS_TOP_LEVEL ON)
else()
    set(PSQL_ORM_IS_TOP_LEVEL OFF)
endif()

option(PSQL_ORM_BUILD_TESTS "Build the Catch2 tests" ${PSQL_ORM_IS_TOP_LEVEL})
option(PSQL_ORM_BUILD_HEADER_CHECK "Build a program that compiles the amalgamated header without Catch2"
    ${PSQL_ORM_IS_TOP_LEVEL})
option(PSQL_ORM_INSTALL "Generate the install target" ${PSQL_ORM_IS_TOP_LEVEL})

include(GNUInstallDirs)

list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")
include(PsqlOrmFindLibpq)
psql_orm_find_libpq()

add_library(psql_orm INTERFACE)
add_library(psql_orm::psql_orm ALIAS psql_orm)
target_include_directories(psql_orm INTERFACE
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_compile_features(psql_orm INTERFACE cxx_std_17)
target_link_libraries(psql_orm INTERFACE PostgreSQL::PostgreSQL)

# The split headers under dev/, for the tests and for work on the library itself.
add_library(psql_orm_dev INTERFACE)
add_library(psql_orm::dev ALIAS psql_orm_dev)
target_include_directories(psql_orm_dev INTERFACE ${PROJECT_SOURCE_DIR}/dev)
target_compile_features(psql_orm_dev INTERFACE cxx_std_17)
target_link_libraries(psql_orm_dev INTERFACE PostgreSQL::PostgreSQL)

if(PSQL_ORM_BUILD_TESTS OR PSQL_ORM_BUILD_HEADER_CHECK)
    enable_testing()
    add_subdirectory(tests)
endif()

if(PSQL_ORM_INSTALL)
    include(CMakePackageConfigHelpers)
    install(TARGETS psql_orm EXPORT psql_ormTargets)
    install(FILES include/psql_orm/psql_orm.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/psql_orm)
    install(EXPORT psql_ormTargets
        NAMESPACE psql_orm::
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/psql_orm)
    configure_package_config_file(cmake/psql_ormConfig.cmake.in
        ${PROJECT_BINARY_DIR}/psql_ormConfig.cmake
        INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/psql_orm)
    write_basic_package_version_file(${PROJECT_BINARY_DIR}/psql_ormConfigVersion.cmake
        COMPATIBILITY SameMinorVersion
        ARCH_INDEPENDENT)
    install(FILES
        ${PROJECT_BINARY_DIR}/psql_ormConfig.cmake
        ${PROJECT_BINARY_DIR}/psql_ormConfigVersion.cmake
        cmake/PsqlOrmFindLibpq.cmake
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/psql_orm)
endif()
