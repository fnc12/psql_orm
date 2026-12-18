#include <catch2/catch_all.hpp>

#include <libpq-fe.h>
#include <string>
#include <vector>

#include "LibpqProxy.hpp"
#include "psql_orm.hpp"
#include "../tests_common.hpp"
#include "../framework/algorithm.hpp"

using namespace psql_orm;

namespace {
    struct Object {
        int id = 0;
        std::string name;
    };
    
    template<class ...Args>
    auto makeTestStorage(Args ...args) {
        return make_storage(args...,
                            make_table<Object>("t",
                                               make_column("id", &Object::id, primary_key()),
                                               make_column("name", &Object::name)));
    }
    
    //  runs one statement on a connection of its own
    std::string execOnce(const std::string &connectionString, const std::string &sql) {
        PGconn *conn = PQconnectdb(connectionString.c_str());
        REQUIRE(PQstatus(conn) == CONNECTION_OK);
        PGresult *result = PQexec(conn, sql.c_str());
        const ExecStatusType status = PQresultStatus(result);
        std::string value = status == PGRES_TUPLES_OK && PQntuples(result) > 0 ? PQgetvalue(result, 0, 0) : "";
        PQclear(result);
        PQfinish(conn);
        REQUIRE((status == PGRES_TUPLES_OK || status == PGRES_COMMAND_OK));
        return value;
    }
}

TEST_CASE("connection opens lazily on a real server", "[integration]") {
    const std::string connectionString = testConnectionString();
    initTestDb(connectionString);
    LibpqProxy::calls.clear();
    auto storage = makeTestStorage(connectionString, LibpqProxy::make());
    REQUIRE(LibpqProxy::calls.empty());
    
    REQUIRE(storage.get_all<Object>().empty());
    std::vector<LibpqProxy::Call> expectedCalls = {
        LibpqProxy::PQconnectdbCall{connectionString},
        LibpqProxy::PQstatusCall{Ignored()},
        LibpqProxy::PQparameterStatusCall{Ignored(), "standard_conforming_strings"},
        LibpqProxy::PQexecCall{Ignored(), "SELECT id, name FROM \"t\""},
        LibpqProxy::PQresultStatusCall{Ignored()},
        LibpqProxy::PQnfieldsCall{Ignored()},
        LibpqProxy::PQntuplesCall{Ignored()},
        LibpqProxy::PQclearCall{Ignored()},
    };
    REQUIRE(LibpqProxy::calls == expectedCalls);
    REQUIRE(storage.is_open());
}

TEST_CASE("open reports a failed connection", "[integration]") {
    //  a later keyword overrides an earlier one in a libpq connection string
    auto storage = makeTestStorage(testConnectionString() + " dbname=psql_orm_no_such_database");
    std::string message;
    try {
        storage.open();
    } catch (const connection_error &error) {
        message = error.what();
    }
    //  the beginning names the host and the port, which differ from server to server
    REQUIRE_THAT(message, Catch::Matchers::EndsWith("FATAL:  database \"psql_orm_no_such_database\" does not exist"));
    REQUIRE_FALSE(storage.is_open());
    REQUIRE(storage.transaction_status() == PQTRANS_UNKNOWN);
}

TEST_CASE("connection_params", "[integration]") {
    const std::string connectionString = testConnectionString();
    initTestDb(connectionString);
    
    char *errorMessage = nullptr;
    PQconninfoOption *options = PQconninfoParse(connectionString.c_str(), &errorMessage);
    REQUIRE(options);
    connection_params params;
    for (PQconninfoOption *option = options; option->keyword; ++option) {
        if (option->val) {
            params.entries.emplace_back(option->keyword, option->val);
        }
    }
    PQconninfoFree(options);
    params.entries.emplace_back("application_name", "psql_orm 'params' \\ test");
    
    PGconn *opened = nullptr;
    auto storage = makeTestStorage(params);
    storage.on_open = [&opened](PGconn *conn) {
        opened = conn;
    };
    storage.insert(Object{1, "Ann"});
    REQUIRE(storage.get_all<Object>().size() == 1);
    REQUIRE(opened);
    REQUIRE(std::string(PQparameterStatus(opened, "application_name")) == "psql_orm 'params' \\ test");
}

TEST_CASE("connection information on a real server", "[integration]") {
    const std::string connectionString = testConnectionString();
    initTestDb(connectionString);
    auto storage = makeTestStorage(connectionString);
    REQUIRE(storage.transaction_status() == PQTRANS_UNKNOWN);
    REQUIRE(storage.server_version() >= 150000);
    REQUIRE(storage.backend_pid() > 0);
    REQUIRE(storage.transaction_status() == PQTRANS_IDLE);
    storage.begin();
    REQUIRE(storage.transaction_status() == PQTRANS_INTRANS);
    storage.end();
    REQUIRE(storage.transaction_status() == PQTRANS_IDLE);
}

