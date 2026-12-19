#include <catch2/catch_all.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <system_error>
#include <tuple>
#include <type_traits>
#include <utility>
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

    struct Counter {
        int64_t id = 0;
        int64_t twice = 0;
    };

    auto makePreparedStorage(libpq_api api = LibpqFake::make()) {
        return make_storage(
            "dbname=app",
            std::move(api),
            make_table<User>("users",
                             make_column("id", &User::id, primary_key(), identity()),
                             make_column("email", &User::email, unique()),
                             make_column("name", &User::name),
                             make_column("visits", &User::visits, default_value(0)),
                             make_column("department_id", &User::departmentId)),
            make_table<Department>("departments",
                                   make_column("id", &Department::id, primary_key(), identity()),
                                   make_column("name", &Department::name),
                                   make_column("budget", &Department::budget)),
            make_table<Counter>(
                "counters",
                make_column("id", &Counter::id, primary_key()),
                make_column("twice", &Counter::twice, generated_always_as(c(&Counter::id) * 2).stored())));
    }

    LibpqFake::Reply rows(std::vector<Oid> columnTypes, std::vector<std::vector<std::optional<std::string>>> values) {
        LibpqFake::Reply reply;
        reply.status = PGRES_TUPLES_OK;
        reply.columnTypes = std::move(columnTypes);
        reply.rows = std::move(values);
        return reply;
    }

    LibpqProxy::PQprepareCall prepared(std::string name, std::string sql, std::vector<Oid> types = {}) {
        return {LibpqFake::connection(), std::move(name), std::move(sql), std::move(types)};
    }

    LibpqProxy::PQexecPreparedCall executed(std::string name, std::vector<std::optional<std::string>> values = {}) {
        std::vector<int> formats(values.size(), 1);
        return {LibpqFake::connection(), std::move(name), std::move(values), std::move(formats), 1};
    }

    LibpqProxy::PQclosePreparedCall closed(std::string name) {
        return {LibpqFake::connection(), std::move(name)};
    }

    LibpqProxy::PQexecCall exec(std::string sql) {
        return {LibpqFake::connection(), std::move(sql)};
    }

    //  every PQexec, PQexecParams, PQprepare, PQexecPrepared and PQclosePrepared, in order
    std::vector<LibpqProxy::Call> sentCalls() {
        std::vector<LibpqProxy::Call> result;
        for (const LibpqProxy::Call &call : LibpqProxy::calls) {
            if (std::holds_alternative<LibpqProxy::PQexecParamsCall>(call) ||
                std::holds_alternative<LibpqProxy::PQexecCall>(call) ||
                std::holds_alternative<LibpqProxy::PQprepareCall>(call) ||
                std::holds_alternative<LibpqProxy::PQexecPreparedCall>(call) ||
                std::holds_alternative<LibpqProxy::PQclosePreparedCall>(call)) {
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

    const char *const usersColumns = "SELECT \"id\", \"email\", \"name\", \"visits\", \"department_id\" FROM \"users\"";

    LibpqFake::Reply userRows() {
        return rows({20, 25, 25, 23, 20},
                    {{int64('\x0b'), std::string("ann@example.com"), std::nullopt, int32('\2'), int64('\1')}});
    }

    auto isOrmError(orm_error_code code) {
        return Catch::Matchers::Predicate<std::system_error>([code](const std::system_error &error) {
            return error.code() == code;
        });
    }
}

TEST_CASE("prepare: PQprepare under psql_orm_<n>, execute: PQexecPrepared with the values as they are now") {
    LibpqFake::reset();
    auto storage = makePreparedStorage();
    storage.open();
    LibpqProxy::calls.clear();

    auto statement = storage.prepare(get_all<User>(where(c(&User::id) > 10)));
    const std::string sql = std::string(usersColumns) + " WHERE \"users\".\"id\" > $1";
    REQUIRE(statement.name() == "psql_orm_1");
    REQUIRE(statement.sql() == sql);
    REQUIRE(sentCalls() == std::vector<LibpqProxy::Call>{prepared("psql_orm_1", sql, {23})});
    REQUIRE(LibpqFake::liveResults == 0);

    LibpqProxy::calls.clear();
    LibpqFake::replies.push_back(userRows());
    const std::vector<User> users = storage.execute(statement);
    REQUIRE(users.size() == 1);
    REQUIRE(users[0].id == 11);
    REQUIRE(users[0].email == "ann@example.com");
    REQUIRE(sentCalls() == std::vector<LibpqProxy::Call>{executed("psql_orm_1", {int32('\x0a')})});

    STATIC_REQUIRE(std::is_same<decltype(get<0>(statement)), int &>::value);
    REQUIRE(get<0>(statement) == 10);
    get<0>(statement) = 20;
    LibpqProxy::calls.clear();
    LibpqFake::replies.push_back(rows({20, 25, 25, 23, 20}, {}));
    REQUIRE(storage.execute(statement).empty());
    REQUIRE(sentCalls() == std::vector<LibpqProxy::Call>{executed("psql_orm_1", {int32('\x14')})});

    LibpqProxy::calls.clear();
    auto second = storage.prepare(get_all<User>());
    REQUIRE(second.name() == "psql_orm_2");
    REQUIRE(sentCalls() == std::vector<LibpqProxy::Call>{prepared("psql_orm_2", usersColumns)});
    REQUIRE(LibpqFake::liveResults == 0);
}

TEST_CASE("prepare connects first, as every operation of the storage") {
    LibpqFake::reset();
    auto storage = makePreparedStorage();
    auto statement = storage.prepare(get_all<User>());
    REQUIRE(std::holds_alternative<LibpqProxy::PQconnectdbCall>(LibpqProxy::calls.front()));
    REQUIRE(sentCalls() == std::vector<LibpqProxy::Call>{prepared("psql_orm_1", usersColumns)});
}

TEST_CASE("get<N>(statement): the values in the order of the SQL text, whatever the order of the arguments") {
    LibpqFake::reset();
    auto storage = makePreparedStorage();
    storage.open();
    LibpqProxy::calls.clear();

    auto statement = storage.prepare(get_all<User>(limit(2, offset(4)),
                                                   order_by(c(&User::visits) * 3),
                                                   where(c(&User::email) == "a@x.org" && c(&User::visits) > 1)));
    REQUIRE(sentCalls() ==
            std::vector<LibpqProxy::Call>{prepared("psql_orm_1",
                                                   std::string(usersColumns) +
                                                       " WHERE (\"users\".\"email\" = $1) AND (\"users\".\"visits\" > "
                                                       "$2) ORDER BY \"users\".\"visits\" * $3 LIMIT $4 OFFSET $5",
                                                   {25, 23, 23, 20, 20})});
    STATIC_REQUIRE(std::is_same<decltype(get<0>(statement)), std::string &>::value);
    STATIC_REQUIRE(std::is_same<decltype(get<1>(statement)), int &>::value);
    STATIC_REQUIRE(std::is_same<decltype(get<2>(statement)), int &>::value);
    STATIC_REQUIRE(std::is_same<decltype(get<3>(statement)), int64_t &>::value);
    STATIC_REQUIRE(std::is_same<decltype(get<4>(statement)), int64_t &>::value);
    REQUIRE(get<0>(statement) == "a@x.org");
    REQUIRE(get<1>(statement) == 1);
    REQUIRE(get<2>(statement) == 3);
    REQUIRE(get<3>(statement) == 2);
    REQUIRE(get<4>(statement) == 4);

    get<0>(statement) = "b@x.org";
    get<4>(statement) = 6;
    const auto &constStatement = statement;
    STATIC_REQUIRE(std::is_same<decltype(get<4>(constStatement)), const int64_t &>::value);
    REQUIRE(get<4>(constStatement) == 6);

    LibpqProxy::calls.clear();
    LibpqFake::replies.push_back(rows({20, 25, 25, 23, 20}, {}));
    storage.execute(statement);
    REQUIRE(sentCalls() ==
            std::vector<LibpqProxy::Call>{
                executed("psql_orm_1", {"b@x.org", int32('\1'), int32('\3'), int64('\2'), int64('\6')})});
}

TEST_CASE("prepared get, insert, update, remove, remove_all, update_all and select return what the storage does") {
    LibpqFake::reset();
    auto storage = makePreparedStorage();
    storage.open();
    LibpqProxy::calls.clear();

    SECTION("get: the object of the ids, not_found without a row") {
        auto statement = storage.prepare(get<User>(11));
        STATIC_REQUIRE(std::is_same<decltype(get<0>(statement)), int &>::value);
        LibpqFake::replies.push_back(userRows());
        const User user = storage.execute(statement);
        REQUIRE(user.id == 11);
        get<0>(statement) = 12;
        LibpqFake::replies.push_back(rows({20, 25, 25, 23, 20}, {}));
        REQUIRE_THROWS_MATCHES(storage.execute(statement), std::system_error, isOrmError(orm_error_code::not_found));
        REQUIRE(sentCalls() ==
                std::vector<LibpqProxy::Call>{
                    prepared("psql_orm_1", std::string(usersColumns) + " WHERE \"id\" = $1", {20}),
                    executed("psql_orm_1", {int64('\x0b')}),
                    executed("psql_orm_1", {int64('\x0c')})});
    }
    SECTION("insert: the key the server gave; get<0> is the object") {
        auto statement = storage.prepare(insert(User{0, "ann@example.com", std::nullopt, 3, 1}));
        STATIC_REQUIRE(std::is_same<decltype(get<0>(statement)), User &>::value);
        STATIC_REQUIRE(std::is_same<decltype(storage.execute(statement)), int64_t>::value);
        LibpqFake::replies.push_back(rows({20}, {{int64('\7')}}));
        REQUIRE(storage.execute(statement) == 7);
        get<0>(statement).email = "bob@example.com";
        get<0>(statement).name = "Bob";
        LibpqFake::replies.push_back(rows({20}, {{int64('\x08')}}));
        REQUIRE(storage.execute(statement) == 8);
        REQUIRE(sentCalls() ==
                std::vector<LibpqProxy::Call>{
                    prepared("psql_orm_1",
                             "INSERT INTO \"users\" (\"email\", \"name\", \"visits\", \"department_id\") VALUES ($1, "
                             "$2, $3, $4) RETURNING \"id\"",
                             {25, 25, 23, 20}),
                    executed("psql_orm_1", {"ann@example.com", std::nullopt, int32('\3'), int64('\1')}),
                    executed("psql_orm_1", {"bob@example.com", "Bob", int32('\3'), int64('\1')})});
    }
    SECTION("update: get<0> is the object") {
        auto statement = storage.prepare(update(User{5, "ann@example.com", std::nullopt, 3, 1}));
        STATIC_REQUIRE(std::is_same<decltype(storage.execute(statement)), void>::value);
        storage.execute(statement);
        get<0>(statement).visits = 4;
        storage.execute(statement);
        REQUIRE(sentCalls() ==
                std::vector<LibpqProxy::Call>{
                    prepared("psql_orm_1",
                             "UPDATE \"users\" SET \"email\" = $1, \"name\" = $2, \"visits\" = $3, \"department_id\" = "
                             "$4 WHERE \"id\" = $5",
                             {25, 25, 23, 20, 20}),
                    executed("psql_orm_1", {"ann@example.com", std::nullopt, int32('\3'), int64('\1'), int64('\5')}),
                    executed("psql_orm_1", {"ann@example.com", std::nullopt, int32('\4'), int64('\1'), int64('\5')})});
    }
    SECTION("update with nothing to set: nothing is prepared or sent") {
        auto statement = storage.prepare(update(Counter{3, 0}));
        REQUIRE(statement.sql().empty());
        storage.execute(statement);
        REQUIRE(sentCalls().empty());
    }
    SECTION("remove: the ids") {
        auto statement = storage.prepare(remove<User>(7));
        storage.execute(statement);
        get<0>(statement) = 8;
        storage.execute(statement);
        REQUIRE(sentCalls() == std::vector<LibpqProxy::Call>{
                                   prepared("psql_orm_1", "DELETE FROM \"users\" WHERE \"id\" = $1", {20}),
                                   executed("psql_orm_1", {int64('\7')}),
                                   executed("psql_orm_1", {int64('\x08')})});
    }
    SECTION("remove_all and update_all: the values of SET, then those of WHERE") {
        auto removeAll = storage.prepare(remove_all<User>(where(c(&User::visits) == 0)));
        auto updateAll = storage.prepare(
            update_all(set(c(&User::visits) = c(&User::visits) + 1, c(&User::name) = "x"), where(c(&User::id) == 5)));
        STATIC_REQUIRE(std::is_same<decltype(get<1>(updateAll)), std::string &>::value);
        get<0>(updateAll) = 2;
        get<2>(updateAll) = 6;
        storage.execute(removeAll);
        storage.execute(updateAll);
        REQUIRE(sentCalls() ==
                std::vector<LibpqProxy::Call>{
                    prepared("psql_orm_1", "DELETE FROM \"users\" WHERE \"users\".\"visits\" = $1", {23}),
                    prepared("psql_orm_2",
                             "UPDATE \"users\" SET \"visits\" = \"users\".\"visits\" + $1, \"name\" = $2 WHERE "
                             "\"users\".\"id\" = $3",
                             {23, 25, 23}),
                    executed("psql_orm_1", {int32('\0')}),
                    executed("psql_orm_2", {int32('\2'), "x", int32('\6')})});
    }
    SECTION("select: the rows as storage.select reads them; values of the joins before WHERE") {
        auto statement = storage.prepare(select(columns(&User::id, &Department::name),
                                                where(c(&Department::budget) > 1000.0),
                                                limit(10),
                                                inner_join<Department>(on(c(&User::departmentId) == &Department::id &&
                                                                          c(&Department::name) != "R&D"))));
        STATIC_REQUIRE(std::is_same<decltype(get<0>(statement)), std::string &>::value);
        STATIC_REQUIRE(std::is_same<decltype(get<1>(statement)), double &>::value);
        STATIC_REQUIRE(std::is_same<decltype(get<2>(statement)), int64_t &>::value);
        STATIC_REQUIRE(std::is_same<decltype(storage.execute(statement)),
                                    std::vector<std::tuple<int64_t, std::string>>>::value);
        LibpqFake::replies.push_back(rows({20, 25}, {{int64('\1'), std::string("Sales")}}));
        REQUIRE(storage.execute(statement) == std::vector<std::tuple<int64_t, std::string>>{{1, "Sales"}});
        REQUIRE(sentCalls() ==
                std::vector<LibpqProxy::Call>{
                    prepared("psql_orm_1",
                             "SELECT \"users\".\"id\", \"departments\".\"name\" FROM \"users\" INNER JOIN "
                             "\"departments\" ON (\"users\".\"department_id\" = \"departments\".\"id\") AND "
                             "(\"departments\".\"name\" <> $1) WHERE \"departments\".\"budget\" > $2 LIMIT $3",
                             {25, 701, 20}),
                    executed("psql_orm_1", {"R&D", binary("\x40\x8f\x40\0\0\0\0\0"), int64('\x0a')})});
    }
    SECTION("select of one expression: a vector of its values") {
        auto statement = storage.prepare(select(&User::email, where(c(&User::visits) > 3)));
        LibpqFake::replies.push_back(rows({25}, {{std::string("ann@example.com")}}));
        REQUIRE(storage.execute(statement) == std::vector<std::string>{"ann@example.com"});
    }
    REQUIRE(LibpqFake::liveResults == 0);
}

TEST_CASE("a prepared statement is closed with PQclosePrepared when destroyed, in the session it was prepared in") {
    LibpqFake::reset();
    auto storage = makePreparedStorage();
    storage.open();
    LibpqProxy::calls.clear();

    SECTION("destroyed") {
        {
            auto statement = storage.prepare(get_all<User>());
        }
        REQUIRE(sentCalls() == std::vector<LibpqProxy::Call>{prepared("psql_orm_1", usersColumns),
                                                             closed("psql_orm_1")});
    }
    SECTION("destroyed in an aborted transaction: the server takes Close there too") {
        {
            auto statement = storage.prepare(get_all<User>());
            LibpqFake::transactionStatus = PQTRANS_INERROR;
        }
        REQUIRE(sentCalls() == std::vector<LibpqProxy::Call>{prepared("psql_orm_1", usersColumns),
                                                             closed("psql_orm_1")});
    }
    SECTION("moved: closed once, by the object it was moved to") {
        {
            auto statement = storage.prepare(get_all<User>());
            auto moved = std::move(statement);
            auto assigned = storage.prepare(get_all<User>());
            assigned = std::move(moved);
            REQUIRE(assigned.name() == "psql_orm_1");
            LibpqFake::replies.push_back(rows({20, 25, 25, 23, 20}, {}));
            storage.execute(assigned);
        }
        REQUIRE(sentCalls() == std::vector<LibpqProxy::Call>{prepared("psql_orm_1", usersColumns),
                                                             prepared("psql_orm_2", usersColumns),
                                                             closed("psql_orm_2"),
                                                             executed("psql_orm_1"),
                                                             closed("psql_orm_1")});
    }
    SECTION("after a reset the session is new: nothing to close") {
        {
            auto statement = storage.prepare(get_all<User>());
            storage.reset();
        }
        REQUIRE(sentCalls() == std::vector<LibpqProxy::Call>{prepared("psql_orm_1", usersColumns)});
    }
    SECTION("an update with nothing to set has nothing to close") {
        {
            auto statement = storage.prepare(update(Counter{3, 0}));
        }
        REQUIRE(sentCalls().empty());
    }
    REQUIRE(LibpqFake::liveResults == 0);
}

TEST_CASE("without PQclosePrepared a prepared statement is closed with DEALLOCATE, after an aborted transaction") {
    LibpqFake::reset();
    auto storage = makePreparedStorage(LibpqFake::makeWithoutClosePrepared());
    storage.open();
    LibpqProxy::calls.clear();

    SECTION("destroyed: DEALLOCATE at once") {
        {
            auto statement = storage.prepare(get_all<User>());
        }
        REQUIRE(sentCalls() == std::vector<LibpqProxy::Call>{prepared("psql_orm_1", usersColumns),
                                                             exec("DEALLOCATE \"psql_orm_1\"")});
    }
    SECTION("a list of in(std::vector) of another length: DEALLOCATE, then PQprepare of the new SQL") {
        auto statement = storage.prepare(get_all<User>(where(c(&User::id).in(std::vector<int64_t>{1}))));
        get<0>(statement) = {1, 2};
        LibpqFake::replies = {LibpqFake::Reply{}, LibpqFake::Reply{}, rows({20, 25, 25, 23, 20}, {})};
        storage.execute(statement);
        REQUIRE(sentCalls() ==
                std::vector<LibpqProxy::Call>{
                    prepared("psql_orm_1", std::string(usersColumns) + " WHERE \"users\".\"id\" IN ($1)", {20}),
                    exec("DEALLOCATE \"psql_orm_1\""),
                    prepared("psql_orm_1", std::string(usersColumns) + " WHERE \"users\".\"id\" IN ($1, $2)", {20, 20}),
                    executed("psql_orm_1", {int64('\1'), int64('\2')})});
    }
    SECTION("destroyed in an aborted transaction: DEALLOCATE on the next operation after ROLLBACK") {
        LibpqFake::Reply begin;
        begin.transactionStatus = PQTRANS_INTRANS;
        LibpqFake::replies = {begin};
        storage.begin_transaction();
        {
            auto first = storage.prepare(get_all<User>());
            auto second = storage.prepare(get_all<Department>());
            LibpqFake::transactionStatus = PQTRANS_INERROR;
        }
        LibpqFake::Reply rollback;
        rollback.transactionStatus = PQTRANS_IDLE;
        LibpqFake::replies = {rollback};
        storage.rollback();
        const auto departmentsColumns = "SELECT \"id\", \"name\", \"budget\" FROM \"departments\"";
        REQUIRE(sentCalls() == std::vector<LibpqProxy::Call>{exec("BEGIN"),
                                                             prepared("psql_orm_1", usersColumns),
                                                             prepared("psql_orm_2", departmentsColumns),
                                                             exec("ROLLBACK")});
        LibpqProxy::calls.clear();
        storage.begin_transaction();
        storage.rollback();
        REQUIRE(sentCalls() == std::vector<LibpqProxy::Call>{exec("DEALLOCATE \"psql_orm_2\""),
                                                             exec("DEALLOCATE \"psql_orm_1\""),
                                                             exec("BEGIN"),
                                                             exec("ROLLBACK")});
    }
    SECTION("destroyed in an aborted transaction, then a new session: nothing to close") {
        LibpqFake::transactionStatus = PQTRANS_INERROR;
        {
            auto statement = storage.prepare(get_all<User>());
        }
        storage.reset();
        storage.begin_transaction();
        REQUIRE(sentCalls() == std::vector<LibpqProxy::Call>{prepared("psql_orm_1", usersColumns), exec("BEGIN")});
    }
    REQUIRE(LibpqFake::liveResults == 0);
}

TEST_CASE("a prepared statement outlives its storage and a move of it") {
    LibpqFake::reset();
    SECTION("the storage destroyed first: the connection is closed, nothing is sent") {
        std::optional<decltype(makePreparedStorage())> storage(makePreparedStorage());
        {
            auto statement = storage->prepare(get_all<User>());
            storage.reset();
            LibpqProxy::calls.clear();
        }
        REQUIRE(LibpqProxy::calls.empty());
    }
    SECTION("the storage moved: the statement runs on it and is closed through it") {
        auto storage = makePreparedStorage();
        auto statement = storage.prepare(get_all<User>());
        auto moved = std::move(storage);
        LibpqProxy::calls.clear();
        LibpqFake::replies.push_back(rows({20, 25, 25, 23, 20}, {}));
        moved.execute(statement);
        {
            auto closing = std::move(statement);
        }
        REQUIRE(sentCalls() == std::vector<LibpqProxy::Call>{executed("psql_orm_1"), closed("psql_orm_1")});
    }
}

TEST_CASE("execute prepares the statement again after a reconnect, or when its SQL changed with its values") {
    LibpqFake::reset();
    auto storage = makePreparedStorage();
    storage.open();
    LibpqProxy::calls.clear();

    SECTION("reset: a new session, PQprepare under the same name before PQexecPrepared") {
        auto statement = storage.prepare(get<User>(11));
        storage.reset();
        LibpqProxy::calls.clear();
        LibpqFake::replies = {LibpqFake::Reply{}, userRows(), userRows()};
        storage.execute(statement);
        storage.execute(statement);
        const auto sql = std::string(usersColumns) + " WHERE \"id\" = $1";
        REQUIRE(sentCalls() == std::vector<LibpqProxy::Call>{prepared("psql_orm_1", sql, {20}),
                                                             executed("psql_orm_1", {int64('\x0b')}),
                                                             executed("psql_orm_1", {int64('\x0b')})});
    }
    SECTION("a list of in(std::vector) of another length: PQclosePrepared, then PQprepare of the new SQL") {
        auto statement = storage.prepare(get_all<User>(where(c(&User::id).in(std::vector<int64_t>{1, 2}))));
        STATIC_REQUIRE(std::is_same<decltype(get<0>(statement)), std::vector<int64_t> &>::value);
        get<0>(statement) = {1, 2, 3};
        LibpqFake::replies = {LibpqFake::Reply{}, LibpqFake::Reply{}, rows({20, 25, 25, 23, 20}, {})};
        storage.execute(statement);
        REQUIRE(statement.sql() == std::string(usersColumns) + " WHERE \"users\".\"id\" IN ($1, $2, $3)");
        REQUIRE(sentCalls() ==
                std::vector<LibpqProxy::Call>{
                    prepared("psql_orm_1", std::string(usersColumns) + " WHERE \"users\".\"id\" IN ($1, $2)", {20, 20}),
                    closed("psql_orm_1"),
                    prepared("psql_orm_1",
                             std::string(usersColumns) + " WHERE \"users\".\"id\" IN ($1, $2, $3)",
                             {20, 20, 20}),
                    executed("psql_orm_1", {int64('\1'), int64('\2'), int64('\3')})});
    }
    REQUIRE(LibpqFake::liveResults == 0);
}

TEST_CASE("prepare and execute report errors as every operation does") {
    LibpqFake::reset();
    auto storage = makePreparedStorage();
    storage.open();
    LibpqProxy::calls.clear();

    SECTION("PQprepare refused: pg_error, nothing to close") {
        LibpqFake::Reply error;
        error.status = PGRES_FATAL_ERROR;
        error.errorFields = {{PG_DIAG_SQLSTATE, "42P01"}, {PG_DIAG_MESSAGE_PRIMARY, "relation \"users\" does not exist"}};
        LibpqFake::replies.push_back(error);
        REQUIRE_THROWS_AS(storage.prepare(get_all<User>()), pg_error);
        REQUIRE(sentCalls() == std::vector<LibpqProxy::Call>{prepared("psql_orm_1", usersColumns)});
    }
    SECTION("a statement of another storage: nothing is sent") {
        auto statement = storage.prepare(get_all<User>());
        auto other = makePreparedStorage();
        other.open();
        LibpqProxy::calls.clear();
        REQUIRE_THROWS_MATCHES(other.execute(statement),
                               std::system_error,
                               isOrmError(orm_error_code::statement_of_another_storage));
        REQUIRE(sentCalls().empty());
    }
    REQUIRE(LibpqFake::liveResults == 0);
}
