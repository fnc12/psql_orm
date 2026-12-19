#include <catch2/catch_all.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <system_error>
#include <tuple>
#include <type_traits>
#include <variant>
#include <vector>

#include "LibpqFake.hpp"
#include "LibpqProxy.hpp"
#include "psql_orm.hpp"
#include "../tests_common.hpp"

using namespace psql_orm;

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

    auto makeSelectStorage() {
        return make_storage("dbname=app",
                            LibpqFake::make(),
                            make_table<User>("users",
                                             make_column("id", &User::id, primary_key(), identity()),
                                             make_column("email", &User::email, unique()),
                                             make_column("name", &User::name),
                                             make_column("visits", &User::visits, default_value(0)),
                                             make_column("department_id", &User::departmentId)),
                            make_table<Department>("departments",
                                                   make_column("id", &Department::id, primary_key(), identity()),
                                                   make_column("name", &Department::name),
                                                   make_column("budget", &Department::budget)));
    }

    LibpqFake::Reply rows(std::vector<Oid> columnTypes, std::vector<std::vector<std::optional<std::string>>> values) {
        LibpqFake::Reply reply;
        reply.status = PGRES_TUPLES_OK;
        reply.columnTypes = std::move(columnTypes);
        reply.rows = std::move(values);
        return reply;
    }

    LibpqProxy::PQexecParamsCall statement(std::string sql,
                                           std::vector<Oid> types = {},
                                           std::vector<std::optional<std::string>> values = {}) {
        std::vector<int> formats(values.size(), 1);
        return {LibpqFake::connection(), std::move(sql), std::move(types), std::move(values), std::move(formats), 1};
    }

    std::vector<LibpqProxy::Call> sentCalls() {
        std::vector<LibpqProxy::Call> result;
        for (const LibpqProxy::Call &call : LibpqProxy::calls) {
            if (std::holds_alternative<LibpqProxy::PQexecParamsCall>(call) ||
                std::holds_alternative<LibpqProxy::PQexecCall>(call)) {
                result.push_back(call);
            }
        }
        return result;
    }

    std::string int32(char last) {
        return std::string(3, '\0') + last;
    }

    std::string int64(char last) {
        return std::string(7, '\0') + last;
    }
}

TEST_CASE("storage.select: one SELECT, the rows read as the C++ types of the expressions") {
    LibpqFake::reset();
    auto storage = makeSelectStorage();
    storage.open();

    SECTION("one expression: a vector of its values") {
        LibpqProxy::calls.clear();
        LibpqFake::replies.push_back(rows({25}, {{std::string("ann@example.com")}, {std::string("bob@example.com")}}));
        const std::vector<std::string> emails = storage.select(&User::email, where(c(&User::visits) > 3));
        REQUIRE(emails == std::vector<std::string>{"ann@example.com", "bob@example.com"});
        REQUIRE(sentCalls() == std::vector<LibpqProxy::Call>{statement(
                                   "SELECT \"users\".\"email\" FROM \"users\" WHERE \"users\".\"visits\" > $1",
                                   {23},
                                   {int32('\3')})});
        REQUIRE(LibpqFake::liveResults == 0);
    }
    SECTION("columns(...): a tuple per row, even of one; LEFT JOIN makes the joined columns std::optional") {
        LibpqProxy::calls.clear();
        LibpqFake::replies.push_back(rows({20, 25, 20},
                                          {{int64('\1'), std::string("R&D"), int64('\2')},
                                           {int64('\2'), std::nullopt, int64('\0')}}));
        const auto result = storage.select(columns(&User::id, &Department::name, count(&Department::id)),
                                           left_join<Department>(on(c(&User::departmentId) == &Department::id)),
                                           group_by(&User::id, &Department::name));
        static_assert(std::is_same<decltype(result),
                                   const std::vector<std::tuple<int64_t, std::optional<std::string>, int64_t>>>::value,
                      "");
        REQUIRE(result == std::vector<std::tuple<int64_t, std::optional<std::string>, int64_t>>{
                              {1, "R&D", 2}, {2, std::nullopt, 0}});
        REQUIRE(sentCalls() ==
                std::vector<LibpqProxy::Call>{statement(
                    "SELECT \"users\".\"id\", \"departments\".\"name\", count(\"departments\".\"id\") FROM \"users\" "
                    "LEFT JOIN \"departments\" ON \"users\".\"department_id\" = \"departments\".\"id\" GROUP BY "
                    "\"users\".\"id\", \"departments\".\"name\"")});

        LibpqFake::replies.push_back(rows({20}, {{int64('\7')}}));
        STATIC_REQUIRE(std::is_same<decltype(storage.select(columns(&User::id))), std::vector<std::tuple<int64_t>>>::value);
        REQUIRE(storage.select(columns(&User::id)) == std::vector<std::tuple<int64_t>>{{7}});
    }
    SECTION("a result column of another type: type_mismatch names the column, or the expression") {
        LibpqProxy::calls.clear();
        LibpqFake::replies.push_back(rows({20, 20}, {}));
        try {
            storage.select(columns(&User::visits, count()));
            FAIL("no type mismatch");
        } catch (const std::system_error &error) {
            REQUIRE(error.code() == orm_error_code::type_mismatch);
            REQUIRE(std::string(error.what()) == "column \"visits\": type OID 20 received, 23 (integer) expected: Type "
                                                 "of a result column does not match the C++ type");
        }
        LibpqFake::replies.push_back(rows({23}, {}));
        try {
            storage.select(count().filter(where(c(&User::visits) > 1)));
            FAIL("no type mismatch");
        } catch (const std::system_error &error) {
            REQUIRE(std::string(error.what()) ==
                    "column \"count(*) FILTER (WHERE \"users\".\"visits\" > $1)\": type OID 23 received, 20 (bigint) "
                    "expected: Type of a result column does not match the C++ type");
        }
        REQUIRE(LibpqFake::liveResults == 0);
    }
}

