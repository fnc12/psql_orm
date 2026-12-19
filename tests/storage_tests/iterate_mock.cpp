#include <catch2/catch_all.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

#include "LibpqFake.hpp"
#include "LibpqProxy.hpp"
#include "psql_orm.hpp"

using namespace psql_orm;

namespace {
    struct User {
        int64_t id = 0;
        std::string email;
        int32_t visits = 0;
    };

    auto makeIterateStorage(libpq_api api = LibpqFake::makeWithoutChunkedRows()) {
        return make_storage("dbname=app",
                            std::move(api),
                            make_table<User>("users",
                                             make_column("id", &User::id, primary_key(), identity()),
                                             make_column("email", &User::email),
                                             make_column("visits", &User::visits)));
    }

    std::string int32(char last) {
        return std::string(3, '\0') + last;
    }

    std::string int64(char last) {
        return std::string(7, '\0') + last;
    }

    //  a result of the stream: `status` with the users rows `ids`, each `<id>@example.com` with `id` visits
    LibpqFake::Reply usersResult(ExecStatusType status, std::vector<char> ids) {
        LibpqFake::Reply reply;
        reply.status = status;
        reply.columnTypes = {20, 25, 23};
        for (const char id : ids) {
            reply.rows.push_back({int64(id), std::to_string(int(id)) + "@example.com", int32(id)});
        }
        return reply;
    }

    LibpqFake::Reply serverError(std::string sqlstate, std::string message) {
        LibpqFake::Reply reply;
        reply.status = PGRES_FATAL_ERROR;
        reply.errorFields[PG_DIAG_SQLSTATE] = std::move(sqlstate);
        reply.errorFields[PG_DIAG_MESSAGE_PRIMARY] = std::move(message);
        return reply;
    }

    const char *const usersSql = "SELECT \"id\", \"email\", \"visits\" FROM \"users\"";

    LibpqProxy::PQsendQueryParamsCall sent(std::string sql, std::vector<Oid> types = {},
                                           std::vector<std::optional<std::string>> values = {}) {
        std::vector<int> formats(values.size(), 1);
        return {LibpqFake::connection(), std::move(sql), std::move(types), std::move(values), std::move(formats), 1};
    }

    LibpqProxy::PQexecParamsCall executed(std::string sql) {
        return {LibpqFake::connection(), std::move(sql), {}, {}, {}, 1};
    }

    LibpqProxy::PQsetSingleRowModeCall singleRowMode() {
        return {LibpqFake::connection()};
    }

    LibpqProxy::PQgetResultCall getResult() {
        return {LibpqFake::connection()};
    }

    //  the calls that send something or take a result of the connection, in order
    std::vector<LibpqProxy::Call> connectionCalls() {
        std::vector<LibpqProxy::Call> result;
        for (const LibpqProxy::Call &call : LibpqProxy::calls) {
            if (std::holds_alternative<LibpqProxy::PQsendQueryParamsCall>(call) ||
                std::holds_alternative<LibpqProxy::PQsetSingleRowModeCall>(call) ||
                std::holds_alternative<LibpqProxy::PQsetChunkedRowsModeCall>(call) ||
                std::holds_alternative<LibpqProxy::PQgetResultCall>(call) ||
                std::holds_alternative<LibpqProxy::PQexecParamsCall>(call) ||
                std::holds_alternative<LibpqProxy::PQexecCall>(call) ||
                std::holds_alternative<LibpqProxy::PQprepareCall>(call) ||
                std::holds_alternative<LibpqProxy::PQclosePreparedCall>(call)) {
                result.push_back(call);
            }
        }
        return result;
    }

    std::vector<int64_t> ids(const std::vector<User> &users) {
        std::vector<int64_t> result;
        for (const User &user : users) {
            result.push_back(user.id);
        }
        return result;
    }

    auto isOrmError(orm_error_code code) {
        return Catch::Matchers::Predicate<std::system_error>([code](const std::system_error &error) {
            return error.code() == code;
        });
    }

    LibpqProxy::PQexecCall execCall(std::string sql) {
        return {LibpqFake::connection(), std::move(sql)};
    }

    LibpqFake::Reply statusReply(PGTransactionStatusType transactionStatus) {
        LibpqFake::Reply reply;
        reply.transactionStatus = transactionStatus;
        return reply;
    }

