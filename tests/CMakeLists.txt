find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
    add_test(NAME amalgamation_up_to_date
        COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/scripts/amalgamate.py --check)
    # the script of docs/api-map.md and the names of the map; the files of sqlite_orm are checked by CI
    add_test(NAME api_map
        COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/scripts/test_check_api_map.py)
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
        schema/create_table_tests.cpp
        schema/table_tests.cpp
        statement_serializer/compound_tests.cpp
        statement_serializer/conditions_tests.cpp
        statement_serializer/cte_tests.cpp
        statement_serializer/distinct_tests.cpp
        statement_serializer/locking_tests.cpp
        statement_serializer/query_expression_tests.cpp
        statement_serializer/quote_identifier_tests.cpp
        statement_serializer/select_tests.cpp
        statement_serializer/sql_literal_tests.cpp
        statement_serializer/subquery_tests.cpp
        statement_serializer/window_tests.cpp
        storage_tests/begin_commit.cpp
        storage_tests/composite_key.cpp
        storage_tests/conditions_integration.cpp
        storage_tests/conditions_mock.cpp
        storage_tests/crud.cpp
        storage_tests/iterate_integration.cpp
        storage_tests/iterate_mock.cpp
        storage_tests/non_crud.cpp
        storage_tests/prepared_integration.cpp
        storage_tests/prepared_mock.cpp
        storage_tests/queries_integration.cpp
        storage_tests/queries_mock.cpp
        storage_tests/result_types_mock.cpp
        storage_tests/schema_integration.cpp
        storage_tests/schema_mock.cpp
        storage_tests/select_integration.cpp
        storage_tests/select_mock.cpp
        storage_tests/sync_schema_integration.cpp
        storage_tests/sync_schema_mock.cpp
        storage_tests/transactions_integration.cpp
        storage_tests/transactions_mock.cpp
        storage_tests/types_integration.cpp
        storage_tests/writes_integration.cpp
        storage_tests/writes_mock.cpp
        sync_schema/declare_table_tests.cpp
        sync_schema/table_plan_tests.cpp
        table_traits_tests.cpp
        tests_common.cpp
        tuple_helper_tests.cpp
        types/date_time_tests.cpp
        types/numeric_tests.cpp
        types/primary_key_value_tests.cpp
        types/type_traits_tests.cpp
        types/uuid_tests.cpp)
    target_include_directories(psql_orm_tests PRIVATE mocks)
    target_link_libraries(psql_orm_tests PRIVATE psql_orm::dev Catch2::Catch2WithMain)

    # Unit tests need nothing but the compiler; integration tests need a PostgreSQL server, see README.md.
    add_test(NAME unit COMMAND psql_orm_tests "~[integration]")
    add_test(NAME integration COMMAND psql_orm_tests "[integration]")
    set_tests_properties(integration PROPERTIES LABELS integration)

    # Each must fail to compile with the message of its static_assert; built only by its test.
    function(psql_orm_compile_fail NAME MESSAGE)
        add_executable(psql_orm_compile_fail_${NAME} EXCLUDE_FROM_ALL compile_fail/${NAME}.cpp)
        target_link_libraries(psql_orm_compile_fail_${NAME} PRIVATE psql_orm::dev)
        add_test(NAME compile_fail_${NAME}
            COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target psql_orm_compile_fail_${NAME}
                --config $<CONFIG>)
        set_tests_properties(compile_fail_${NAME} PROPERTIES PASS_REGULAR_EXPRESSION "${MESSAGE}")
    endfunction()
    psql_orm_compile_fail(fractional_id "a fractional id for an integral primary key column")
    psql_orm_compile_fail(identity_text "needs a non-nullable integer column: smallint, integer or bigint")
    psql_orm_compile_fail(two_primary_keys "on columns or with primary_key.* on the table, not both")
    psql_orm_compile_fail(generated_not_stored "make_column takes primary_key")
    psql_orm_compile_fail(constant_without_literal "type_traits<T>::to_literal is needed")
    psql_orm_compile_fail(do_update_without_target "ON CONFLICT DO UPDATE needs a target")
    psql_orm_compile_fail(upsert_without_action "upsert needs on_conflict.*do_nothing.*or on_conflict.*do_update")
    psql_orm_compile_fail(returning_other_table "returning.*names columns of the written table")
    psql_orm_compile_fail(remove_all_with_limit "DELETE of PostgreSQL has no ORDER BY, LIMIT, OFFSET or row lock")
    psql_orm_compile_fail(update_all_with_order_by "UPDATE of PostgreSQL has no ORDER BY, LIMIT, OFFSET or row lock")
    psql_orm_compile_fail(two_wheres "one where.*: join the conditions with && or")
    psql_orm_compile_fail(limit_and_offset "one offset.*: alone or in limit.count, offset.n.., not both")
    psql_orm_compile_fail(get_all_not_a_condition "a condition is expected: where")
    psql_orm_compile_fail(avg_of_uuid "avg.*takes smallint, integer, bigint, numeric, real or double precision")
    psql_orm_compile_fail(sum_of_text "sum.*takes smallint, integer, bigint, numeric, real or double precision")
    psql_orm_compile_fail(select_expression_without_cast "the type of this expression is not known: select it as cast")
    psql_orm_compile_fail(join_without_constraint "a join takes on.*or using_")
    psql_orm_compile_fail(select_not_a_clause "a clause of select is expected: from<T>.*, a join")
    psql_orm_compile_fail(two_group_bys "one group_by.*: it takes several expressions")
    psql_orm_compile_fail(transaction_without_bool "the function of a transaction returns bool: true commits")
    psql_orm_compile_fail(two_isolations "one isolation::.*, one access::.*and one deferrable.* at most")
    psql_orm_compile_fail(get_beyond_values "get<N>.statement.: N must be less than the number of values of the statement")
    psql_orm_compile_fail(prepared_remove_all_with_limit "remove_all takes where.*: DELETE of PostgreSQL has no ORDER BY")
    psql_orm_compile_fail(compound_of_other_types "the queries of a compound select select the same C.. types")
    psql_orm_compile_fail(distinct_and_distinct_on "distinct.*or distinct_on.*, not both")
    psql_orm_compile_fail(remove_all_with_lock "DELETE of PostgreSQL has no ORDER BY, LIMIT, OFFSET or row lock")
    psql_orm_compile_fail(window_with_two_partitions "one partition_by.*: it takes several expressions")
endif()
