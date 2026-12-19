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
#include "../framework/algorithm.hpp"
#include "../tests_common.hpp"

using namespace psql_orm;

namespace {
    struct User {
        int64_t id = 0;
        std::string email;
        std::optional<std::string> name;
        int32_t visits = 0;
    };

    struct Tag {
        std::string name;
        int32_t uses = 0;
    };

    struct Membership {
        int32_t groupId = 0;
        int32_t userId = 0;
    };

    struct Note {
        std::string text;
    };

    struct Counter {
        int64_t id = 0;
        int64_t twice = 0;
    };

    auto makeWritesStorage() {
        return make_storage("dbname=app",
                            LibpqFake::make(),
                            make_table<User>("users",
                                             make_column("id", &User::id, primary_key(), identity()),
                                             make_column("email", &User::email, unique()),
                                             make_column("name", &User::name),
                                             make_column("visits", &User::visits, default_value(0))),
                            make_table<Tag>("tags",
                                            make_column("name", &Tag::name, primary_key()),
                                            make_column("uses", &Tag::uses)),
                            make_table<Membership>("memberships",
                                                   make_column("group_id", &Membership::groupId),
                                                   make_column("user_id", &Membership::userId),
                                                   primary_key(&Membership::userId, &Membership::groupId)),
                            make_table<Note>("notes", make_column("text", &Note::text)),
                            make_table<Counter>(
                                "counters",
                                make_column("id", &Counter::id, primary_key(), identity()),
                                make_column("twice", &Counter::twice, generated_always_as(c(&Counter::id) * 2).stored())));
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

    std::vector<std::string> sentStatements() {
        std::vector<std::string> result;
        for (const LibpqProxy::Call &call : LibpqProxy::calls) {
            if (auto execParams = std::get_if<LibpqProxy::PQexecParamsCall>(&call)) {
                result.push_back(execParams->command);
            } else if (auto exec = std::get_if<LibpqProxy::PQexecCall>(&call)) {
                result.push_back(exec->query);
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

    auto hasCode(orm_error_code code, std::string message) {
        return Catch::Matchers::Predicate<std::system_error>([code, message](const std::system_error &error) {
            return error.code() == code && std::string(error.what()) == message;
        });
    }
}

TEST_CASE("insert returns the primary key with INSERT ... RETURNING") {
    LibpqFake::reset();
    auto storage = makeWritesStorage();
    storage.open();
    static_assert(std::is_same<decltype(storage.insert(User{})), int64_t>::value, "");
    static_assert(std::is_same<decltype(storage.insert(Tag{})), std::string>::value, "");
    static_assert(std::is_same<decltype(storage.insert(Membership{})), std::tuple<int32_t, int32_t>>::value, "");
    static_assert(std::is_same<decltype(storage.insert(Note{})), void>::value, "");

    SECTION("identity key: the value the server gave, read from the one returned row") {
        LibpqProxy::calls.clear();
        LibpqFake::replies.push_back(rows({20}, {{int64('\7')}}));
        REQUIRE(storage.insert(User{100, "ann@example.com", std::nullopt, 3}) == 7);
        std::vector<LibpqProxy::Call> expectedCalls = {
            statement("INSERT INTO \"users\" (\"email\", \"name\", \"visits\") VALUES ($1, $2, $3) RETURNING \"id\"",
                      {25, 25, 23},
                      {"ann@example.com", std::nullopt, int32('\3')}),
            LibpqProxy::PQresultStatusCall{Ignored()},
            LibpqProxy::PQnfieldsCall{Ignored()},
            LibpqProxy::PQftypeCall{Ignored(), 0},
            LibpqProxy::PQntuplesCall{Ignored()},
        };
        append(expectedCalls, LibpqProxy::readValueCalls(0, 0));
        append(expectedCalls, {LibpqProxy::PQclearCall{Ignored()}});
        REQUIRE(LibpqProxy::calls == expectedCalls);
        REQUIRE(LibpqFake::liveResults == 0);
    }
    SECTION("composite key: a tuple in the order of primary_key(...)") {
        LibpqProxy::calls.clear();
        LibpqFake::replies.push_back(rows({23, 23}, {{int32('\2'), int32('\1')}}));
        REQUIRE(storage.insert(Membership{1, 2}) == std::make_tuple(2, 1));
        REQUIRE(sentCalls() ==
                std::vector<LibpqProxy::Call>{
                    statement("INSERT INTO \"memberships\" (\"group_id\", \"user_id\") VALUES ($1, $2) RETURNING "
                              "\"user_id\", \"group_id\"",
                              {23, 23},
                              {int32('\1'), int32('\2')})});
    }
    SECTION("no primary key: no RETURNING, nothing returned") {
        LibpqProxy::calls.clear();
        storage.insert(Note{"hi"});
        REQUIRE(sentCalls() ==
                std::vector<LibpqProxy::Call>{statement("INSERT INTO \"notes\" (\"text\") VALUES ($1)", {25}, {"hi"})});
    }
    SECTION("nothing but the identity: DEFAULT VALUES") {
        LibpqProxy::calls.clear();
        LibpqFake::replies.push_back(rows({20}, {{int64('\5')}}));
        REQUIRE(storage.insert(Counter{}) == 5);
        REQUIRE(sentStatements() == std::vector<std::string>{"INSERT INTO \"counters\" DEFAULT VALUES RETURNING \"id\""});
    }
    SECTION("no row returned, as when a BEFORE INSERT trigger skips it: not_found") {
        LibpqFake::replies.push_back(rows({20}, {}));
        REQUIRE_THROWS_MATCHES(storage.insert(User{}),
                               std::system_error,
                               hasCode(orm_error_code::not_found, "the server inserted no row: Not found"));
        REQUIRE(LibpqFake::liveResults == 0);
    }
    SECTION("a key of another type: type_mismatch") {
        LibpqFake::replies.push_back(rows({23}, {{int32('\7')}}));
        REQUIRE_THROWS_MATCHES(storage.insert(User{}),
                               std::system_error,
                               hasCode(orm_error_code::type_mismatch,
                                       "column \"id\": type OID 23 received, 20 (bigint) expected: Type of a result "
                                       "column does not match the C++ type"));
        REQUIRE(LibpqFake::liveResults == 0);
    }
}

TEST_CASE("insert with returning(...): the value of one column, a tuple of several") {
    LibpqFake::reset();
    auto storage = makeWritesStorage();
    storage.open();
    LibpqProxy::calls.clear();
    LibpqFake::replies.push_back(rows({20, 23}, {{int64('\7'), int32('\0')}}));
    LibpqFake::replies.push_back(rows({25}, {{std::string("bob@example.com")}}));
    LibpqFake::replies.push_back(rows({25}, {{std::string("x")}}));

    const std::tuple<int64_t, int32_t> idAndVisits =
        storage.insert(User{0, "ann@example.com", std::nullopt, 0}, returning(&User::id, &User::visits));
    REQUIRE(idAndVisits == std::make_tuple(int64_t(7), 0));
    const std::string email = storage.insert(User{0, "bob@example.com", std::nullopt, 0}, returning(&User::email));
    REQUIRE(email == "bob@example.com");
    //  a table without a primary key returns columns too
    REQUIRE(storage.insert(Note{"x"}, returning(&Note::text)) == "x");
    REQUIRE(sentStatements() ==
            std::vector<std::string>{
                "INSERT INTO \"users\" (\"email\", \"name\", \"visits\") VALUES ($1, $2, $3) RETURNING \"id\", "
                "\"visits\"",
                "INSERT INTO \"users\" (\"email\", \"name\", \"visits\") VALUES ($1, $2, $3) RETURNING \"email\"",
                "INSERT INTO \"notes\" (\"text\") VALUES ($1) RETURNING \"text\""});
    REQUIRE(LibpqFake::liveResults == 0);
}

TEST_CASE("insert_range: one multi-row INSERT") {
    LibpqFake::reset();
    auto storage = makeWritesStorage();
    storage.open();
    LibpqProxy::calls.clear();

    SECTION("the columns of insert, one row of parameters per object") {
        const std::vector<User> users = {{0, "a@x.org", std::nullopt, 1}, {0, "b@x.org", std::string("B"), 2}};
        storage.insert_range(users.begin(), users.end());
        REQUIRE(sentCalls() ==
                std::vector<LibpqProxy::Call>{
                    statement("INSERT INTO \"users\" (\"email\", \"name\", \"visits\") VALUES ($1, $2, $3), ($4, $5, "
                              "$6)",
                              {25, 25, 23, 25, 25, 23},
                              {"a@x.org", std::nullopt, int32('\1'), "b@x.org", "B", int32('\2')})});
    }
    SECTION("an empty range sends nothing") {
        const std::vector<User> users;
        storage.insert_range(users.begin(), users.end());
        REQUIRE(LibpqProxy::calls.empty());
    }
    SECTION("a projection: a range of pointers") {
        const Tag first{"a", 1};
        const Tag second{"b", 2};
        const std::vector<const Tag *> tags = {&first, &second};
        storage.insert_range(tags.begin(), tags.end(), [](const Tag *tag) -> const Tag & {
            return *tag;
        });
        REQUIRE(sentStatements() ==
                std::vector<std::string>{"INSERT INTO \"tags\" (\"name\", \"uses\") VALUES ($1, $2), ($3, $4)"});
    }
    SECTION("rows of nothing but defaults name the first column") {
        const std::vector<Counter> counters(3);
        storage.insert_range(counters.begin(), counters.end());
        REQUIRE(sentCalls() ==
                std::vector<LibpqProxy::Call>{
                    statement("INSERT INTO \"counters\" (\"id\") VALUES (DEFAULT), (DEFAULT), (DEFAULT)")});
    }
    SECTION("returning(...): one row per object") {
        const std::vector<User> users(2);
        LibpqFake::replies.push_back(rows({20, 25}, {{int64('\1'), std::string("a")}, {int64('\2'), std::string("b")}}));
        const std::vector<std::tuple<int64_t, std::string>> returned =
            storage.insert_range(users.begin(), users.end(), returning(&User::id, &User::email));
        REQUIRE(returned == std::vector<std::tuple<int64_t, std::string>>{{1, "a"}, {2, "b"}});
        REQUIRE(sentStatements() ==
                std::vector<std::string>{"INSERT INTO \"users\" (\"email\", \"name\", \"visits\") VALUES ($1, $2, $3), "
                                         "($4, $5, $6) RETURNING \"id\", \"email\""});
        REQUIRE(LibpqFake::liveResults == 0);
    }
    SECTION("returning(...) with a projection; an empty range returns nothing") {
        const std::vector<const Tag *> tags;
        const std::vector<int32_t> uses = storage.insert_range(
            tags.begin(),
            tags.end(),
            [](const Tag *tag) -> const Tag & {
                return *tag;
            },
            returning(&Tag::uses));
        REQUIRE(uses.empty());
        REQUIRE(LibpqProxy::calls.empty());
    }
}

TEST_CASE("insert_range over 65535 parameters: several statements in one transaction") {
    LibpqFake::reset();
    auto storage = makeWritesStorage();
    storage.open();
    //  one parameter per note: 65535 in the first statement, the rest in the second
    const std::vector<Note> notes(65537, Note{"n"});
    auto parametersCounts = []() {
        std::vector<std::size_t> result;
        for (const LibpqProxy::Call &call : LibpqProxy::calls) {
            if (auto execParams = std::get_if<LibpqProxy::PQexecParamsCall>(&call)) {
                result.push_back(execParams->paramValues.size());
            }
        }
        return result;
    };
    std::string firstRows;
    for (int number = 1; number <= 65535; ++number) {
        firstRows += (number > 1 ? ", ($" : "($") + std::to_string(number) + ")";
    }
    const std::string firstStatement = "INSERT INTO \"notes\" (\"text\") VALUES " + firstRows;
    const std::string secondStatement = "INSERT INTO \"notes\" (\"text\") VALUES ($1), ($2)";

    SECTION("outside a transaction: BEGIN and COMMIT") {
        LibpqProxy::calls.clear();
        storage.insert_range(notes.begin(), notes.end());
        REQUIRE(sentStatements() == std::vector<std::string>{"BEGIN", firstStatement, secondStatement, "COMMIT"});
        REQUIRE(parametersCounts() == std::vector<std::size_t>{65535, 2});
    }
    SECTION("in a transaction: a savepoint of it") {
        LibpqFake::transactionStatus = PQTRANS_INTRANS;
        LibpqProxy::calls.clear();
        storage.insert_range(notes.begin(), notes.end());
        REQUIRE(sentStatements() == std::vector<std::string>{"SAVEPOINT psql_orm_insert_range",
                                                             firstStatement,
                                                             secondStatement,
                                                             "RELEASE SAVEPOINT psql_orm_insert_range"});
    }
    SECTION("a failed statement rolls back the statements before it") {
        LibpqFake::Reply failure;
        failure.status = PGRES_FATAL_ERROR;
        failure.errorFields = {{PG_DIAG_SQLSTATE, "23505"}, {PG_DIAG_MESSAGE_PRIMARY, "duplicate key value"}};
        LibpqFake::replies = {LibpqFake::Reply(), LibpqFake::Reply(), failure};
        LibpqProxy::calls.clear();
        REQUIRE_THROWS_MATCHES(storage.insert_range(notes.begin(), notes.end()),
                               pg_error,
                               Catch::Matchers::Predicate<pg_error>([](const pg_error &error) {
                                   return error.code() == sqlstate::unique_violation;
                               }));
        REQUIRE(sentStatements() == std::vector<std::string>{"BEGIN", firstStatement, secondStatement, "ROLLBACK"});
        REQUIRE(LibpqFake::liveResults == 0);
    }
    SECTION("in a transaction, a failure rolls back to the savepoint and leaves the transaction open") {
        LibpqFake::transactionStatus = PQTRANS_INTRANS;
        LibpqFake::Reply failure;
        failure.status = PGRES_FATAL_ERROR;
        failure.errorFields = {{PG_DIAG_SQLSTATE, "23505"}, {PG_DIAG_MESSAGE_PRIMARY, "duplicate key value"}};
        LibpqFake::replies = {LibpqFake::Reply(), failure};
        LibpqProxy::calls.clear();
        REQUIRE_THROWS_AS(storage.insert_range(notes.begin(), notes.end()), pg_error);
        REQUIRE(sentStatements() == std::vector<std::string>{"SAVEPOINT psql_orm_insert_range",
                                                             firstStatement,
                                                             "ROLLBACK TO SAVEPOINT psql_orm_insert_range",
                                                             "RELEASE SAVEPOINT psql_orm_insert_range"});
    }
    SECTION("exactly 65535 parameters: one statement, no transaction") {
        LibpqProxy::calls.clear();
        storage.insert_range(notes.begin(), notes.begin() + 65535);
        REQUIRE(sentStatements() == std::vector<std::string>{firstStatement});
    }
}

TEST_CASE("upsert: INSERT ... ON CONFLICT") {
    LibpqFake::reset();
    auto storage = makeWritesStorage();
    storage.open();
    LibpqProxy::calls.clear();

    SECTION("do_update: excluded, columns of the existing row qualified, constants as parameters after the row") {
        storage.upsert(Tag{"cpp", 1},
                       on_conflict(&Tag::name).do_update(set(c(&Tag::uses) = c(&Tag::uses) + excluded(&Tag::uses) * 2,
                                                             c(&Tag::name) = lower(excluded(&Tag::name)))));
        REQUIRE(sentCalls() ==
                std::vector<LibpqProxy::Call>{
                    statement("INSERT INTO \"tags\" (\"name\", \"uses\") VALUES ($1, $2) ON CONFLICT (\"name\") DO "
                              "UPDATE SET \"uses\" = \"tags\".\"uses\" + (excluded.\"uses\" * $3), \"name\" = "
                              "lower(excluded.\"name\")",
                              {25, 23, 23},
                              {"cpp", int32('\1'), int32('\2')})});
    }
    SECTION("do_update(...).where(...): only rows that satisfy it are updated") {
        storage.upsert(User{0, "ann@example.com", std::string("Ann"), 0},
                       on_conflict(&User::email)
                           .do_update(set(c(&User::name) = excluded(&User::name)))
                           .where(is_null(&User::name) && c(&User::visits) < 10));
        REQUIRE(sentCalls() ==
                std::vector<LibpqProxy::Call>{
                    statement("INSERT INTO \"users\" (\"email\", \"name\", \"visits\") VALUES ($1, $2, $3) ON CONFLICT "
                              "(\"email\") DO UPDATE SET \"name\" = excluded.\"name\" WHERE (\"users\".\"name\" IS "
                              "NULL) AND (\"users\".\"visits\" < $4)",
                              {25, 25, 23, 23},
                              {"ann@example.com", "Ann", int32('\0'), int32('\x0a')})});
    }
    SECTION("several target columns, a constraint by name, no target") {
        storage.upsert(Membership{1, 2}, on_conflict(&Membership::userId, &Membership::groupId).do_nothing());
        storage.upsert(Tag{"cpp", 1}, on_conflict(on_constraint("tags_pkey")).do_nothing());
        storage.upsert(Tag{"cpp", 1},
                       on_conflict(on_constraint("tags \"pk\"")).do_update(set(c(&Tag::uses) = excluded(&Tag::uses))));
        storage.upsert(Note{"x"}, on_conflict().do_nothing());
        REQUIRE(sentStatements() ==
                std::vector<std::string>{
                    "INSERT INTO \"memberships\" (\"group_id\", \"user_id\") VALUES ($1, $2) ON CONFLICT "
                    "(\"user_id\", \"group_id\") DO NOTHING",
                    "INSERT INTO \"tags\" (\"name\", \"uses\") VALUES ($1, $2) ON CONFLICT ON CONSTRAINT "
                    "\"tags_pkey\" DO NOTHING",
                    "INSERT INTO \"tags\" (\"name\", \"uses\") VALUES ($1, $2) ON CONFLICT ON CONSTRAINT "
                    "\"tags \"\"pk\"\"\" DO UPDATE SET \"uses\" = excluded.\"uses\"",
                    "INSERT INTO \"notes\" (\"text\") VALUES ($1) ON CONFLICT DO NOTHING"});
    }
    SECTION("returning(...): the written row, std::nullopt when nothing was written") {
        LibpqFake::replies.push_back(rows({23}, {{int32('\3')}}));
        LibpqFake::replies.push_back(rows({23}, {}));
        const auto conflict = on_conflict(&Tag::name).do_update(set(c(&Tag::uses) = c(&Tag::uses) + 1));
        const std::optional<int32_t> uses = storage.upsert(Tag{"cpp", 1}, conflict, returning(&Tag::uses));
        REQUIRE(uses == 3);
        REQUIRE(storage.upsert(Tag{"cpp", 1}, on_conflict().do_nothing(), returning(&Tag::uses)) == std::nullopt);
        REQUIRE(sentStatements() ==
                std::vector<std::string>{"INSERT INTO \"tags\" (\"name\", \"uses\") VALUES ($1, $2) ON CONFLICT "
                                         "(\"name\") DO UPDATE SET \"uses\" = \"tags\".\"uses\" + $3 RETURNING \"uses\"",
                                         "INSERT INTO \"tags\" (\"name\", \"uses\") VALUES ($1, $2) ON CONFLICT DO "
                                         "NOTHING RETURNING \"uses\""});
        REQUIRE(LibpqFake::liveResults == 0);
    }
}

TEST_CASE("update, remove and remove_all with returning(...)") {
    LibpqFake::reset();
    auto storage = makeWritesStorage();
    storage.open();
    LibpqProxy::calls.clear();

    SECTION("update: the row after the update, std::nullopt when there is no row with the key") {
        LibpqFake::replies.push_back(rows({23, 25}, {{int32('\4'), std::string("a@x.org")}}));
        LibpqFake::replies.push_back(rows({23, 25}, {}));
        const std::optional<std::tuple<int32_t, std::string>> updated =
            storage.update(User{7, "a@x.org", std::nullopt, 4}, returning(&User::visits, &User::email));
        REQUIRE(updated == std::make_tuple(4, std::string("a@x.org")));
        REQUIRE(storage.update(User{8, "b@x.org", std::nullopt, 4}, returning(&User::visits, &User::email)) ==
                std::nullopt);
        REQUIRE(sentCalls()[0] ==
                LibpqProxy::Call(statement("UPDATE \"users\" SET \"email\" = $1, \"name\" = $2, \"visits\" = $3 WHERE "
                                           "\"id\" = $4 RETURNING \"visits\", \"email\"",
                                           {25, 25, 23, 20},
                                           {"a@x.org", std::nullopt, int32('\4'), int64('\7')})));
    }
    SECTION("update with nothing to set reads the columns with SELECT") {
        LibpqFake::replies.push_back(rows({20}, {{int64('\3')}}));
        REQUIRE(storage.update(Counter{3, 0}, returning(&Counter::id)) == int64_t(3));
        REQUIRE(sentCalls() ==
                std::vector<LibpqProxy::Call>{
                    statement("SELECT \"id\" FROM \"counters\" WHERE \"id\" = $1", {20}, {int64('\3')})});
    }
    SECTION("remove: the deleted row, the ids before returning(...)") {
        LibpqFake::replies.push_back(rows({25}, {{std::string("a@x.org")}}));
        LibpqFake::replies.push_back(rows({23}, {}));
        REQUIRE(storage.remove<User>(7, returning(&User::email)) == std::string("a@x.org"));
        REQUIRE(storage.remove<Membership>(2, 1, returning(&Membership::groupId)) == std::nullopt);
        REQUIRE(sentCalls() ==
                std::vector<LibpqProxy::Call>{
                    statement("DELETE FROM \"users\" WHERE \"id\" = $1 RETURNING \"email\"", {20}, {int64('\7')}),
                    statement("DELETE FROM \"memberships\" WHERE \"user_id\" = $1 AND \"group_id\" = $2 RETURNING "
                              "\"group_id\"",
                              {23, 23},
                              {int32('\2'), int32('\1')})});
    }
    SECTION("remove_all: every deleted row") {
        LibpqFake::replies.push_back(rows({25, 23}, {{std::string("a"), int32('\1')}, {std::string("b"), int32('\2')}}));
        const std::vector<std::tuple<std::string, int32_t>> removed =
            storage.remove_all<Tag>(returning(&Tag::name, &Tag::uses));
        REQUIRE(removed == std::vector<std::tuple<std::string, int32_t>>{{"a", 1}, {"b", 2}});
        REQUIRE(sentStatements() == std::vector<std::string>{"DELETE FROM \"tags\" RETURNING \"name\", \"uses\""});
    }
    REQUIRE(LibpqFake::liveResults == 0);
}