    //  PQgetResult returns nullptr, the end of the results, while replies to the queries after it are queued
    LibpqFake::Reply endOfResults() {
        LibpqFake::Reply reply;
        reply.noResult = true;
        return reply;
    }

    //  the connection takes queries again: get_all sends its PQexecParams
    template<class S>
    void requireConnectionReady(S &storage) {
        LibpqProxy::calls.clear();
        LibpqFake::replies.push_back(usersResult(PGRES_TUPLES_OK, {}));
        REQUIRE(storage.template get_all<User>().empty());
        REQUIRE(connectionCalls() == std::vector<LibpqProxy::Call>{executed(usersSql)});
    }
}

TEST_CASE("iterate: PQsendQueryParams, single-row mode without libpq 17, one PQgetResult per row") {
    LibpqFake::reset();
    auto storage = makeIterateStorage();
    storage.open();
    LibpqProxy::calls.clear();

    LibpqFake::replies.push_back(usersResult(PGRES_SINGLE_TUPLE, {11}));
    LibpqFake::replies.push_back(usersResult(PGRES_SINGLE_TUPLE, {12}));
    LibpqFake::replies.push_back(usersResult(PGRES_TUPLES_OK, {}));
    std::vector<User> users;
    for (const User &user : storage.iterate<User>(where(c(&User::visits) > 10))) {
        users.push_back(user);
    }
    REQUIRE(ids(users) == std::vector<int64_t>{11, 12});
    REQUIRE(users[1].email == "12@example.com");
    REQUIRE(users[1].visits == 12);
    REQUIRE(connectionCalls() ==
            std::vector<LibpqProxy::Call>{sent(std::string(usersSql) + " WHERE \"users\".\"visits\" > $1",
                                               {23},
                                               {int32('\x0a')}),
                                          singleRowMode(),
                                          getResult(),
                                          getResult(),
                                          getResult(),
                                          getResult()});
    REQUIRE(LibpqFake::liveResults == 0);
    requireConnectionReady(storage);
}

TEST_CASE("iterate: the conditions of get_all, no rows") {
    LibpqFake::reset();
    auto storage = makeIterateStorage();
    storage.open();
    LibpqProxy::calls.clear();

    LibpqFake::replies.push_back(usersResult(PGRES_TUPLES_OK, {}));
    auto view = storage.iterate<User>(where(c(&User::email) == "a"), order_by(&User::id).desc(), limit(5));
    REQUIRE(LibpqProxy::calls.empty());
    REQUIRE(view.begin() == view.end());
    REQUIRE(connectionCalls() ==
            std::vector<LibpqProxy::Call>{
                sent(std::string(usersSql) +
                         " WHERE \"users\".\"email\" = $1 ORDER BY \"users\".\"id\" DESC LIMIT $2",
                     {25, 20},
                     {std::string("a"), int64('\5')}),
                singleRowMode(),
                getResult(),
                getResult()});
    REQUIRE(LibpqFake::liveResults == 0);
}

#ifdef LIBPQ_HAS_CHUNK_MODE
TEST_CASE("iterate: chunked rows mode with libpq 17") {
    LibpqFake::reset();
    auto storage = makeIterateStorage(LibpqFake::make());
    storage.open();
    LibpqProxy::calls.clear();

    LibpqFake::replies.push_back(usersResult(PGRES_TUPLES_CHUNK, {1, 2}));
    LibpqFake::replies.push_back(usersResult(PGRES_TUPLES_CHUNK, {3}));
    LibpqFake::replies.push_back(usersResult(PGRES_TUPLES_OK, {}));
    std::vector<User> users;
    for (const User &user : storage.iterate<User>()) {
        users.push_back(user);
    }
    REQUIRE(ids(users) == std::vector<int64_t>{1, 2, 3});
    REQUIRE(connectionCalls() == std::vector<LibpqProxy::Call>{sent(usersSql),
                                                               LibpqProxy::PQsetChunkedRowsModeCall{
                                                                   LibpqFake::connection(), 256},
                                                               getResult(),
                                                               getResult(),
                                                               getResult(),
                                                               getResult()});
    REQUIRE(LibpqFake::liveResults == 0);
    requireConnectionReady(storage);
}
#endif

