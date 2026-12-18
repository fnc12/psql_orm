find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
    add_test(NAME amalgamation_up_to_date
        COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/scripts/amalgamate.py --check)
endif()

if(PSQL_ORM_BUILD_HEADER_CHECK)
    add_executable(psql_orm_header_check header_check/main.cpp)
    target_link_libraries(psql_orm_header_check PRIVATE psql_orm::psql_orm)
    add_test(NAME header_check COMMAND psql_orm_header_check)
endif()

if(PSQL_ORM_BUILD_TESTS)
    # 3.16 or newer: the comparison operators of older releases are hidden friends, and Visual Studio 2019 16.8
    # in C++20 recurses into is_eq_comparable on their reversed candidates. An older installed Catch2 is not taken.
    find_package(Catch2 3.16 QUIET)
    if(NOT Catch2_FOUND)
        include(FetchContent)
        FetchContent_Declare(Catch2
            GIT_REPOSITORY https://github.com/catchorg/Catch2.git
            GIT_TAG v3.16.1
            GIT_SHALLOW ON)
        FetchContent_MakeAvailable(Catch2)
    endif()

    add_executable(psql_orm_tests
        connection_tests/connection_integration.cpp
        connection_tests/connection_mock.cpp
        errors/orm_error_code_tests.cpp
        errors/pg_error_tests.cpp
        errors/sqlstate_tests.cpp
        executor_tests/executor_mock.cpp
        framework/ignored.cpp
        mocks/LibpqFake.cpp
        mocks/LibpqProxy.cpp
        schema/table_tests.cpp
        statement_serializer/quote_identifier_tests.cpp
        storage_tests/begin_end.cpp
        storage_tests/composite_key.cpp
        storage_tests/crud.cpp
        storage_tests/non_crud.cpp
        storage_tests/result_types_mock.cpp
        storage_tests/types_integration.cpp
        table_traits_tests.cpp
        tests_common.cpp
        tuple_helper_tests.cpp
        types/primary_key_value_tests.cpp
        types/type_traits_tests.cpp)
    target_include_directories(psql_orm_tests PRIVATE mocks)
    target_link_libraries(psql_orm_tests PRIVATE psql_orm::dev Catch2::Catch2WithMain)

    # Unit tests need nothing but the compiler; integration tests need a PostgreSQL server, see README.md.
    add_test(NAME unit COMMAND psql_orm_tests "~[integration]")
    add_test(NAME integration COMMAND psql_orm_tests "[integration]")
    set_tests_properties(integration PROPERTIES LABELS integration)
endif()
