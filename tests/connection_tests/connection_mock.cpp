#include <catch2/catch_all.hpp>

#include <vector>
#include <utility>  //  std::move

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
        return make_storage("host=db.example dbname=app",
                            LibpqFake::make(),
                            make_table<User>("users",
                                             make_column("id", &User::id, primary_key()),
                                             make_column("name", &User::name)));
    }
    
    const std::vector<LibpqProxy::Call> openCalls = {
        LibpqProxy::PQconnectdbCall{"host=db.example dbname=app"},
        LibpqProxy::PQstatusCall{LibpqFake::connection()},
        LibpqProxy::PQparameterStatusCall{LibpqFake::connection(), "standard_conforming_strings"},
    };
}

TEST_CASE("connection opens lazily") {
    LibpqFake::reset();
    decltype(LibpqProxy::calls) expectedCalls;
    {
        auto storage = makeFakeStorage();
        REQUIRE(LibpqProxy::calls.empty());
        REQUIRE(storage.transaction_status() == PQTRANS_UNKNOWN);
        REQUIRE_FALSE(storage.is_open());
        REQUIRE(LibpqProxy::calls.empty());
        
        storage.remove_all<User>();
        expectedCalls = openCalls;
        append(expectedCalls, {
            LibpqProxy::PQexecParamsCall{LibpqFake::connection(), "DELETE FROM \"users\"", {}, {}, {}, 1},
            LibpqProxy::PQresultStatusCall{Ignored()},
            LibpqProxy::PQclearCall{Ignored()},
        });
        REQUIRE(LibpqProxy::calls == expectedCalls);
        
        //  the second operation uses the same connection
        storage.remove_all<User>();
        append(expectedCalls, {
            LibpqProxy::PQexecParamsCall{LibpqFake::connection(), "DELETE FROM \"users\"", {}, {}, {}, 1},
            LibpqProxy::PQresultStatusCall{Ignored()},
            LibpqProxy::PQclearCall{Ignored()},
        });
        REQUIRE(LibpqProxy::calls == expectedCalls);
    }
    expectedCalls.push_back(LibpqProxy::PQfinishCall{LibpqFake::connection()});
    REQUIRE(LibpqProxy::calls == expectedCalls);
    REQUIRE(LibpqFake::liveResults == 0);
}

TEST_CASE("open connects eagerly, once") {
    LibpqFake::reset();
    auto storage = makeFakeStorage();
    storage.open();
    REQUIRE(LibpqProxy::calls == openCalls);
    storage.open();
    REQUIRE(LibpqProxy::calls == openCalls);
    
    auto expectedCalls = openCalls;
    REQUIRE(storage.is_open());
    expectedCalls.push_back(LibpqProxy::PQstatusCall{LibpqFake::connection()});
    REQUIRE(LibpqProxy::calls == expectedCalls);
}

TEST_CASE("failed connect throws connection_error and is retried on next use") {
    LibpqFake::reset();
    LibpqFake::connectStatus = CONNECTION_BAD;
    LibpqFake::errorMessage = "connection to server at \"db.example\" failed: Connection refused\n";
    auto storage = makeFakeStorage();
    
    const std::vector<LibpqProxy::Call> failedOpenCalls = {
        LibpqProxy::PQconnectdbCall{"host=db.example dbname=app"},
        LibpqProxy::PQstatusCall{LibpqFake::connection()},
        LibpqProxy::PQerrorMessageCall{LibpqFake::connection()},
        LibpqProxy::PQfinishCall{LibpqFake::connection()},
    };
    REQUIRE_THROWS_MATCHES(storage.open(),
                           connection_error,
                           Catch::Matchers::Message(
                               "connection to server at \"db.example\" failed: Connection refused"));
    REQUIRE(LibpqProxy::calls == failedOpenCalls);
    REQUIRE_FALSE(storage.is_open());
    REQUIRE(LibpqProxy::calls == failedOpenCalls);
    
    LibpqProxy::calls.clear();
    REQUIRE_THROWS_AS(storage.remove_all<User>(), connection_error);
    REQUIRE(LibpqProxy::calls == failedOpenCalls);
    
    LibpqFake::connectStatus = CONNECTION_OK;
    LibpqProxy::calls.clear();
    storage.open();
    REQUIRE(LibpqProxy::calls == openCalls);
}