TEST_CASE("iterate: a result with all the rows, when libpq did not take the row mode") {
    LibpqFake::reset();
    auto storage = makeIterateStorage();
    storage.open();

    LibpqFake::replies.push_back(usersResult(PGRES_TUPLES_OK, {4, 5, 6}));
    std::vector<User> users;
    for (const User &user : storage.iterate<User>()) {
        users.push_back(user);
    }
    REQUIRE(ids(users) == std::vector<int64_t>{4, 5, 6});
    REQUIRE(LibpqFake::liveResults == 0);
}

TEST_CASE("iterate: the connection is busy until the last row, connection_busy for every other query") {
    LibpqFake::reset();
    auto storage = makeIterateStorage();
    storage.open();
    LibpqProxy::calls.clear();

    LibpqFake::replies.push_back(usersResult(PGRES_SINGLE_TUPLE, {1}));
    LibpqFake::replies.push_back(usersResult(PGRES_TUPLES_OK, {}));
    auto view = storage.iterate<User>();
    int rows = 0;
    for (auto it = view.begin(); it != view.end(); ++it) {
        ++rows;
        REQUIRE_THROWS_MATCHES(storage.get_all<User>(), std::system_error,
                               isOrmError(orm_error_code::connection_busy));
        REQUIRE_THROWS_MATCHES(storage.insert(User{0, "b", 1}), std::system_error,
                               isOrmError(orm_error_code::connection_busy));
        REQUIRE_THROWS_MATCHES(storage.transaction([] { return true; }), std::system_error,
                               isOrmError(orm_error_code::connection_busy));
        REQUIRE_THROWS_MATCHES(storage.commit(), std::system_error, isOrmError(orm_error_code::connection_busy));
        REQUIRE_THROWS_MATCHES(storage.reset(), std::system_error, isOrmError(orm_error_code::connection_busy));
        REQUIRE_THROWS_MATCHES(storage.prepare(get_all<User>()), std::system_error,
                               isOrmError(orm_error_code::connection_busy));
        REQUIRE_THROWS_MATCHES(view.begin(), std::system_error, isOrmError(orm_error_code::connection_busy));
        REQUIRE_THROWS_MATCHES(storage.iterate<User>().begin(), std::system_error,
                               isOrmError(orm_error_code::connection_busy));
        REQUIRE(storage.is_open());
    }
    REQUIRE(rows == 1);
    REQUIRE(connectionCalls() ==
            std::vector<LibpqProxy::Call>{sent(usersSql), singleRowMode(), getResult(), getResult(), getResult()});
    requireConnectionReady(storage);
}

TEST_CASE("iterate: leaving the loop early reads and drops the results left") {
    LibpqFake::reset();
    auto storage = makeIterateStorage();
    storage.open();
    LibpqProxy::calls.clear();

    LibpqFake::replies.push_back(usersResult(PGRES_SINGLE_TUPLE, {1}));
    LibpqFake::replies.push_back(usersResult(PGRES_SINGLE_TUPLE, {2}));
    LibpqFake::replies.push_back(usersResult(PGRES_SINGLE_TUPLE, {3}));
    LibpqFake::replies.push_back(usersResult(PGRES_TUPLES_OK, {}));
    std::vector<User> users;
    for (const User &user : storage.iterate<User>()) {
        users.push_back(user);
        break;
    }
    REQUIRE(ids(users) == std::vector<int64_t>{1});
    REQUIRE(connectionCalls() == std::vector<LibpqProxy::Call>{sent(usersSql),
                                                               singleRowMode(),
                                                               getResult(),
                                                               getResult(),
                                                               getResult(),
                                                               getResult(),
                                                               getResult()});
    REQUIRE(LibpqFake::replies.empty());
    REQUIRE(LibpqFake::liveResults == 0);
    requireConnectionReady(storage);
}

