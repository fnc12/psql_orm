#include <catch2/catch_all.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <tuple>
#include <type_traits>
#include <vector>

#include "prepared/bound_values.hpp"
#include "query_fixtures.hpp"

using namespace psql_orm;
using namespace query_fixtures;
using psql_orm::internal::bound_values_of;
using psql_orm::internal::expression_type_t;
using psql_orm::internal::parameters;
using psql_orm::internal::query_row;
using psql_orm::internal::select_statement;

TEST_CASE("window functions: OVER (PARTITION BY ... ORDER BY ...)") {
    parameters values;
    const select_statement statement = serialize(
        values,
        columns(&User::email, row_number().over(order_by(&User::visits).desc(), partition_by(&User::departmentId))));
    REQUIRE(statement.sql == "SELECT \"users\".\"email\", row_number() OVER (PARTITION BY \"users\".\"department_id\" "
                             "ORDER BY \"users\".\"visits\" DESC) FROM \"users\"");
    REQUIRE(statement.names ==
            std::vector<std::string>{"email",
                                     "row_number() OVER (PARTITION BY \"users\".\"department_id\" ORDER BY "
                                     "\"users\".\"visits\" DESC)"});

    parameters empty;
    REQUIRE(serialize(empty, columns(&User::id, count().over())).sql ==
            "SELECT \"users\".\"id\", count(*) OVER () FROM \"users\"");
}

TEST_CASE("window functions: the parameters of the arguments and the frame numbered in the order of the text") {
    parameters values;
    const select_statement statement =
        serialize(values,
                  columns(sum(&User::visits).over(rows(preceding(2), current_row()), order_by(&User::id)),
                          lag(&User::visits, 1, 0).over(order_by(&User::id)),
                          ntile(4).over(order_by(&User::visits))),
                  where(c(&User::id) > 5));
    REQUIRE(statement.sql == "SELECT sum(\"users\".\"visits\") OVER (ORDER BY \"users\".\"id\" ROWS BETWEEN $1 "
                             "PRECEDING AND CURRENT ROW), lag(\"users\".\"visits\", $2, $3) OVER (ORDER BY "
                             "\"users\".\"id\"), ntile($4) OVER (ORDER BY \"users\".\"visits\") FROM \"users\" WHERE "
                             "\"users\".\"id\" > $5");
    REQUIRE(values.oids() == std::vector<Oid>{23, 23, 23, 23, 23});

    auto prepared = select(columns(sum(&User::visits).over(rows(preceding(2), current_row()), order_by(&User::id)),
                                   lag(&User::visits, 1, 0).over(order_by(&User::id))),
                           where(c(&User::id) > 5));
    REQUIRE(bound_values_of(prepared) == std::make_tuple(2, 1, 0, 5));
}

TEST_CASE("window functions: RANGE and GROUPS, the bounds, EXCLUDE") {
    parameters values;
    const select_statement statement =
        serialize(values,
                  columns(first_value(&User::name).over(
                              order_by(&User::visits),
                              range(unbounded_preceding(), following(int32_t(2))).exclude_ties()),
                          last_value(&User::email).over(
                              order_by(&User::visits),
                              groups(current_row(), unbounded_following()).exclude_current_row()),
                          nth_value(&User::id, 2).over(order_by(&User::visits),
                                                       rows(preceding(1), following(1)).exclude_group()),
                          lead(&User::id).over(order_by(&User::visits),
                                               rows(unbounded_preceding(), unbounded_following())
                                                   .exclude_ties()
                                                   .exclude_no_others())));
    REQUIRE(statement.sql ==
            "SELECT first_value(\"users\".\"name\") OVER (ORDER BY \"users\".\"visits\" RANGE BETWEEN UNBOUNDED "
            "PRECEDING AND $1 FOLLOWING EXCLUDE TIES), last_value(\"users\".\"email\") OVER (ORDER BY "
            "\"users\".\"visits\" GROUPS BETWEEN CURRENT ROW AND UNBOUNDED FOLLOWING EXCLUDE CURRENT ROW), "
            "nth_value(\"users\".\"id\", $2) OVER (ORDER BY \"users\".\"visits\" ROWS BETWEEN $3 PRECEDING AND $4 "
            "FOLLOWING EXCLUDE GROUP), lead(\"users\".\"id\") OVER (ORDER BY \"users\".\"visits\" ROWS BETWEEN "
            "UNBOUNDED PRECEDING AND UNBOUNDED FOLLOWING) FROM \"users\"");
}

