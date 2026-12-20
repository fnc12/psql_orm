#include <catch2/catch_all.hpp>

#include <cstdint>
#include <optional>
#include <string>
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
        int32_t visits = 0;
        int64_t departmentId = 0;
    };

    struct Department {
        int64_t id = 0;
        std::string name;
    };

    auto makeQueriesStorage() {
        return make_storage("dbname=app",
                            LibpqFake::make(),
                            make_table<User>("users",
                                             make_column("id", &User::id, primary_key(), identity()),
                                             make_column("email", &User::email),
                                             make_column("visits", &User::visits),
                                             make_column("department_id", &User::departmentId)),
                            make_table<Department>("departments",
                                                   make_column("id", &Department::id, primary_key(), identity()),
                                                   make_column("name", &Department::name)));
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

    LibpqProxy::PQprepareCall prepared(std::string name, std::string sql, std::vector<Oid> types = {}) {
        return {LibpqFake::connection(), std::move(name), std::move(sql), std::move(types)};
    }

    LibpqProxy::PQexecPreparedCall executed(std::string name, std::vector<std::optional<std::string>> values = {}) {
        std::vector<int> formats(values.size(), 1);
        return {LibpqFake::connection(), std::move(name), std::move(values), std::move(formats), 1};
    }

    std::vector<LibpqProxy::Call> sentCalls() {
        std::vector<LibpqProxy::Call> result;
        for (const LibpqProxy::Call &call : LibpqProxy::calls) {
            if (std::holds_alternative<LibpqProxy::PQexecParamsCall>(call) ||
                std::holds_alternative<LibpqProxy::PQprepareCall>(call) ||
                std::holds_alternative<LibpqProxy::PQexecPreparedCall>(call)) {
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

    using cnt = decltype(1_ctealias);
}

TEST_CASE("storage.select(union_all(...)): one statement, the rows of the first query") {
    LibpqFake::reset();
    auto storage = makeQueriesStorage();
    storage.open();
    LibpqProxy::calls.clear();
    LibpqFake::replies.push_back(rows({20}, {{int64('\1')}, {int64('\3')}}));

    const auto result = storage.select(union_all(select(&User::id, where(c(&User::visits) > 2)),
                                                 select(&Department::id, where(c(&Department::name) == "x"))));
    STATIC_REQUIRE(std::is_same<decltype(result), const std::vector<int64_t>>::value);
    REQUIRE(result == std::vector<int64_t>{1, 3});
    REQUIRE(sentCalls() == std::vector<LibpqProxy::Call>{statement(
                               "SELECT \"users\".\"id\" FROM \"users\" WHERE \"users\".\"visits\" > $1 UNION ALL "
                               "SELECT \"departments\".\"id\" FROM \"departments\" WHERE \"departments\".\"name\" = $2",
                               {23, 25},
                               {int32('\2'), std::string("x")})});
    REQUIRE(LibpqFake::liveResults == 0);
}

TEST_CASE("storage.with(...): one statement, the rows typed by the common table expressions") {
    LibpqFake::reset();
    auto storage = makeQueriesStorage();
    storage.open();
    LibpqProxy::calls.clear();
    LibpqFake::replies.push_back(rows({20, 20}, {{int64('\1'), int64('\2')}}));

    const auto result = storage.with(cte<cnt>().as(select(columns(&User::departmentId, as<colalias_a>(count())),
                                                          group_by(&User::departmentId),
                                                          for_update().of<User>())),
                                     select(columns(column<cnt>(&User::departmentId), column<cnt>(colalias_a{})),
                                            where(column<cnt>(colalias_a{}) > int64_t(1))));
    STATIC_REQUIRE(std::is_same<decltype(result), const std::vector<std::tuple<int64_t, int64_t>>>::value);
    REQUIRE(result == std::vector<std::tuple<int64_t, int64_t>>{{1, 2}});
    REQUIRE(sentCalls() ==
            std::vector<LibpqProxy::Call>{statement(
                "WITH \"1\"(\"department_id\", \"a\") AS (SELECT \"users\".\"department_id\", count(*) AS \"a\" "
                "FROM \"users\" GROUP BY \"users\".\"department_id\" FOR UPDATE OF \"users\") SELECT "
                "\"1\".\"department_id\", \"1\".\"a\" FROM \"1\" WHERE \"1\".\"a\" > $1",
                {20},
                {int64('\1')})});
}

TEST_CASE("prepare(with_recursive(...)) and prepare(union_(...)): get<N> in the order of the text") {
    LibpqFake::reset();
    auto storage = makeQueriesStorage();
    storage.open();
    LibpqProxy::calls.clear();

    auto numbers = storage.prepare(with_recursive(
        cte<cnt>(colalias_i{})
            .as(union_all(select(1),
                          select(cast<int>(column<cnt>(colalias_i{}) + 1), where(column<cnt>(colalias_i{}) < 5)))),
        select(column<cnt>(colalias_i{}))));
    const std::string numbersSql = "WITH RECURSIVE \"1\"(\"i\") AS (SELECT $1 UNION ALL SELECT CAST(\"1\".\"i\" + $2 "
                                   "AS integer) FROM \"1\" WHERE \"1\".\"i\" < $3) SELECT \"1\".\"i\" FROM \"1\"";
    REQUIRE(sentCalls() == std::vector<LibpqProxy::Call>{prepared("psql_orm_1", numbersSql, {23, 23, 23})});
    get<2>(numbers) = 2;
    LibpqProxy::calls.clear();
    LibpqFake::replies.push_back(rows({23}, {{int32('\1')}, {int32('\2')}}));
    REQUIRE(storage.execute(numbers) == std::vector<int>{1, 2});
    REQUIRE(sentCalls() == std::vector<LibpqProxy::Call>{
                               executed("psql_orm_1", {int32('\1'), int32('\1'), int32('\2')})});

    LibpqProxy::calls.clear();
    auto emails = storage.prepare(union_(select(&User::email, where(c(&User::id) == int64_t(1))),
                                         select(&Department::name, where(c(&Department::id) == int64_t(2)))));
    REQUIRE(sentCalls() ==
            std::vector<LibpqProxy::Call>{prepared("psql_orm_2",
                                                   "SELECT \"users\".\"email\" FROM \"users\" WHERE \"users\".\"id\" = "
                                                   "$1 UNION SELECT \"departments\".\"name\" FROM \"departments\" "
                                                   "WHERE \"departments\".\"id\" = $2",
                                                   {20, 20})});
    get<1>(emails) = 3;
    LibpqProxy::calls.clear();
    LibpqFake::replies.push_back(rows({25}, {{std::string("ann@example.com")}}));
    REQUIRE(storage.execute(emails) == std::vector<std::string>{"ann@example.com"});
    REQUIRE(sentCalls() == std::vector<LibpqProxy::Call>{executed("psql_orm_2", {int64('\1'), int64('\3')})});
}

TEST_CASE("get_all with a row lock, select with DISTINCT ON and a window: the SQL sent") {
    LibpqFake::reset();
    auto storage = makeQueriesStorage();
    storage.open();

    LibpqProxy::calls.clear();
    LibpqFake::replies.push_back(rows({20, 25, 23, 20}, {}));
    REQUIRE(storage.get_all<User>(where(c(&User::visits) == 0), limit(10), for_update().skip_locked()).empty());
    REQUIRE(sentCalls() == std::vector<LibpqProxy::Call>{statement(
                               "SELECT \"id\", \"email\", \"visits\", \"department_id\" FROM \"users\" WHERE "
                               "\"users\".\"visits\" = $1 LIMIT $2 FOR UPDATE SKIP LOCKED",
                               {23, 20},
                               {int32('\0'), int64('\x0a')})});

    LibpqProxy::calls.clear();
    LibpqFake::replies.push_back(rows({25, 20}, {{std::string("ann@example.com"), int64('\1')}}));
    const auto ranked = storage.select(columns(&User::email, rank().over(window_ref("w"))),
                                       distinct_on(&User::departmentId),
                                       window("w", order_by(&User::visits).desc()),
                                       multi_order_by(order_by(&User::departmentId), order_by(&User::visits).desc()));
    REQUIRE(ranked == std::vector<std::tuple<std::string, int64_t>>{{"ann@example.com", 1}});
    REQUIRE(sentCalls() == std::vector<LibpqProxy::Call>{statement(
                               "SELECT DISTINCT ON (\"users\".\"department_id\") \"users\".\"email\", rank() OVER \"w\" "
                               "FROM \"users\" WINDOW \"w\" AS (ORDER BY \"users\".\"visits\" DESC) ORDER BY "
                               "\"users\".\"department_id\", \"users\".\"visits\" DESC")});
}