TEST_CASE("on_open and set_config on a real server", "[integration]") {
    const std::string connectionString = testConnectionString();
    initTestDb(connectionString);
    auto storage = makeTestStorage(connectionString);
    std::vector<PGconn *> opened;
    storage.on_open = [&storage, &opened](PGconn *conn) {
        opened.push_back(conn);
        storage.set_config("application_name", "psql_orm on_open");
    };
    storage.open();
    REQUIRE(opened.size() == 1);
    REQUIRE(std::string(PQparameterStatus(opened.front(), "application_name")) == "psql_orm on_open");
    
    storage.set_config("application_name", "it's psql_orm");
    REQUIRE(std::string(PQparameterStatus(opened.front(), "application_name")) == "it's psql_orm");
    
    const int pid = storage.backend_pid();
    storage.reset();
    REQUIRE(opened.size() == 2);
    REQUIRE(storage.backend_pid() != pid);
    REQUIRE(std::string(PQparameterStatus(opened.back(), "application_name")) == "psql_orm on_open");
}

TEST_CASE("standard_conforming_strings off is refused", "[integration]") {
    const int serverVersion = makeTestStorage(testConnectionString()).server_version();
    auto storage = makeTestStorage(testConnectionString() + " options='-c standard_conforming_strings=off'");
    if (serverVersion < 190000) {
        REQUIRE_THROWS_MATCHES(storage.open(),
                               std::system_error,
                               Catch::Matchers::Predicate<std::system_error>([](const std::system_error &error) {
                                   return error.code() == orm_error_code::unsupported_server_setting;
                               }));
    } else {
        //  PostgreSQL 19 refuses the setting itself
        std::string message;
        try {
            storage.open();
        } catch (const connection_error &error) {
            message = error.what();
        }
        REQUIRE_THAT(message, Catch::Matchers::EndsWith("FATAL:  non-standard string literals are not supported"));
    }
    REQUIRE_FALSE(storage.is_open());
}

TEST_CASE("errors of a real server", "[integration]") {
    const std::string connectionString = testConnectionString();
    initTestDb(connectionString);
    auto storage = makeTestStorage(connectionString);
    storage.insert(Object{1, "Ann"});
    
    bool caught = false;
    try {
        storage.insert(Object{1, "Bob"});
    } catch (const pg_error &error) {
        caught = true;
        REQUIRE(error.code() == sqlstate::unique_violation);
        REQUIRE(error.sqlstate() == "23505");
        REQUIRE(error.severity() == "ERROR");
        REQUIRE(error.message() == "duplicate key value violates unique constraint \"t_pkey\"");
        REQUIRE(error.detail() == "Key (id)=(1) already exists.");
        REQUIRE(error.hint().empty());
        REQUIRE(error.schema_name() == "public");
        REQUIRE(error.table_name() == "t");
        REQUIRE(error.column_name().empty());
        REQUIRE(error.constraint_name() == "t_pkey");
        REQUIRE(error.is_integrity_constraint_violation());
        REQUIRE_FALSE(error.is_serialization_failure());
    }
    REQUIRE(caught);
    
    REQUIRE_THROWS_MATCHES(storage.get<Object>(2),
                           std::system_error,
                           Catch::Matchers::Predicate<std::system_error>([](const std::system_error &error) {
                               return error.code() == orm_error_code::not_found;
                           }));
    
    //  the connection is still usable after errors
    REQUIRE(storage.get<Object>(1).name == "Ann");
}

TEST_CASE("lost connection on a real server", "[integration]") {
    const std::string connectionString = testConnectionString();
    initTestDb(connectionString);
    auto storage = makeTestStorage(connectionString);
    int opened = 0;
    storage.on_open = [&opened](PGconn *) {
        ++opened;
    };
    const int pid = storage.backend_pid();
    //  with a timeout the call waits until the backend has exited (PostgreSQL 14)
    REQUIRE(execOnce(connectionString, "SELECT pg_terminate_backend(" + std::to_string(pid) + ", 10000)") == "t");
    
    REQUIRE_THROWS_AS(storage.get_all<Object>(), connection_error);
    REQUIRE_FALSE(storage.is_open());
    REQUIRE_THROWS_AS(storage.get_all<Object>(), connection_error);
    
    storage.reset();
    REQUIRE(storage.is_open());
    REQUIRE(opened == 2);
    REQUIRE(storage.backend_pid() != pid);
    REQUIRE(storage.get_all<Object>().empty());
}