TEST_CASE("window functions: WINDOW of the select and OVER \"w\", after HAVING and before ORDER BY") {
    parameters values;
    const select_statement statement =
        serialize(values,
                  columns(rank().over(window_ref("w")),
                          dense_rank().over(window_ref("w")),
                          percent_rank().over(window_ref("w")),
                          cume_dist().over(window_ref("w"))),
                  order_by(&User::id),
                  window("w", order_by(c(&User::visits) * 2).desc(), partition_by(&User::departmentId)),
                  where(c(&User::id) > 1));
    REQUIRE(statement.sql == "SELECT rank() OVER \"w\", dense_rank() OVER \"w\", percent_rank() OVER \"w\", "
                             "cume_dist() OVER \"w\" FROM \"users\" WHERE \"users\".\"id\" > $1 WINDOW \"w\" AS "
                             "(PARTITION BY \"users\".\"department_id\" ORDER BY \"users\".\"visits\" * $2 DESC) ORDER "
                             "BY \"users\".\"id\"");
    REQUIRE(values.oids() == std::vector<Oid>{23, 23});

    auto prepared = select(columns(rank().over(window_ref("w")), ntile(3).over(window_ref("w"))),
                           order_by(c(&User::id) + 4),
                           window("w", order_by(c(&User::visits) * 2)),
                           where(c(&User::id) > 1));
    REQUIRE(bound_values_of(prepared) == std::make_tuple(3, 1, 2, 4));
}

TEST_CASE("window functions: an aggregate with FILTER over a window") {
    parameters values;
    const select_statement statement =
        serialize(values,
                  columns(&User::id,
                          count().filter(where(c(&User::visits) > 0)).over(partition_by(&User::departmentId))));
    REQUIRE(statement.sql == "SELECT \"users\".\"id\", count(*) FILTER (WHERE \"users\".\"visits\" > $1) OVER "
                             "(PARTITION BY \"users\".\"department_id\") FROM \"users\"");
}

TEST_CASE("window functions: the C++ types, as the server gives them") {
    STATIC_REQUIRE(std::is_same<expression_type_t<decltype(row_number().over())>, int64_t>::value);
    STATIC_REQUIRE(std::is_same<expression_type_t<decltype(rank().over())>, int64_t>::value);
    STATIC_REQUIRE(std::is_same<expression_type_t<decltype(dense_rank().over())>, int64_t>::value);
    STATIC_REQUIRE(std::is_same<expression_type_t<decltype(percent_rank().over())>, double>::value);
    STATIC_REQUIRE(std::is_same<expression_type_t<decltype(cume_dist().over())>, double>::value);
    STATIC_REQUIRE(std::is_same<expression_type_t<decltype(ntile(2).over())>, int32_t>::value);
    STATIC_REQUIRE(
        std::is_same<expression_type_t<decltype(lag(&User::visits).over())>, std::optional<int32_t>>::value);
    STATIC_REQUIRE(std::is_same<expression_type_t<decltype(lead(&User::name, 2, std::string("-")).over())>,
                                std::optional<std::string>>::value);
    STATIC_REQUIRE(
        std::is_same<expression_type_t<decltype(first_value(&User::email).over())>, std::optional<std::string>>::value);
    STATIC_REQUIRE(
        std::is_same<expression_type_t<decltype(last_value(&User::id).over())>, std::optional<int64_t>>::value);
    STATIC_REQUIRE(
        std::is_same<expression_type_t<decltype(nth_value(&User::id, 2).over())>, std::optional<int64_t>>::value);
    STATIC_REQUIRE(std::is_same<expression_type_t<decltype(count().over())>, int64_t>::value);
    STATIC_REQUIRE(
        std::is_same<expression_type_t<decltype(sum(&User::visits).over())>, std::optional<int64_t>>::value);
}