TEST_CASE("connection_params go to PQconnectdbParams as they are") {
    LibpqFake::reset();
    auto storage = make_storage(connection_params{{"host", "db.example"}, {"password", "it's \\ secret"}},
                                LibpqFake::make(),
                                make_table<User>("users", make_column("id", &User::id, primary_key())));
    REQUIRE(LibpqProxy::calls.empty());
    storage.open();
    const std::vector<LibpqProxy::Call> expectedCalls = {
        LibpqProxy::PQconnectdbParamsCall{{{"host", "db.example"}, {"password", "it's \\ secret"}}, 0},
        LibpqProxy::PQstatusCall{LibpqFake::connection()},
        LibpqProxy::PQparameterStatusCall{LibpqFake::connection(), "standard_conforming_strings"},
    };
    REQUIRE(LibpqProxy::calls == expectedCalls);
}

TEST_CASE("standard_conforming_strings must be on") {
    LibpqFake::reset();
    auto storage = makeFakeStorage();
    auto expectedCalls = openCalls;
    expectedCalls.push_back(LibpqProxy::PQfinishCall{LibpqFake::connection()});
    
    SECTION("off") {
        LibpqFake::standardConformingStrings = "off";
    }
    SECTION("not reported") {
        LibpqFake::standardConformingStrings = nullptr;
    }
    bool openCalled = false;
    storage.on_open = [&openCalled](PGconn *) {
        openCalled = true;
    };
    REQUIRE_THROWS_MATCHES(storage.open(),
                           std::system_error,
                           Catch::Matchers::Predicate<std::system_error>([](const std::system_error &error) {
                               return error.code() == orm_error_code::unsupported_server_setting;
                           }));
    REQUIRE(LibpqProxy::calls == expectedCalls);
    REQUIRE_FALSE(openCalled);
}

TEST_CASE("on_open") {
    LibpqFake::reset();
    auto storage = makeFakeStorage();
    std::vector<PGconn *> opened;
    storage.on_open = [&opened](PGconn *conn) {
        opened.push_back(conn);
    };
    
    SECTION("called once per connection") {
        storage.remove_all<User>();
        storage.remove_all<User>();
        storage.open();
        REQUIRE(opened == std::vector<PGconn *>{LibpqFake::connection()});
    }
    SECTION("can configure the connection through the storage") {
        storage.on_open = [&storage](PGconn *) {
            storage.set_config("search_path", "app");
        };
        const std::vector<LibpqProxy::Call> setConfigCalls = {
            LibpqProxy::PQexecParamsCall{LibpqFake::connection(),
                                         "SELECT set_config($1, $2, false)",
                                         {25, 25},
                                         {"search_path", "app"},
                                         {1, 1},
                                         1},
            LibpqProxy::PQresultStatusCall{Ignored()},
            LibpqProxy::PQclearCall{Ignored()},
        };
        LibpqFake::replies.push_back(LibpqFake::Reply{PGRES_TUPLES_OK, {}, false, false});
        LibpqFake::replies.push_back(LibpqFake::Reply{PGRES_TUPLES_OK, {}, false, false});
        storage.open();
        auto expectedCalls = openCalls;
        expectedCalls.insert(expectedCalls.end(), setConfigCalls.begin(), setConfigCalls.end());
        REQUIRE(LibpqProxy::calls == expectedCalls);
        
        LibpqProxy::calls.clear();
        storage.reset();
        expectedCalls = {
            LibpqProxy::PQresetCall{LibpqFake::connection()},
            LibpqProxy::PQstatusCall{LibpqFake::connection()},
            LibpqProxy::PQparameterStatusCall{LibpqFake::connection(), "standard_conforming_strings"},
        };
        expectedCalls.insert(expectedCalls.end(), setConfigCalls.begin(), setConfigCalls.end());
        REQUIRE(LibpqProxy::calls == expectedCalls);
        REQUIRE(LibpqFake::liveResults == 0);
    }
    SECTION("an exception closes the connection, the next use opens it again") {
        int attempts = 0;
        storage.on_open = [&attempts](PGconn *) {
            if (++attempts == 1) {
                throw std::runtime_error("setup failed");
            }
        };
        REQUIRE_THROWS_MATCHES(storage.open(), std::runtime_error, Catch::Matchers::Message("setup failed"));
        auto expectedCalls = openCalls;
        expectedCalls.push_back(LibpqProxy::PQfinishCall{LibpqFake::connection()});
        REQUIRE(LibpqProxy::calls == expectedCalls);
        
        LibpqProxy::calls.clear();
        storage.open();
        REQUIRE(LibpqProxy::calls == openCalls);
        REQUIRE(attempts == 2);
    }
}