TEST_CASE("iterate: an error of the server after some rows, pg_error from the increment") {
    LibpqFake::reset();
    auto storage = makeIterateStorage();
    storage.open();
    LibpqProxy::calls.clear();

    LibpqFake::replies.push_back(usersResult(PGRES_SINGLE_TUPLE, {1}));
    LibpqFake::replies.push_back(serverError("22012", "division by zero"));
    auto view = storage.iterate<User>();
    auto it = view.begin();
    REQUIRE((*it).id == 1);
    REQUIRE_THROWS_MATCHES(++it, pg_error, Catch::Matchers::Predicate<pg_error>([](const pg_error &error) {
                               return error.code() == sqlstate::division_by_zero &&
                                      std::string(error.what()) == "division by zero";
                           }));
    REQUIRE(it == view.end());
    REQUIRE(connectionCalls() ==
            std::vector<LibpqProxy::Call>{sent(usersSql), singleRowMode(), getResult(), getResult(), getResult()});
    REQUIRE(LibpqFake::liveResults == 0);
    requireConnectionReady(storage);
}

TEST_CASE("iterate: an error of the server before the first row, pg_error from begin()") {
    LibpqFake::reset();
    auto storage = makeIterateStorage();
    storage.open();

    LibpqFake::replies.push_back(serverError("42P01", "relation \"users\" does not exist"));
    auto view = storage.iterate<User>();
    REQUIRE_THROWS_MATCHES(view.begin(), pg_error, Catch::Matchers::Predicate<pg_error>([](const pg_error &error) {
                               return error.code() == sqlstate::undefined_table;
                           }));
    REQUIRE(LibpqFake::liveResults == 0);
    requireConnectionReady(storage);
}

TEST_CASE("iterate: a connection lost in the middle of the rows, connection_error") {
    LibpqFake::reset();
    auto storage = makeIterateStorage();
    storage.open();

    LibpqFake::replies.push_back(usersResult(PGRES_SINGLE_TUPLE, {1}));
    LibpqFake::Reply lost;
    lost.status = PGRES_FATAL_ERROR;
    lost.losesConnection = true;
    LibpqFake::replies.push_back(lost);
    LibpqFake::errorMessage = "server closed the connection unexpectedly\n";
    auto view = storage.iterate<User>();
    auto it = view.begin();
    REQUIRE_THROWS_MATCHES(++it, connection_error,
                           Catch::Matchers::Message("server closed the connection unexpectedly"));
    REQUIRE(it == view.end());
    REQUIRE(LibpqFake::liveResults == 0);
    REQUIRE_FALSE(storage.is_open());
}

TEST_CASE("iterate: a query libpq cannot send, connection_error, the connection is not busy") {
    LibpqFake::reset();
    auto storage = makeIterateStorage();
    storage.open();
    LibpqProxy::calls.clear();

    LibpqFake::sendQueryResult = 0;
    LibpqFake::errorMessage = "no connection to the server\n";
    auto view = storage.iterate<User>();
    REQUIRE_THROWS_MATCHES(view.begin(), connection_error, Catch::Matchers::Message("no connection to the server"));
    REQUIRE(connectionCalls() == std::vector<LibpqProxy::Call>{sent(usersSql)});
    LibpqFake::sendQueryResult = 1;
    requireConnectionReady(storage);
}

TEST_CASE("iterate: the columns are checked, column_count_mismatch drops the results left") {
    LibpqFake::reset();
    auto storage = makeIterateStorage();
    storage.open();
    LibpqProxy::calls.clear();

    LibpqFake::Reply twoColumns;
    twoColumns.status = PGRES_SINGLE_TUPLE;
    twoColumns.columnTypes = {20, 25};
    twoColumns.rows = {{int64('\1'), std::string("a")}};
    LibpqFake::replies.push_back(twoColumns);
    LibpqFake::replies.push_back(usersResult(PGRES_TUPLES_OK, {}));
    auto view = storage.iterate<User>();
    REQUIRE_THROWS_MATCHES(view.begin(), std::system_error, isOrmError(orm_error_code::column_count_mismatch));
    REQUIRE(connectionCalls() ==
            std::vector<LibpqProxy::Call>{sent(usersSql), singleRowMode(), getResult(), getResult(), getResult()});
    REQUIRE(LibpqFake::liveResults == 0);
    requireConnectionReady(storage);
}

