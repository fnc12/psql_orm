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

TEST_CASE("query expressions: LIKE, ILIKE, regular expressions, IS DISTINCT FROM, concatenation") {
    parameters values;
    REQUIRE(serialize(c(&User::name).like("a%"), values) == "\"users\".\"name\" LIKE $1");
    REQUIRE(serialize(not_like(&User::name, "b%"), values) == "\"users\".\"name\" NOT LIKE $2");
    REQUIRE(serialize(lower(c(&User::name)).ilike(c(&User::nick)) && c(&User::name).not_ilike("%x"), values) ==
            "(lower(\"users\".\"name\") ILIKE \"users\".\"nick\") AND (\"users\".\"name\" NOT ILIKE $3)");
    REQUIRE(serialize(regex_match(&User::name, "^a") || c(&User::name).iregex_match("B$"), values) ==
            "(\"users\".\"name\" ~ $4) OR (\"users\".\"name\" ~* $5)");
    REQUIRE(serialize(is_distinct_from(&User::nick, &User::name), values) ==
            "\"users\".\"nick\" IS DISTINCT FROM \"users\".\"name\"");
    REQUIRE(serialize(c(&User::nick).is_not_distinct_from(std::optional<std::string>()), values) ==
            "\"users\".\"nick\" IS NOT DISTINCT FROM $6");
    REQUIRE(serialize(conc(&User::name, "!") == "ann!", values) == "(\"users\".\"name\" || $7) = $8");
    REQUIRE(serialize(c(&User::nick).is_null() || (c(&User::id) + 1).is_not_null(), values) ==
            "(\"users\".\"nick\" IS NULL) OR ((\"users\".\"id\" + $9) IS NOT NULL)");
    REQUIRE(values.size() == 9);
    REQUIRE(values.oids() == std::vector<Oid>{25, 25, 25, 25, 25, 25, 25, 25, 23});
    REQUIRE(values.value(0) == "a%");
    REQUIRE(values.value(4) == "B$");
    REQUIRE(values.is_null(5));
    REQUIRE(values.value(7) == "ann!");
}

TEST_CASE("query expressions: IN over a list, one parameter per element; over operands as written") {
    parameters values;
    REQUIRE(serialize(in(&User::id, std::vector<int64_t>{3, 5}), values) == "\"users\".\"id\" IN ($1, $2)");
    REQUIRE(serialize(c(&User::name).not_in({"ann", "bob"}), values) == "\"users\".\"name\" NOT IN ($3, $4)");
    REQUIRE(serialize(c(&Visit::count).in(1, c(&Visit::userId) * 2), values) ==
            "\"visit \"\"log\"\"\".\"count\" IN ($5, \"visit \"\"log\"\"\".\"user_id\" * $6)");
    REQUIRE(serialize(not_in(&User::name, std::string("x")) && in(&User::id, {int64_t(7)}), values) ==
            "(\"users\".\"name\" NOT IN ($7)) AND (\"users\".\"id\" IN ($8))");
    REQUIRE(values.size() == 8);
    REQUIRE(values.oids() == std::vector<Oid>{20, 20, 25, 25, 23, 23, 25, 20});
    REQUIRE(values.value(1) == binary("\0\0\0\0\0\0\0\5"));
    REQUIRE(values.value(3) == "bob");
}

TEST_CASE("query expressions: an empty list is FALSE for IN and TRUE for NOT IN, the operand not sent") {
    parameters values;
    REQUIRE(serialize(in(c(&User::id) + 1, std::vector<int64_t>{}), values) == "FALSE");
    REQUIRE(serialize(c(&User::name).not_in(std::vector<std::string>{}) || c(&User::id) == 2, values) ==
            "TRUE OR (\"users\".\"id\" = $1)");
    REQUIRE(values.size() == 1);
}

TEST_CASE("query expressions: BETWEEN and NOT BETWEEN") {
    parameters values;
    REQUIRE(serialize(between(&User::id, 1, 10), values) == "\"users\".\"id\" BETWEEN $1 AND $2");
    REQUIRE(serialize(!(c(&Visit::count) - 1).not_between(c(&Visit::userId), 5), values) ==
            "NOT ((\"visit \"\"log\"\"\".\"count\" - $3) NOT BETWEEN \"visit \"\"log\"\"\".\"user_id\" AND $4)");
    REQUIRE(serialize(length(c(&User::name)).between(2, 3) && c(&User::id) > 0, values) ==
            "(length(\"users\".\"name\") BETWEEN $5 AND $6) AND (\"users\".\"id\" > $7)");
    REQUIRE(values.size() == 7);
    REQUIRE(values.oids() == std::vector<Oid>{23, 23, 23, 23, 23, 23, 23});
}
