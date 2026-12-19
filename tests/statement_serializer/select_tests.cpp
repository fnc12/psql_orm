#include <catch2/catch_all.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <system_error>
#include <tuple>
#include <vector>

#include "psql_orm.hpp"
#include "statement_serializer/select.hpp"
#include "../tests_common.hpp"

using namespace psql_orm;
using psql_orm::internal::make_selected;
using psql_orm::internal::parameters;
using psql_orm::internal::select_statement;
using psql_orm::internal::serialize_query_expression;
using psql_orm::internal::serialize_select;

namespace {
    struct User {
        int64_t id = 0;
        std::string email;
        std::optional<std::string> name;
        int32_t visits = 0;
        int64_t departmentId = 0;
    };

    struct Department {
        int64_t id = 0;
        std::string name;
        double budget = 0;
    };

    struct Team {
        int64_t id = 0;
        std::string name;
    };

    const auto tables = std::make_tuple(make_table<User>("users",
                                                         make_column("id", &User::id, primary_key()),
                                                         make_column("email", &User::email),
                                                         make_column("name", &User::name),
                                                         make_column("visits", &User::visits),
                                                         make_column("department_id", &User::departmentId)),
                                        make_table<Department>("departments",
                                                               make_column("id", &Department::id, primary_key()),
                                                               make_column("name", &Department::name),
                                                               make_column("budget", &Department::budget)),
                                        make_table<Team>("teams",
                                                         make_column("id", &Team::id, primary_key()),
                                                         make_column("name", &Team::name)));

    template<class S, class ...Args>
    select_statement serialize(parameters &values, S selected, const Args &...args) {
        return serialize_select(tables, make_selected(std::move(selected)), std::forward_as_tuple(args...), values);
    }
}

TEST_CASE("select: the selected expressions, FROM of their tables") {
    parameters values;
    SECTION("one column") {
        const select_statement statement = serialize(values, &User::email);
        REQUIRE(statement.sql == "SELECT \"users\".\"email\" FROM \"users\"");
        REQUIRE(statement.names == std::vector<std::string>{"email"});
    }
    SECTION("columns of two tables without a join: both in FROM, in the order they appear, by CROSS JOIN") {
        const select_statement statement =
            serialize(values, columns(&Department::name, &User::id, c(&User::visits)), where(c(&User::id) > 3));
        REQUIRE(statement.sql == "SELECT \"departments\".\"name\", \"users\".\"id\", \"users\".\"visits\" FROM "
                                 "\"departments\" CROSS JOIN \"users\" WHERE \"users\".\"id\" > $1");
        REQUIRE(statement.names == std::vector<std::string>{"name", "id", "visits"});
        REQUIRE(values.size() == 1);
    }
    SECTION("a table named only in where is in FROM too") {
        const select_statement statement = serialize(values, count(), where(c(&User::visits) == 0));
        REQUIRE(statement.sql == "SELECT count(*) FROM \"users\" WHERE \"users\".\"visits\" = $1");
        REQUIRE(statement.names == std::vector<std::string>{"count(*)"});
    }
    SECTION("from<T>() replaces the tables of the columns") {
        const select_statement statement = serialize(values, count(), from<User, Department>());
        REQUIRE(statement.sql == "SELECT count(*) FROM \"users\" CROSS JOIN \"departments\"");
    }
    SECTION("no table at all: no FROM") {
        const select_statement statement = serialize(values, columns(1, std::string("x")));
        REQUIRE(statement.sql == "SELECT $1, $2");
        REQUIRE(statement.names == std::vector<std::string>{"$1", "$2"});
        REQUIRE(values.oids() == std::vector<Oid>{23, 25});
    }
}

TEST_CASE("select: aggregates, FILTER and CAST") {
    parameters values;
    const select_statement statement =
        serialize(values,
                  columns(count(),
                          count(&User::name),
                          sum(&User::visits),
                          avg(&Department::budget),
                          min(&User::email),
                          max(c(&User::visits)),
                          count().filter(where(c(&User::visits) > 10)),
                          cast<std::optional<double>>(avg(&User::visits)),
                          cast<int64_t>(c(&User::visits) * 2)),
                  from<User>(),
                  inner_join<Department>(on(c(&User::departmentId) == &Department::id)));
    REQUIRE(statement.sql == "SELECT count(*), count(\"users\".\"name\"), sum(\"users\".\"visits\"), "
                             "avg(\"departments\".\"budget\"), min(\"users\".\"email\"), max(\"users\".\"visits\"), "
                             "count(*) FILTER (WHERE \"users\".\"visits\" > $1), "
                             "CAST(avg(\"users\".\"visits\") AS double precision), "
                             "CAST(\"users\".\"visits\" * $2 AS bigint) FROM \"users\" INNER JOIN \"departments\" ON "
                             "\"users\".\"department_id\" = \"departments\".\"id\"");
    REQUIRE(values.size() == 2);
    REQUIRE(values.value(0) == binary("\0\0\0\x0a"));
    REQUIRE(values.value(1) == binary("\0\0\0\2"));

    //  aggregates are expressions: compared, ordered by
    parameters more;
    REQUIRE(serialize_query_expression(tables, sum(&User::visits).filter(where(is_null(&User::name))) >= 3, more,
                                       false) ==
            "sum(\"users\".\"visits\") FILTER (WHERE \"users\".\"name\" IS NULL) >= $1");
}

