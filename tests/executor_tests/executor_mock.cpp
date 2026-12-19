#include <catch2/catch_all.hpp>

#include "LibpqFake.hpp"
#include "LibpqProxy.hpp"
#include "psql_orm.hpp"
#include "../framework/algorithm.hpp"

using namespace psql_orm;

namespace {
    struct User {
        int id = 0;
        std::string name;
    };
    
    auto makeFakeStorage() {
        return make_storage("dbname=app",
                            LibpqFake::make(),
                            make_table<User>("users",
                                             make_column("id", &User::id, primary_key()),
                                             make_column("name", &User::name)));
    }
    
    const std::vector<LibpqProxy::Call> errorFieldCalls = {
        LibpqProxy::PQresultErrorFieldCall{Ignored(), PG_DIAG_SQLSTATE},
        LibpqProxy::PQresultErrorFieldCall{Ignored(), PG_DIAG_SEVERITY_NONLOCALIZED},
        LibpqProxy::PQresultErrorFieldCall{Ignored(), PG_DIAG_MESSAGE_PRIMARY},
        LibpqProxy::PQresultErrorFieldCall{Ignored(), PG_DIAG_MESSAGE_DETAIL},
        LibpqProxy::PQresultErrorFieldCall{Ignored(), PG_DIAG_MESSAGE_HINT},
        LibpqProxy::PQresultErrorFieldCall{Ignored(), PG_DIAG_SCHEMA_NAME},
        LibpqProxy::PQresultErrorFieldCall{Ignored(), PG_DIAG_TABLE_NAME},
        LibpqProxy::PQresultErrorFieldCall{Ignored(), PG_DIAG_COLUMN_NAME},
        LibpqProxy::PQresultErrorFieldCall{Ignored(), PG_DIAG_CONSTRAINT_NAME},
    };
}

TEST_CASE("executor: server error becomes pg_error with every field") {
    LibpqFake::reset();
    auto storage = makeFakeStorage();
    storage.open();
    LibpqProxy::calls.clear();
    LibpqFake::replies.push_back(LibpqFake::Reply{PGRES_FATAL_ERROR,
                                                  {
                                                      {PG_DIAG_SQLSTATE, "23503"},
                                                      {PG_DIAG_SEVERITY_NONLOCALIZED, "ERROR"},
                                                      {PG_DIAG_SEVERITY, "FEHLER"},
                                                      {PG_DIAG_MESSAGE_PRIMARY,
                                                       "update or delete violates foreign key"},
                                                      {PG_DIAG_MESSAGE_DETAIL, "Key (id)=(1) is still referenced."},
                                                      {PG_DIAG_MESSAGE_HINT, "Delete the posts first."},
                                                      {PG_DIAG_SCHEMA_NAME, "app"},
                                                      {PG_DIAG_TABLE_NAME, "posts"},
                                                      {PG_DIAG_COLUMN_NAME, "user_id"},
                                                      {PG_DIAG_CONSTRAINT_NAME, "posts_user_id_fkey"},
                                                  },
                                                  false,
                                                  false});
    bool caught = false;
    try {
        storage.remove_all<User>();
    } catch (const pg_error &error) {
        caught = true;
        REQUIRE(error.sqlstate() == "23503");
        REQUIRE(error.code() == sqlstate::foreign_key_violation);
        REQUIRE(error.severity() == "ERROR");
        REQUIRE(error.message() == "update or delete violates foreign key");
        REQUIRE(std::string(error.what()) == "update or delete violates foreign key");
        REQUIRE(error.detail() == "Key (id)=(1) is still referenced.");
        REQUIRE(error.hint() == "Delete the posts first.");
        REQUIRE(error.schema_name() == "app");
        REQUIRE(error.table_name() == "posts");
        REQUIRE(error.column_name() == "user_id");
        REQUIRE(error.constraint_name() == "posts_user_id_fkey");
        REQUIRE(error.is_integrity_constraint_violation());
    }
    REQUIRE(caught);
    std::vector<LibpqProxy::Call> expectedCalls = {
        LibpqProxy::PQexecParamsCall{LibpqFake::connection(), "DELETE FROM \"users\"", {}, {}, {}, 1},
        LibpqProxy::PQresultStatusCall{Ignored()},
        LibpqProxy::PQstatusCall{LibpqFake::connection()},
    };
    expectedCalls.insert(expectedCalls.end(), errorFieldCalls.begin(), errorFieldCalls.end());
    expectedCalls.push_back(LibpqProxy::PQclearCall{Ignored()});
    REQUIRE(LibpqProxy::calls == expectedCalls);
    REQUIRE(LibpqFake::liveResults == 0);
}

TEST_CASE("executor: unexpected status without a message") {
    LibpqFake::reset();
    auto storage = makeFakeStorage();
    storage.open();
    LibpqFake::replies.push_back(LibpqFake::Reply{PGRES_EMPTY_QUERY, {}, false, false});
    REQUIRE_THROWS_MATCHES(storage.remove_all<User>(),
                           pg_error,
                           Catch::Matchers::Message("unexpected result status " +
                                                    std::to_string(int(PGRES_EMPTY_QUERY))));
    REQUIRE(LibpqFake::liveResults == 0);
}

TEST_CASE("executor: lost connection becomes connection_error") {
    LibpqFake::reset();
    auto storage = makeFakeStorage();
    storage.open();
    LibpqProxy::calls.clear();
    LibpqFake::errorMessage = "server closed the connection unexpectedly\n";
    LibpqFake::replies.push_back(LibpqFake::Reply{PGRES_FATAL_ERROR,
                                                  {{PG_DIAG_SQLSTATE, "57P01"}},
                                                  true,
                                                  false});
    REQUIRE_THROWS_MATCHES(storage.remove_all<User>(),
                           connection_error,
                           Catch::Matchers::Message("server closed the connection unexpectedly"));
    const std::vector<LibpqProxy::Call> expectedCalls = {
        LibpqProxy::PQexecParamsCall{LibpqFake::connection(), "DELETE FROM \"users\"", {}, {}, {}, 1},
        LibpqProxy::PQresultStatusCall{Ignored()},
        LibpqProxy::PQstatusCall{LibpqFake::connection()},
        LibpqProxy::PQerrorMessageCall{LibpqFake::connection()},
        LibpqProxy::PQclearCall{Ignored()},
    };
    REQUIRE(LibpqProxy::calls == expectedCalls);
    REQUIRE(LibpqFake::liveResults == 0);
    REQUIRE_FALSE(storage.is_open());
    
    //  reset() brings it back
    LibpqProxy::calls.clear();
    storage.reset();
    REQUIRE(storage.is_open());
    storage.remove_all<User>();
    REQUIRE(LibpqFake::liveResults == 0);
}

TEST_CASE("executor: no result becomes connection_error") {
    LibpqFake::reset();
    auto storage = makeFakeStorage();
    storage.open();
    LibpqProxy::calls.clear();
    LibpqFake::errorMessage = "out of memory\n";
    LibpqFake::replies.push_back(LibpqFake::Reply{PGRES_FATAL_ERROR, {}, false, true});
    REQUIRE_THROWS_MATCHES(storage.begin_transaction(), connection_error, Catch::Matchers::Message("out of memory"));
    const std::vector<LibpqProxy::Call> expectedCalls = {
        LibpqProxy::PQexecCall{LibpqFake::connection(), "BEGIN"},
        LibpqProxy::PQerrorMessageCall{LibpqFake::connection()},
    };
    REQUIRE(LibpqProxy::calls == expectedCalls);
    REQUIRE(LibpqFake::liveResults == 0);
}
