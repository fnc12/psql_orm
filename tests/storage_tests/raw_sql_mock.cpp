#include <catch2/catch_all.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <system_error>
#include <tuple>
#include <vector>

#include "LibpqFake.hpp"
#include "LibpqProxy.hpp"
#include "psql_orm.hpp"
#include "../framework/algorithm.hpp"
#include "../tests_common.hpp"

using namespace psql_orm;

namespace {
    struct Note {
        int64_t id = 0;
    };
    
    auto makeFakeStorage() {
        return make_storage("dbname=app",
                            LibpqFake::make(),
                            make_table<Note>("notes", make_column("id", &Note::id, primary_key())));
    }
    
    LibpqFake::Reply rows(std::vector<Oid> columnTypes, std::vector<std::vector<std::optional<std::string>>> values) {
        LibpqFake::Reply reply;
        reply.status = PGRES_TUPLES_OK;
        reply.columnTypes = std::move(columnTypes);
        reply.rows = std::move(values);
        return reply;
    }
    
    template<class Call>
    std::vector<Call> callsOf() {
        std::vector<Call> result;
        for (const LibpqProxy::Call &call : LibpqProxy::calls) {
            if (const auto *found = std::get_if<Call>(&call)) {
                result.push_back(*found);
            }
        }
        return result;
    }
}

TEST_CASE("execute_sql: without values the text as it is, with values bound as parameters") {
    LibpqFake::reset();
    auto storage = makeFakeStorage();
    storage.open();
    LibpqProxy::calls.clear();
    
    SECTION("without values: PQexec, several statements allowed") {
        const std::string script = "CREATE VIEW v AS SELECT 1; CREATE SEQUENCE s";
        storage.execute_sql(script);
        REQUIRE(callsOf<LibpqProxy::PQexecCall>() ==
                std::vector<LibpqProxy::PQexecCall>{{LibpqFake::connection(), script}});
        REQUIRE(callsOf<LibpqProxy::PQexecParamsCall>().empty());
    }
    SECTION("with values: PQexecParams with the OIDs and the binary values") {
        storage.execute_sql("UPDATE notes SET id = $1 WHERE id = $2", int64_t(2), std::optional<int32_t>());
        REQUIRE(callsOf<LibpqProxy::PQexecParamsCall>() ==
                std::vector<LibpqProxy::PQexecParamsCall>{{LibpqFake::connection(),
                                                           "UPDATE notes SET id = $1 WHERE id = $2",
                                                           {20, 23},
                                                           {binary("\0\0\0\0\0\0\0\2"), std::nullopt},
                                                           {1, 1},
                                                           1}});
    }
    SECTION("a statement that returns rows is an error") {
        LibpqFake::replies.push_back(rows({23}, {{binary("\0\0\0\1")}}));
        REQUIRE_THROWS_AS(storage.execute_sql("SELECT 1"), pg_error);
    }
    REQUIRE(LibpqFake::liveResults == 0);
}

TEST_CASE("select_sql: rows of a tuple or of one type, values as parameters") {
    LibpqFake::reset();
    auto storage = makeFakeStorage();
    storage.open();
    LibpqProxy::calls.clear();
    
    SECTION("a tuple per row") {
        LibpqFake::replies.push_back(rows({20, 25},
                                          {{binary("\0\0\0\0\0\0\0\x2b"), std::string("ann")},
                                           {binary("\0\0\0\0\0\0\0\x2c"), std::nullopt}}));
        const auto result = storage.select_sql<std::tuple<int64_t, std::optional<std::string>>>(
            "SELECT id, name FROM users WHERE id > $1", 42);
        REQUIRE(result ==
                std::vector<std::tuple<int64_t, std::optional<std::string>>>{{43, "ann"}, {44, std::nullopt}});
        REQUIRE(callsOf<LibpqProxy::PQexecParamsCall>() ==
                std::vector<LibpqProxy::PQexecParamsCall>{{LibpqFake::connection(),
                                                           "SELECT id, name FROM users WHERE id > $1",
                                                           {23},
                                                           {binary("\0\0\0\x2a")},
                                                           {1},
                                                           1}});
    }
    SECTION("one type for one column, without values") {
        LibpqFake::replies.push_back(rows({25}, {{std::string("a")}, {std::string("b")}}));
        REQUIRE(storage.select_sql<std::string>("SELECT name FROM users") == std::vector<std::string>{"a", "b"});
        REQUIRE(callsOf<LibpqProxy::PQexecParamsCall>() ==
                std::vector<LibpqProxy::PQexecParamsCall>{
                    {LibpqFake::connection(), "SELECT name FROM users", {}, {}, {}, 1}});
    }
    SECTION("a tuple of one field stays a tuple") {
        LibpqFake::replies.push_back(rows({25}, {{std::string("a")}}));
        REQUIRE(storage.select_sql<std::tuple<std::string>>("SELECT name FROM users") ==
                std::vector<std::tuple<std::string>>{{"a"}});
    }
    SECTION("another number of columns") {
        LibpqFake::replies.push_back(rows({25, 25}, {}));
        REQUIRE_THROWS_MATCHES(storage.select_sql<std::string>("SELECT a, b FROM t"),
                               std::system_error,
                               Catch::Matchers::Predicate<std::system_error>([](const std::system_error &error) {
                                   return error.code() == orm_error_code::column_count_mismatch &&
                                          std::string(error.what()) ==
                                              "2 received, 1 expected: Number of result columns does not match "
                                              "the number of mapped columns";
                               }));
    }
    SECTION("a column of another type, named by its number") {
        LibpqFake::replies.push_back(rows({20, 25}, {}));
        REQUIRE_THROWS_MATCHES((storage.select_sql<std::tuple<int64_t, int64_t>>("SELECT id, name FROM users")),
                               std::system_error,
                               Catch::Matchers::Predicate<std::system_error>([](const std::system_error &error) {
                                   return error.code() == orm_error_code::type_mismatch &&
                                          std::string(error.what()) ==
                                              "column \"2\": type OID 25 received, 20 (bigint) expected: Type of a "
                                              "result column does not match the C++ type";
                               }));
    }
    REQUIRE(LibpqFake::liveResults == 0);
}