TEST_CASE("iterate: copies of an iterator share its stream, the end iterator is not dereferenced") {
    LibpqFake::reset();
    auto storage = makeIterateStorage();
    storage.open();

    LibpqFake::replies.push_back(usersResult(PGRES_SINGLE_TUPLE, {7}));
    LibpqFake::replies.push_back(usersResult(PGRES_SINGLE_TUPLE, {8}));
    LibpqFake::replies.push_back(usersResult(PGRES_TUPLES_OK, {}));
    auto view = storage.iterate<User>();
    REQUIRE_THROWS_MATCHES(*view.end(), std::system_error,
                           isOrmError(orm_error_code::trying_to_dereference_null_iterator));
    auto it = view.begin();
    auto copy = it++;
    REQUIRE((*copy).id == 7);
    REQUIRE((*it).id == 8);
    REQUIRE(copy != it);
    ++it;
    REQUIRE(it == view.end());
    REQUIRE(LibpqFake::liveResults == 0);
}

TEST_CASE("iterate: an iterator kept after the view, the connection is busy until it is destroyed") {
    LibpqFake::reset();
    auto storage = makeIterateStorage();
    storage.open();
    LibpqProxy::calls.clear();

    LibpqFake::replies.push_back(usersResult(PGRES_SINGLE_TUPLE, {1}));
    LibpqFake::replies.push_back(usersResult(PGRES_TUPLES_OK, {}));
    {
        auto it = storage.iterate<User>().begin();
        REQUIRE((*it).id == 1);
        REQUIRE_THROWS_MATCHES(storage.get_all<User>(), std::system_error,
                               isOrmError(orm_error_code::connection_busy));
    }
    REQUIRE(connectionCalls() ==
            std::vector<LibpqProxy::Call>{sent(usersSql), singleRowMode(), getResult(), getResult(), getResult()});
    requireConnectionReady(storage);
}

TEST_CASE("iterate: a prepared statement destroyed during an iteration is closed after it") {
    LibpqFake::reset();
    auto storage = makeIterateStorage(LibpqFake::makeWithoutChunkedRows());
    storage.open();
    std::optional<decltype(storage.prepare(get_all<User>()))> statement;
    statement.emplace(storage.prepare(get_all<User>()));
    LibpqProxy::calls.clear();

    LibpqFake::replies.push_back(usersResult(PGRES_SINGLE_TUPLE, {1}));
    LibpqFake::replies.push_back(usersResult(PGRES_TUPLES_OK, {}));
    for (const User &user : storage.iterate<User>()) {
        REQUIRE(user.id == 1);
        statement.reset();
    }
    LibpqFake::replies.push_back(LibpqFake::Reply{});
    LibpqFake::replies.push_back(usersResult(PGRES_TUPLES_OK, {}));
    REQUIRE(storage.get_all<User>().empty());
    REQUIRE(connectionCalls() ==
            std::vector<LibpqProxy::Call>{sent(usersSql),
                                          singleRowMode(),
                                          getResult(),
                                          getResult(),
                                          getResult(),
                                          LibpqProxy::PQexecCall{LibpqFake::connection(),
                                                                 "DEALLOCATE \"psql_orm_1\""},
                                          executed(usersSql)});
}

//  single-row mode: every increment fetches and sees the closed connection. In chunked rows mode an increment inside
//  the chunk read already does not fetch, and the iterator must not outlive the storage (README)
TEST_CASE("iterate: the storage destroyed during an iteration, connection_error from the increment that fetches") {
    LibpqFake::reset();
    std::optional<decltype(makeIterateStorage())> storage;
    storage.emplace(makeIterateStorage());
    storage->open();

    LibpqFake::replies.push_back(usersResult(PGRES_SINGLE_TUPLE, {1}));
    LibpqFake::replies.push_back(usersResult(PGRES_TUPLES_OK, {}));
    auto it = storage->iterate<User>().begin();
    storage.reset();
    LibpqProxy::calls.clear();
    REQUIRE_THROWS_MATCHES(++it, connection_error,
                           Catch::Matchers::Message("connection of the iteration is closed"));
    REQUIRE(connectionCalls().empty());
    REQUIRE(LibpqFake::liveResults == 0);
}