TEST_CASE("storage.count, sum, avg, min, max: one aggregate of a table") {
    LibpqFake::reset();
    auto storage = makeSelectStorage();
    storage.open();
    LibpqProxy::calls.clear();

    LibpqFake::replies.push_back(rows({20}, {{int64('\5')}}));
    REQUIRE(storage.count<User>(where(c(&User::visits) > 0)) == 5);
    LibpqFake::replies.push_back(rows({20}, {{int64('\3')}}));
    REQUIRE(storage.count(&User::name) == 3);
    LibpqFake::replies.push_back(rows({20}, {{int64('\x1b')}}));
    STATIC_REQUIRE(std::is_same<decltype(storage.sum(&User::visits)), std::optional<int64_t>>::value);
    REQUIRE(storage.sum(&User::visits) == std::optional<int64_t>(27));
    LibpqFake::replies.push_back(rows({20}, {{std::nullopt}}));
    STATIC_REQUIRE(std::is_same<decltype(storage.sum(&User::id)), std::optional<int64_t>>::value);
    REQUIRE(storage.sum(&User::id, where(c(&User::id) < 0)) == std::nullopt);
    LibpqFake::replies.push_back(rows({701}, {{std::nullopt}}));
    STATIC_REQUIRE(std::is_same<decltype(storage.sum(&Department::budget)), std::optional<double>>::value);
    REQUIRE(storage.sum(&Department::budget) == std::nullopt);
    LibpqFake::replies.push_back(rows({701}, {{std::nullopt}}));
    REQUIRE(storage.avg(&User::visits) == std::nullopt);
    LibpqFake::replies.push_back(rows({701}, {{std::nullopt}}));
    REQUIRE(storage.avg(&Department::budget) == std::nullopt);
    LibpqFake::replies.push_back(rows({25}, {{std::string("Ann")}}));
    STATIC_REQUIRE(std::is_same<decltype(storage.min(&User::name)), std::optional<std::string>>::value);
    REQUIRE(storage.min(&User::name) == std::optional<std::string>("Ann"));
    LibpqFake::replies.push_back(rows({23}, {{int32('\x0a')}}));
    STATIC_REQUIRE(std::is_same<decltype(storage.max(&User::visits)), std::optional<int32_t>>::value);
    REQUIRE(storage.max(&User::visits, where(c(&User::id) != 2)) == std::optional<int32_t>(10));

    REQUIRE(sentCalls() ==
            std::vector<LibpqProxy::Call>{
                statement("SELECT count(*) FROM \"users\" WHERE \"users\".\"visits\" > $1", {23}, {int32('\0')}),
                statement("SELECT count(\"users\".\"name\") FROM \"users\""),
                statement("SELECT sum(\"users\".\"visits\") FROM \"users\""),
                statement("SELECT CAST(sum(\"users\".\"id\") AS bigint) FROM \"users\" WHERE \"users\".\"id\" < $1",
                          {23},
                          {int32('\0')}),
                statement("SELECT sum(\"departments\".\"budget\") FROM \"departments\""),
                statement("SELECT CAST(avg(\"users\".\"visits\") AS double precision) FROM \"users\""),
                statement("SELECT avg(\"departments\".\"budget\") FROM \"departments\""),
                statement("SELECT min(\"users\".\"name\") FROM \"users\""),
                statement("SELECT max(\"users\".\"visits\") FROM \"users\" WHERE \"users\".\"id\" <> $1",
                          {23},
                          {int32('\2')})});
}

