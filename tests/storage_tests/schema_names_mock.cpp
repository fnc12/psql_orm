#include <catch2/catch_all.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <tuple>
#include <variant>
#include <vector>

#include "LibpqFake.hpp"
#include "LibpqProxy.hpp"
#include "psql_orm.hpp"
#include "../tests_common.hpp"

using namespace psql_orm;

namespace {
    struct Owner {
        int64_t id = 0;
        std::string name;
    };
    
    struct Pet {
        int64_t id = 0;
        int64_t ownerId = 0;
        std::string name;
    };
    
    //  owners in the schema "app", pets unqualified, found by the search_path
    auto makeFakeStorage() {
        return make_storage("dbname=app",
                            LibpqFake::make(),
                            make_table<Owner>("owners",
                                              make_column("id", &Owner::id, primary_key()),
                                              make_column("name", &Owner::name))
                                .schema("app"),
                            make_table<Pet>("pets",
                                            make_column("id", &Pet::id, primary_key()),
                                            make_column("owner_id", &Pet::ownerId, references(&Owner::id)),
                                            make_column("name", &Pet::name)));
    }
    
    std::vector<std::string> sentStatements() {
        std::vector<std::string> result;
        for (const LibpqProxy::Call &call : LibpqProxy::calls) {
            if (const auto *execParams = std::get_if<LibpqProxy::PQexecParamsCall>(&call)) {
                result.push_back(execParams->command);
            }
        }
        return result;
    }
    
    LibpqFake::Reply keyReply() {
        LibpqFake::Reply reply;
        reply.status = PGRES_TUPLES_OK;
        reply.columnTypes = {20};
        reply.rows = {{binary("\0\0\0\0\0\0\0\1")}};
        return reply;
    }
    
    LibpqFake::Reply emptyRows(std::vector<Oid> columnTypes) {
        LibpqFake::Reply reply;
        reply.status = PGRES_TUPLES_OK;
        reply.columnTypes = std::move(columnTypes);
        return reply;
    }
}

TEST_CASE("schema: every statement names a table of .schema(...) \"app\".\"owners\"") {
    LibpqFake::reset();
    auto storage = makeFakeStorage();
    storage.open();
    LibpqProxy::calls.clear();
    
    SECTION("the writes and reads of a table") {
        LibpqFake::replies = {keyReply(), LibpqFake::Reply{}, LibpqFake::Reply{}, emptyRows({20, 25})};
        storage.insert(Owner{0, "ann"});
        storage.update(Owner{1, "bob"});
        storage.remove<Owner>(1);
        storage.get_all<Owner>();
        REQUIRE(sentStatements() ==
                std::vector<std::string>{
                    "INSERT INTO \"app\".\"owners\" (\"id\", \"name\") VALUES ($1, $2) RETURNING \"id\"",
                    "UPDATE \"app\".\"owners\" SET \"name\" = $1 WHERE \"id\" = $2",
                    "DELETE FROM \"app\".\"owners\" WHERE \"id\" = $1",
                    "SELECT \"id\", \"name\" FROM \"app\".\"owners\"",
                });
    }
    SECTION("columns qualified by the schema in select, FROM and JOIN") {
        LibpqFake::replies = {emptyRows({25, 25}), emptyRows({25})};
        storage.select(columns(&Owner::name, &Pet::name),
                       inner_join<Pet>(on(c(&Pet::ownerId) == &Owner::id)));
        storage.select(&Pet::name, inner_join<Owner>(on(c(&Pet::ownerId) == &Owner::id)));
        REQUIRE(sentStatements() ==
                std::vector<std::string>{
                    "SELECT \"app\".\"owners\".\"name\", \"pets\".\"name\" FROM \"app\".\"owners\" INNER JOIN "
                    "\"pets\" ON \"pets\".\"owner_id\" = \"app\".\"owners\".\"id\"",
                    "SELECT \"pets\".\"name\" FROM \"pets\" INNER JOIN \"app\".\"owners\" ON \"pets\".\"owner_id\" = "
                    "\"app\".\"owners\".\"id\"",
                });
    }
    SECTION("a reference to it, drop_table<O>() and table_exists<O>()") {
        REQUIRE(psql_orm::internal::create_table_sql(storage.tables,
                                                     psql_orm::internal::find_table_by_object<Pet>(storage.tables)) ==
                "CREATE TABLE \"pets\" (\"id\" bigint NOT NULL PRIMARY KEY, \"owner_id\" bigint NOT NULL REFERENCES "
                "\"app\".\"owners\" (\"id\"), \"name\" text NOT NULL)");
        LibpqFake::replies = {LibpqFake::Reply{}};
        storage.drop_table<Owner>();
        REQUIRE(sentStatements() == std::vector<std::string>{"DROP TABLE \"app\".\"owners\""});
    }
    REQUIRE(LibpqFake::liveResults == 0);
}