TEST_CASE("iterate: commit() and rollback() of a transaction guard during the loop, connection_busy, the guard stays "
          "active") {
    LibpqFake::reset();
    auto storage = makeIterateStorage();
    storage.open();
    LibpqFake::replies.push_back(statusReply(PQTRANS_INTRANS));
    std::optional<decltype(storage.transaction_guard())> guard;
    guard.emplace(storage.transaction_guard());
    LibpqProxy::calls.clear();

    LibpqFake::replies.push_back(usersResult(PGRES_SINGLE_TUPLE, {1}));
    LibpqFake::replies.push_back(usersResult(PGRES_TUPLES_OK, {}));
    {
        auto it = storage.iterate<User>().begin();
        REQUIRE((*it).id == 1);
        REQUIRE_THROWS_MATCHES(guard->commit(), std::system_error, isOrmError(orm_error_code::connection_busy));
        REQUIRE(guard->is_active());
        REQUIRE_THROWS_MATCHES(guard->rollback(), std::system_error, isOrmError(orm_error_code::connection_busy));
        REQUIRE(guard->is_active());
    }
    REQUIRE(connectionCalls() ==
            std::vector<LibpqProxy::Call>{sent(usersSql), singleRowMode(), getResult(), getResult(), getResult()});

    LibpqProxy::calls.clear();
    LibpqFake::replies.push_back(statusReply(PQTRANS_IDLE));
    guard.reset();
    REQUIRE(connectionCalls() == std::vector<LibpqProxy::Call>{execCall("ROLLBACK")});
    REQUIRE(LibpqFake::transactionStatus == PQTRANS_IDLE);
    requireConnectionReady(storage);
}

TEST_CASE("iterate: rollback() of a transaction guard after the loop that it failed in") {
    LibpqFake::reset();
    auto storage = makeIterateStorage();
    storage.open();
    LibpqFake::replies.push_back(statusReply(PQTRANS_INTRANS));
    auto guard = storage.transaction_guard();
    LibpqProxy::calls.clear();

    LibpqFake::replies.push_back(usersResult(PGRES_SINGLE_TUPLE, {1}));
    LibpqFake::replies.push_back(usersResult(PGRES_SINGLE_TUPLE, {2}));
    LibpqFake::replies.push_back(usersResult(PGRES_TUPLES_OK, {}));
    LibpqFake::replies.push_back(endOfResults());
    LibpqFake::replies.push_back(statusReply(PQTRANS_IDLE));
    for (const User &user : storage.iterate<User>()) {
        REQUIRE(user.id == 1);
        REQUIRE_THROWS_MATCHES(guard.rollback(), std::system_error, isOrmError(orm_error_code::connection_busy));
        break;
    }
    REQUIRE(guard.is_active());
    guard.rollback();
    REQUIRE_FALSE(guard.is_active());
    REQUIRE(connectionCalls() == std::vector<LibpqProxy::Call>{sent(usersSql),
                                                               singleRowMode(),
                                                               getResult(),
                                                               getResult(),
                                                               getResult(),
                                                               getResult(),
                                                               execCall("ROLLBACK")});
    REQUIRE(LibpqFake::transactionStatus == PQTRANS_IDLE);
}

TEST_CASE("iterate: a transaction guard destroyed during the loop, the iteration rolls back when it ends") {
    LibpqFake::reset();
    auto storage = makeIterateStorage();
    storage.open();
    LibpqFake::replies.push_back(statusReply(PQTRANS_INTRANS));
    std::optional<decltype(storage.transaction_guard())> guard;
    guard.emplace(storage.transaction_guard());
    LibpqProxy::calls.clear();

    LibpqFake::replies.push_back(usersResult(PGRES_SINGLE_TUPLE, {1}));
    LibpqFake::replies.push_back(usersResult(PGRES_TUPLES_OK, {}));
    LibpqFake::replies.push_back(endOfResults());
    LibpqFake::replies.push_back(statusReply(PQTRANS_IDLE));
    for (const User &user : storage.iterate<User>()) {
        REQUIRE(user.id == 1);
        guard.reset();
        REQUIRE(connectionCalls() == std::vector<LibpqProxy::Call>{sent(usersSql), singleRowMode(), getResult()});
    }
    REQUIRE(connectionCalls() == std::vector<LibpqProxy::Call>{sent(usersSql),
                                                               singleRowMode(),
                                                               getResult(),
                                                               getResult(),
                                                               getResult(),
                                                               execCall("ROLLBACK")});
    REQUIRE(LibpqFake::transactionStatus == PQTRANS_IDLE);
    requireConnectionReady(storage);
}