TEST_CASE("storage.count, sum, avg, min, max: no row with group_by, limit or offset") {
    LibpqFake::reset();
    auto storage = makeSelectStorage();
    storage.open();
    LibpqProxy::calls.clear();

    LibpqFake::replies.push_back(rows({20}, {}));
    REQUIRE(storage.count<User>(group_by(&User::departmentId)) == 0);
    LibpqFake::replies.push_back(rows({20}, {}));
    REQUIRE(storage.count(&User::name, limit(0)) == 0);
    LibpqFake::replies.push_back(rows({20}, {}));
    REQUIRE(storage.sum(&User::visits, limit(0)) == std::nullopt);
    LibpqFake::replies.push_back(rows({701}, {}));
    REQUIRE(storage.avg(&Department::budget, offset(1)) == std::nullopt);
    LibpqFake::replies.push_back(rows({25}, {}));
    REQUIRE(storage.min(&User::name, group_by(&User::departmentId)) == std::nullopt);
    LibpqFake::replies.push_back(rows({23}, {}));
    REQUIRE(storage.max(&User::visits, group_by(&User::departmentId).having(count() > 1)) == std::nullopt);

    REQUIRE(sentCalls() ==
            std::vector<LibpqProxy::Call>{
                statement("SELECT count(*) FROM \"users\" GROUP BY \"users\".\"department_id\""),
                statement("SELECT count(\"users\".\"name\") FROM \"users\" LIMIT $1", {20}, {int64('\0')}),
                statement("SELECT sum(\"users\".\"visits\") FROM \"users\" LIMIT $1", {20}, {int64('\0')}),
                statement("SELECT avg(\"departments\".\"budget\") FROM \"departments\" OFFSET $1",
                          {20},
                          {int64('\1')}),
                statement("SELECT min(\"users\".\"name\") FROM \"users\" GROUP BY \"users\".\"department_id\""),
                statement("SELECT max(\"users\".\"visits\") FROM \"users\" GROUP BY \"users\".\"department_id\" "
                          "HAVING count(*) > $1",
                          {23},
                          {int32('\1')})});
    REQUIRE(LibpqFake::liveResults == 0);
}

TEST_CASE("select: sum of bigint and avg of an integer are numeric") {
    LibpqFake::reset();
    auto storage = makeSelectStorage();
    storage.open();
    LibpqProxy::calls.clear();

    //  numeric_send of 18446744073709551614 and of 8.5000000000000000
    LibpqFake::replies.push_back(
        rows({1700, 1700},
             {{binary("\0\5\0\4\0\0\0\0\x07\x34\x1a\x58\x02\xe1\x03\xbb\x06\x4e"),
               binary("\0\2\0\0\0\0\0\x10\0\x08\x13\x88")}}));
    auto aggregates = storage.select(columns(sum(&User::id), avg(&User::visits)));
    STATIC_REQUIRE(std::is_same<decltype(aggregates),
                                std::vector<std::tuple<std::optional<numeric>, std::optional<numeric>>>>::value);
    REQUIRE(aggregates.size() == 1);
    REQUIRE(std::get<0>(aggregates[0]) == numeric("18446744073709551614"));
    REQUIRE(std::get<1>(aggregates[0]) == numeric("8.5000000000000000"));

    //  avg of double precision stays double precision
    STATIC_REQUIRE(std::is_same<decltype(storage.select(avg(&Department::budget))),
                                std::vector<std::optional<double>>>::value);

    REQUIRE(sentCalls() ==
            std::vector<LibpqProxy::Call>{
                statement("SELECT sum(\"users\".\"id\"), avg(\"users\".\"visits\") FROM \"users\"")});
}