TEST_CASE("select: every kind of join, ON and USING") {
    parameters values;
    SECTION("the joined tables are not in FROM; the parameters of ON come before those of WHERE") {
        const select_statement statement =
            serialize(values,
                      columns(&User::email, &Department::name),
                      where(c(&Department::name) == "R&D"),
                      left_join<Department>(on(c(&User::departmentId) == &Department::id &&
                                               c(&Department::budget) > 1.5)));
        REQUIRE(statement.sql ==
                "SELECT \"users\".\"email\", \"departments\".\"name\" FROM \"users\" LEFT JOIN \"departments\" ON "
                "(\"users\".\"department_id\" = \"departments\".\"id\") AND (\"departments\".\"budget\" > $1) "
                "WHERE \"departments\".\"name\" = $2");
        REQUIRE(values.oids() == std::vector<Oid>{701, 25});
    }
    SECTION("RIGHT, FULL and CROSS") {
        REQUIRE(serialize(values, &User::id, right_join<Department>(on(c(&User::departmentId) == &Department::id)))
                    .sql == "SELECT \"users\".\"id\" FROM \"users\" RIGHT JOIN \"departments\" ON "
                            "\"users\".\"department_id\" = \"departments\".\"id\"");
        REQUIRE(serialize(values, &User::id, full_join<Department>(on(c(&User::departmentId) == &Department::id)))
                    .sql == "SELECT \"users\".\"id\" FROM \"users\" FULL JOIN \"departments\" ON "
                            "\"users\".\"department_id\" = \"departments\".\"id\"");
        REQUIRE(serialize(values, columns(&User::id, &Department::id), cross_join<Department>()).sql ==
                "SELECT \"users\".\"id\", \"departments\".\"id\" FROM \"users\" CROSS JOIN \"departments\"");
    }
    SECTION("a table named only in ON is in FROM") {
        REQUIRE(serialize(values,
                          &Department::name,
                          inner_join<Department>(on(c(&User::departmentId) == &Department::id)))
                    .sql == "SELECT \"departments\".\"name\" FROM \"users\" INNER JOIN \"departments\" ON "
                            "\"users\".\"department_id\" = \"departments\".\"id\"");
        REQUIRE(serialize(values, count(), left_join<Department>(on(c(&User::departmentId) == &Department::id))).sql ==
                "SELECT count(*) FROM \"users\" LEFT JOIN \"departments\" ON \"users\".\"department_id\" = "
                "\"departments\".\"id\"");
    }
    SECTION("ON refers to the first of two tables of FROM: they are joined by CROSS JOIN, not a comma") {
        REQUIRE(serialize(values,
                          columns(&User::name, &Team::name),
                          inner_join<Department>(on(c(&User::departmentId) == &Department::id)))
                    .sql == "SELECT \"users\".\"name\", \"teams\".\"name\" FROM \"users\" CROSS JOIN \"teams\" "
                            "INNER JOIN \"departments\" ON \"users\".\"department_id\" = \"departments\".\"id\"");
        REQUIRE(serialize(values,
                          &Department::name,
                          inner_join<Department>(on(c(&User::departmentId) == &Department::id)),
                          where(c(&Team::id) == 1))
                    .sql == "SELECT \"departments\".\"name\" FROM \"users\" CROSS JOIN \"teams\" INNER JOIN "
                            "\"departments\" ON \"users\".\"department_id\" = \"departments\".\"id\" WHERE "
                            "\"teams\".\"id\" = $1");
        REQUIRE(serialize(values,
                          count(),
                          from<User, Team>(),
                          inner_join<Department>(on(c(&User::departmentId) == &Department::id)))
                    .sql == "SELECT count(*) FROM \"users\" CROSS JOIN \"teams\" INNER JOIN \"departments\" ON "
                            "\"users\".\"department_id\" = \"departments\".\"id\"");
    }
    SECTION("a join with no table left for FROM throws join_without_from") {
        const auto joinWithoutFrom = [](const std::system_error &error) {
            return error.code() == orm_error_code::join_without_from &&
                   std::string(error.what()) ==
                       "JOIN \"departments\": Join without a table in FROM: name it with from<T>()";
        };
        REQUIRE_THROWS_MATCHES(serialize(values,
                                         &Department::name,
                                         inner_join<Department>(on(c(&Department::budget) > 1.5))),
                               std::system_error,
                               Catch::Matchers::Predicate<std::system_error>(joinWithoutFrom));
        REQUIRE_THROWS_MATCHES(serialize(values, count(), cross_join<Department>()),
                               std::system_error,
                               Catch::Matchers::Predicate<std::system_error>(joinWithoutFrom));
        REQUIRE(serialize(values, count(), from<User>(), cross_join<Department>()).sql ==
                "SELECT count(*) FROM \"users\" CROSS JOIN \"departments\"");
    }
    SECTION("USING: the column names of the joined table") {
        REQUIRE(serialize(values, &User::email, inner_join<Department>(using_(&Department::id, &Department::name)))
                    .sql == "SELECT \"users\".\"email\" FROM \"users\" INNER JOIN \"departments\" USING (\"id\", "
                            "\"name\")");
    }
}