TEST_CASE("iterate: a savepoint guard destroyed during the loop, the outer transaction commits after it") {
    LibpqFake::reset();
    auto storage = makeIterateStorage();
    storage.open();
    LibpqFake::replies.push_back(statusReply(PQTRANS_INTRANS));
    auto outer = storage.transaction_guard();
    std::optional<decltype(storage.transaction_guard())> savepoint;
    savepoint.emplace(storage.transaction_guard());
    LibpqProxy::calls.clear();

    LibpqFake::replies.push_back(usersResult(PGRES_SINGLE_TUPLE, {1}));
    LibpqFake::replies.push_back(usersResult(PGRES_TUPLES_OK, {}));
    for (const User &user : storage.iterate<User>()) {
        REQUIRE(user.id == 1);
        savepoint.reset();
    }
    LibpqFake::replies.push_back(statusReply(PQTRANS_IDLE));
    outer.commit();
    REQUIRE(connectionCalls() ==
            std::vector<LibpqProxy::Call>{sent(usersSql),
                                          singleRowMode(),
                                          getResult(),
                                          getResult(),
                                          getResult(),
                                          execCall("ROLLBACK TO SAVEPOINT \"psql_orm_transaction\""),
                                          execCall("RELEASE SAVEPOINT \"psql_orm_transaction\""),
                                          execCall("COMMIT")});
    REQUIRE(LibpqFake::transactionStatus == PQTRANS_IDLE);
}

TEST_CASE("iterate: transaction(f) with an iterator kept after f, connection_busy, rolled back when the iterator "
          "is destroyed") {
    LibpqFake::reset();
    auto storage = makeIterateStorage();
    storage.open();
    LibpqProxy::calls.clear();

    std::optional<decltype(storage.iterate<User>().begin())> kept;
    LibpqFake::replies.push_back(statusReply(PQTRANS_INTRANS));
    LibpqFake::replies.push_back(usersResult(PGRES_SINGLE_TUPLE, {1}));
    REQUIRE_THROWS_MATCHES(storage.transaction([&] {
        kept.emplace(storage.iterate<User>().begin());
        return true;
    }),
                           std::system_error,
                           isOrmError(orm_error_code::connection_busy));
    REQUIRE(connectionCalls() ==
            std::vector<LibpqProxy::Call>{execCall("BEGIN"), sent(usersSql), singleRowMode(), getResult()});

    LibpqProxy::calls.clear();
    LibpqFake::replies.push_back(usersResult(PGRES_TUPLES_OK, {}));
    LibpqFake::replies.push_back(endOfResults());
    LibpqFake::replies.push_back(statusReply(PQTRANS_IDLE));
    kept.reset();
    REQUIRE(connectionCalls() == std::vector<LibpqProxy::Call>{getResult(), getResult(), execCall("ROLLBACK")});
    REQUIRE(LibpqFake::transactionStatus == PQTRANS_IDLE);
    requireConnectionReady(storage);
}

TEST_CASE("iterate: an iterator of an iteration over, destroyed during the next one, leaves it busy") {
    LibpqFake::reset();
    auto storage = makeIterateStorage();
    storage.open();

    LibpqFake::replies.push_back(usersResult(PGRES_SINGLE_TUPLE, {1}));
    LibpqFake::replies.push_back(usersResult(PGRES_TUPLES_OK, {}));
    auto view = storage.iterate<User>();
    auto first = view.begin();
    //  a copy shares the stream and keeps it after the first reaches the end
    std::optional<decltype(first)> over;
    over.emplace(first);
    ++first;
    REQUIRE(first == view.end());
    LibpqProxy::calls.clear();

    LibpqFake::replies.push_back(usersResult(PGRES_SINGLE_TUPLE, {1}));
    LibpqFake::replies.push_back(usersResult(PGRES_TUPLES_OK, {}));
    {
        auto it = storage.iterate<User>().begin();
        over.reset();
        REQUIRE((*it).id == 1);
        REQUIRE_THROWS_MATCHES(storage.get_all<User>(), std::system_error,
                               isOrmError(orm_error_code::connection_busy));
    }
    REQUIRE(connectionCalls() ==
            std::vector<LibpqProxy::Call>{sent(usersSql), singleRowMode(), getResult(), getResult(), getResult()});
    requireConnectionReady(storage);
}