TEST_CASE("reset") {
    LibpqFake::reset();
    auto storage = makeFakeStorage();
    int opened = 0;
    storage.on_open = [&opened](PGconn *) {
        ++opened;
    };
    
    SECTION("without a connection opens one") {
        storage.reset();
        REQUIRE(LibpqProxy::calls == openCalls);
        REQUIRE(opened == 1);
    }
    SECTION("reconnects and calls on_open again") {
        storage.open();
        LibpqProxy::calls.clear();
        storage.reset();
        const std::vector<LibpqProxy::Call> expectedCalls = {
            LibpqProxy::PQresetCall{LibpqFake::connection()},
            LibpqProxy::PQstatusCall{LibpqFake::connection()},
            LibpqProxy::PQparameterStatusCall{LibpqFake::connection(), "standard_conforming_strings"},
        };
        REQUIRE(LibpqProxy::calls == expectedCalls);
        REQUIRE(opened == 2);
    }
    SECTION("failure throws connection_error and closes the connection") {
        storage.open();
        LibpqFake::resetStatus = CONNECTION_BAD;
        LibpqFake::errorMessage = "server is gone\n";
        LibpqProxy::calls.clear();
        REQUIRE_THROWS_MATCHES(storage.reset(), connection_error, Catch::Matchers::Message("server is gone"));
        const std::vector<LibpqProxy::Call> expectedCalls = {
            LibpqProxy::PQresetCall{LibpqFake::connection()},
            LibpqProxy::PQstatusCall{LibpqFake::connection()},
            LibpqProxy::PQerrorMessageCall{LibpqFake::connection()},
            LibpqProxy::PQfinishCall{LibpqFake::connection()},
        };
        REQUIRE(LibpqProxy::calls == expectedCalls);
        REQUIRE(opened == 1);
        REQUIRE(storage.transaction_status() == PQTRANS_UNKNOWN);
    }
}

TEST_CASE("connection information") {
    LibpqFake::reset();
    LibpqFake::serverVersion = 150004;
    LibpqFake::backendPID = 777;
    LibpqFake::transactionStatus = PQTRANS_INTRANS;
    auto storage = makeFakeStorage();
    
    REQUIRE(storage.server_version() == 150004);
    auto expectedCalls = openCalls;
    expectedCalls.push_back(LibpqProxy::PQserverVersionCall{LibpqFake::connection()});
    REQUIRE(LibpqProxy::calls == expectedCalls);
    
    REQUIRE(storage.backend_pid() == 777);
    expectedCalls.push_back(LibpqProxy::PQbackendPIDCall{LibpqFake::connection()});
    REQUIRE(LibpqProxy::calls == expectedCalls);
    
    REQUIRE(storage.transaction_status() == PQTRANS_INTRANS);
    expectedCalls.push_back(LibpqProxy::PQtransactionStatusCall{LibpqFake::connection()});
    REQUIRE(LibpqProxy::calls == expectedCalls);
}

TEST_CASE("set_config") {
    LibpqFake::reset();
    LibpqFake::replies.push_back(LibpqFake::Reply{PGRES_TUPLES_OK, {}, false, false});
    auto storage = makeFakeStorage();
    storage.set_config("application_name", "it's mine");
    auto expectedCalls = openCalls;
    append(expectedCalls, {
        LibpqProxy::PQexecParamsCall{LibpqFake::connection(),
                                     "SELECT set_config($1, $2, false)",
                                     {25, 25},
                                     {"application_name", "it's mine"},
                                     {1, 1},
                                     1},
        LibpqProxy::PQresultStatusCall{Ignored()},
        LibpqProxy::PQclearCall{Ignored()},
    });
    REQUIRE(LibpqProxy::calls == expectedCalls);
}

TEST_CASE("storage is movable, the connection is finished once") {
    LibpqFake::reset();
    auto expectedCalls = openCalls;
    {
        auto storage = makeFakeStorage();
        storage.open();
        auto moved = std::move(storage);
        REQUIRE(LibpqProxy::calls == expectedCalls);
        moved.remove_all<User>();
        append(expectedCalls, {
            LibpqProxy::PQexecParamsCall{LibpqFake::connection(), "DELETE FROM \"users\"", {}, {}, {}, 1},
            LibpqProxy::PQresultStatusCall{Ignored()},
            LibpqProxy::PQclearCall{Ignored()},
        });
        REQUIRE(LibpqProxy::calls == expectedCalls);
        
        auto assigned = makeFakeStorage();
        assigned = std::move(moved);
        REQUIRE(LibpqProxy::calls == expectedCalls);
    }
    expectedCalls.push_back(LibpqProxy::PQfinishCall{LibpqFake::connection()});
    REQUIRE(LibpqProxy::calls == expectedCalls);
    STATIC_REQUIRE_FALSE(std::is_copy_constructible<decltype(makeFakeStorage())>::value);
    STATIC_REQUIRE_FALSE(std::is_copy_assignable<decltype(makeFakeStorage())>::value);
}
