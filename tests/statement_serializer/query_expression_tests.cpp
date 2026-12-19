#include <catch2/catch_all.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <tuple>

#include "psql_orm.hpp"
#include "statement_serializer/query_expression.hpp"
#include "../tests_common.hpp"

using namespace psql_orm;
using psql_orm::internal::parameters;
using psql_orm::internal::serialize_query_expression;
using psql_orm::internal::serialize_set;

namespace {
    struct User {
        int64_t id = 0;
        std::string name;
        std::optional<std::string> nick;
    };
    
    struct Visit {
        int64_t userId = 0;
        int32_t count = 0;
    };
    
    const auto tables = std::make_tuple(make_table<User>("users",
                                                         make_column("id", &User::id, primary_key()),
                                                         make_column("name", &User::name),
                                                         make_column("nick", &User::nick)),
                                        make_table<Visit>("visit \"log\"",
                                                          make_column("user_id", &Visit::userId),
                                                          make_column("count", &Visit::count)));
    
    template<class E>
    std::string serialize(const E &expression, parameters &values) {
        return serialize_query_expression(tables, expression, values, false);
    }
}

TEST_CASE("query expressions: constants are parameters, never literals (D7)") {
    parameters values;
    REQUIRE(serialize(c(&User::name) == "it's", values) == "\"users\".\"name\" = $1");
    REQUIRE(serialize(c(&Visit::count) + 1 > -c(&Visit::userId), values) ==
            "(\"visit \"\"log\"\"\".\"count\" + $2) > (-\"visit \"\"log\"\"\".\"user_id\")");
    REQUIRE(serialize(!(c(&User::id) <= int64_t(3)) || is_not_null(&User::nick), values) ==
            "(NOT (\"users\".\"id\" <= $3)) OR (\"users\".\"nick\" IS NOT NULL)");
    REQUIRE(serialize(lower(excluded(&User::name)) != upper(std::string("x")), values) ==
            "lower(excluded.\"name\") <> upper($4)");
    REQUIRE(serialize(now(), values) == "now()");
    REQUIRE(values.size() == 4);
    REQUIRE(values.oids() == std::vector<Oid>{25, 23, 20, 25});
    REQUIRE(values.value(0) == "it's");
    REQUIRE(values.value(1) == binary("\0\0\0\1"));
    REQUIRE(values.value(2) == binary("\0\0\0\0\0\0\0\3"));
    REQUIRE(values.value(3) == "x");
}

TEST_CASE("set(...): the column unqualified, the value an expression; numbering goes on from the values before") {
    const auto &users = std::get<0>(tables);
    parameters values;
    values.add(std::string("taken by the row"));
    REQUIRE(serialize_set(tables,
                          users,
                          set(c(&User::name) = c(&User::name),
                              c(&User::nick) = std::optional<std::string>(),
                              c(&User::id) = c(&User::id) * 2),
                          values) == "\"name\" = \"users\".\"name\", \"nick\" = $2, \"id\" = \"users\".\"id\" * $3");
    REQUIRE(values.size() == 3);
    REQUIRE(values.is_null(1));
}

TEST_CASE("query expressions: a member of a class without a table is column_not_found") {
    struct Other {
        int id = 0;
    };
    parameters values;
    REQUIRE_THROWS_MATCHES(serialize(c(&Other::id) == 1, values),
                           std::system_error,
                           Catch::Matchers::Predicate<std::system_error>([](const std::system_error &error) {
                               return error.code() == orm_error_code::column_not_found;
                           }));
}

TEST_CASE("query expressions: parameters are numbered from left to right on both sides of an operator") {
    parameters values;
    REQUIRE(serialize(c(&User::name) == "a" && c(&User::id) > int64_t(1), values) ==
            "(\"users\".\"name\" = $1) AND (\"users\".\"id\" > $2)");
    REQUIRE(serialize((c(&Visit::count) + 3) * (c(&Visit::count) - 4), values) ==
            "(\"visit \"\"log\"\"\".\"count\" + $3) * (\"visit \"\"log\"\"\".\"count\" - $4)");
    REQUIRE(values.oids() == std::vector<Oid>{25, 20, 23, 23});
    REQUIRE(values.value(0) == "a");
    REQUIRE(values.value(2) == binary("\0\0\0\3"));
    REQUIRE(values.value(3) == binary("\0\0\0\4"));
}