TEST_CASE("select: GROUP BY, HAVING, then ORDER BY, LIMIT and OFFSET, numbered in the order of the text") {
    parameters values;
    const select_statement statement =
        serialize(values,
                  columns(&Department::name, count(&User::id), sum(&User::visits)),
                  limit(5, offset(10)),
                  order_by(count(&User::id)).desc(),
                  group_by(&Department::id, &Department::name).having(count(&User::id) > 1 || sum(&User::visits) < 7),
                  where(c(&User::visits) > 0),
                  inner_join<User>(on(c(&User::departmentId) == &Department::id)));
    REQUIRE(statement.sql ==
            "SELECT \"departments\".\"name\", count(\"users\".\"id\"), sum(\"users\".\"visits\") FROM "
            "\"departments\" INNER JOIN \"users\" ON \"users\".\"department_id\" = \"departments\".\"id\" WHERE "
            "\"users\".\"visits\" > $1 GROUP BY \"departments\".\"id\", \"departments\".\"name\" HAVING "
            "(count(\"users\".\"id\") > $2) OR (sum(\"users\".\"visits\") < $3) ORDER BY count(\"users\".\"id\") "
            "DESC LIMIT $4 OFFSET $5");
    REQUIRE(values.oids() == std::vector<Oid>{23, 23, 23, 20, 20});

    parameters plain;
    REQUIRE(serialize(plain, columns(&User::departmentId, count()), group_by(&User::departmentId)).sql ==
            "SELECT \"users\".\"department_id\", count(*) FROM \"users\" GROUP BY \"users\".\"department_id\"");
}

TEST_CASE("select: the C++ type of a row") {
    using psql_orm::internal::joins_of_t;
    using psql_orm::internal::selected_t;
    using psql_orm::internal::select_row;
    using LeftJoin = decltype(left_join<Department>(on(c(&User::departmentId) == &Department::id)));
    using RightJoin = decltype(right_join<Department>(on(c(&User::departmentId) == &Department::id)));
    using FullJoin = decltype(full_join<Department>(on(c(&User::departmentId) == &Department::id)));
    using InnerJoin = decltype(inner_join<Department>(on(c(&User::departmentId) == &Department::id)));
    using Columns = selected_t<decltype(columns(&User::email, &User::name, &Department::name))>;

    STATIC_REQUIRE(std::is_same<select_row<selected_t<int64_t User::*>, joins_of_t<>>::type, int64_t>::value);
    STATIC_REQUIRE(std::is_same<select_row<selected_t<decltype(columns(&User::id))>, joins_of_t<>>::type,
                                std::tuple<int64_t>>::value);
    STATIC_REQUIRE(std::is_same<select_row<Columns, joins_of_t<InnerJoin>>::type,
                                std::tuple<std::string, std::optional<std::string>, std::string>>::value);
    //  LEFT JOIN: the joined table; RIGHT JOIN: the tables before it; FULL JOIN: both
    STATIC_REQUIRE(std::is_same<select_row<Columns, joins_of_t<LeftJoin>>::type,
                                std::tuple<std::string, std::optional<std::string>, std::optional<std::string>>>::value);
    STATIC_REQUIRE(std::is_same<select_row<Columns, joins_of_t<RightJoin>>::type,
                                std::tuple<std::optional<std::string>, std::optional<std::string>, std::string>>::value);
    STATIC_REQUIRE(
        std::is_same<select_row<Columns, joins_of_t<FullJoin>>::type,
                     std::tuple<std::optional<std::string>, std::optional<std::string>, std::optional<std::string>>>::
            value);
    using Aggregates = selected_t<decltype(columns(count(),
                                                   count(&User::name),
                                                   sum(&User::visits),
                                                   sum(&Department::budget),
                                                   avg(&Department::budget),
                                                   min(&User::name),
                                                   max(&User::id),
                                                   cast<std::optional<double>>(avg(&User::visits)),
                                                   cast<int64_t>(c(&User::visits) * 2),
                                                   std::string("x")))>;
    STATIC_REQUIRE(std::is_same<select_row<Aggregates, joins_of_t<>>::type,
                                std::tuple<int64_t,
                                           int64_t,
                                           std::optional<int64_t>,
                                           std::optional<double>,
                                           std::optional<double>,
                                           std::optional<std::string>,
                                           std::optional<int64_t>,
                                           std::optional<double>,
                                           int64_t,
                                           std::string>>::value);
}
