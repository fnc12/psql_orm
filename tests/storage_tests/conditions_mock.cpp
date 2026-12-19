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
        std::optional<std::string> name;
        int32_t visits = 0;
    };

    auto makeConditionsStorage() {
        return make_storage("dbname=app",
                            LibpqFake::make(),
                            make_table<User>("users",
                                             make_column("id", &User::id, primary_key(), identity()),
                                             make_column("email", &User::email, unique()),
                                             make_column("name", &User::name),
                                             make_column("visits", &User::visits, default_value(0))));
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

    //  every PQexec and PQexecParams, in order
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

TEST_CASE("get_all with where, order_by, limit and offset: one SELECT, every value a parameter") {
    LibpqFake::reset();
    auto storage = makeConditionsStorage();
    storage.open();

    SECTION("all of them, read in the order the server returned the rows") {
        LibpqProxy::calls.clear();
        LibpqFake::replies.push_back(rows({20, 25, 25, 23},
                                          {{int64('\5'), std::string("eve@example.com"), std::nullopt, int32('\2')},
                                           {int64('\3'), std::string("bob@example.com"), std::string("Bob"),
                                            int32('\1')}}));
        const std::vector<User> users =
            storage.get_all<User>(where(c(&User::email).ilike("%@EXAMPLE.com") && c(&User::visits).between(1, 9)),
                                  order_by(&User::id).desc(),
                                  limit(2, offset(4)));
        REQUIRE(sentCalls() ==
                std::vector<LibpqProxy::Call>{statement(
                    "SELECT \"id\", \"email\", \"name\", \"visits\" FROM \"users\" WHERE (\"users\".\"email\" ILIKE $1) "
                    "AND (\"users\".\"visits\" BETWEEN $2 AND $3) ORDER BY \"users\".\"id\" DESC LIMIT $4 OFFSET $5",
                    {25, 23, 23, 20, 20},
                    {"%@EXAMPLE.com", int32('\1'), int32('\x09'), int64('\2'), int64('\4')})});
        REQUIRE(users.size() == 2);
        REQUIRE(users[0].id == 5);
        REQUIRE(users[0].email == "eve@example.com");
        REQUIRE(users[0].name == std::nullopt);
        REQUIRE(users[1].id == 3);
        REQUIRE(users[1].name == std::optional<std::string>("Bob"));
        REQUIRE(users[1].visits == 1);
        REQUIRE(LibpqFake::liveResults == 0);
    }
    SECTION("no conditions: every row, no parameters") {
        LibpqProxy::calls.clear();
        LibpqFake::replies.push_back(rows({20, 25, 25, 23}, {}));
        REQUIRE(storage.get_all<User>().empty());
        REQUIRE(sentCalls() == std::vector<LibpqProxy::Call>{
                                   statement("SELECT \"id\", \"email\", \"name\", \"visits\" FROM \"users\"")});
    }
    SECTION("a list of ids: one parameter each") {
        LibpqProxy::calls.clear();
        LibpqFake::replies.push_back(rows({20, 25, 25, 23}, {}));
        storage.get_all<User>(where(in(&User::id, std::vector<int64_t>{1, 2, 3})),
                              multi_order_by(order_by(&User::name).nulls_last(), order_by(&User::id)));
        REQUIRE(sentCalls() ==
                std::vector<LibpqProxy::Call>{
                    statement("SELECT \"id\", \"email\", \"name\", \"visits\" FROM \"users\" WHERE \"users\".\"id\" IN "
                              "($1, $2, $3) ORDER BY \"users\".\"name\" NULLS LAST, \"users\".\"id\"",
                              {20, 20, 20},
                              {int64('\1'), int64('\2'), int64('\3')})});
    }
}

TEST_CASE("remove_all with where, with returning(...)") {
    LibpqFake::reset();
    auto storage = makeConditionsStorage();
    storage.open();
    static_assert(std::is_same<decltype(storage.remove_all<User>(where(c(&User::id) == 1))), void>::value, "");

    SECTION("only the rows that match") {
        LibpqProxy::calls.clear();
        storage.remove_all<User>(where(c(&User::visits) == 0 || is_null(&User::name)));
        REQUIRE(sentCalls() ==
                std::vector<LibpqProxy::Call>{
                    statement("DELETE FROM \"users\" WHERE (\"users\".\"visits\" = $1) OR (\"users\".\"name\" IS NULL)",
                              {23},
                              {int32('\0')})});
    }
    SECTION("the columns of returning(...) of each deleted row") {
        LibpqProxy::calls.clear();
        LibpqFake::replies.push_back(rows({20, 25}, {{int64('\1'), std::string("ann@example.com")},
                                                     {int64('\2'), std::string("bob@example.com")}}));
        const std::vector<std::tuple<int64_t, std::string>> removed =
            storage.remove_all<User>(where(c(&User::email).like("%@example.com")),
                                     returning(&User::id, &User::email));
        REQUIRE(removed == std::vector<std::tuple<int64_t, std::string>>{{1, "ann@example.com"},
                                                                         {2, "bob@example.com"}});
        REQUIRE(sentCalls() ==
                std::vector<LibpqProxy::Call>{
                    statement("DELETE FROM \"users\" WHERE \"users\".\"email\" LIKE $1 RETURNING \"id\", \"email\"",
                              {25},
                              {"%@example.com"})});
    }
    SECTION("without where, every row, as before") {
        LibpqProxy::calls.clear();
        storage.remove_all<User>();
        REQUIRE(sentCalls() == std::vector<LibpqProxy::Call>{statement("DELETE FROM \"users\"")});
    }
}

TEST_CASE("update_all: SET of the assigned table, where, returning(...)") {
    LibpqFake::reset();
    auto storage = makeConditionsStorage();
    storage.open();

    SECTION("the values of SET are numbered before those of WHERE") {
        LibpqProxy::calls.clear();
        storage.update_all(set(c(&User::visits) = c(&User::visits) + 1, c(&User::name) = "x"),
                           where(c(&User::id).in({int64_t(4), int64_t(5)})));
        REQUIRE(sentCalls() ==
                std::vector<LibpqProxy::Call>{
                    statement("UPDATE \"users\" SET \"visits\" = \"users\".\"visits\" + $1, \"name\" = $2 WHERE "
                              "\"users\".\"id\" IN ($3, $4)",
                              {23, 25, 20, 20},
                              {int32('\1'), "x", int64('\4'), int64('\5')})});
    }
    SECTION("without where, every row") {
        LibpqProxy::calls.clear();
        storage.update_all(set(c(&User::name) = std::optional<std::string>()));
        REQUIRE(sentCalls() ==
                std::vector<LibpqProxy::Call>{statement("UPDATE \"users\" SET \"name\" = $1", {25}, {std::nullopt})});
    }
    SECTION("returning(...): the columns of each updated row, after the update") {
        LibpqProxy::calls.clear();
        LibpqFake::replies.push_back(rows({23}, {{int32('\3')}, {int32('\7')}}));
        const std::vector<int32_t> visits =
            storage.update_all(set(c(&User::visits) = c(&User::visits) * 2),
                               where(c(&User::email).is_distinct_from("root@example.com")),
                               returning(&User::visits));
        REQUIRE(visits == std::vector<int32_t>{3, 7});
        REQUIRE(sentCalls() ==
                std::vector<LibpqProxy::Call>{statement("UPDATE \"users\" SET \"visits\" = \"users\".\"visits\" * $1 "
                                                        "WHERE \"users\".\"email\" IS DISTINCT FROM $2 RETURNING "
                                                        "\"visits\"",
                                                        {23, 25},
                                                        {int32('\2'), "root@example.com"})});
    }
}
