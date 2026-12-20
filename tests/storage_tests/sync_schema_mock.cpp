#include <catch2/catch_all.hpp>

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "LibpqFake.hpp"
#include "LibpqProxy.hpp"
#include "psql_orm.hpp"
#include "../framework/algorithm.hpp"
#include "../schema/schema_fixtures.hpp"
#include "../tests_common.hpp"

using namespace psql_orm;
using namespace schema_fixtures;

namespace {
    const std::string tableExistsSql = "SELECT EXISTS (SELECT FROM pg_class WHERE oid = to_regclass($1) AND relkind "
                                       "IN ('r', 'p'))";
    
    const std::string columnsSql =
        "SELECT a.attname::text, format_type(a.atttypid, a.atttypmod), coalesce(c.collname::text, ''), "
        "a.attnotnull, a.attidentity::text, a.attgenerated::text, coalesce(pg_get_expr(d.adbin, d.adrelid), ''), "
        "coalesce((SELECT string_agg('\"' || replace(a.attname, '\"', '\"\"') || '\"', ', ' ORDER BY k.n) FROM "
        "unnest(ARRAY(SELECT p.refobjsubid FROM pg_depend p WHERE p.classid = 'pg_attrdef'::regclass AND p.objid = "
        "d.oid AND p.refclassid = 'pg_class'::regclass AND p.refobjid = d.adrelid AND p.refobjsubid > 0 AND "
        "p.refobjsubid <> d.adnum ORDER BY p.refobjsubid)) WITH ORDINALITY AS k(attnum, n) JOIN pg_attribute a ON "
        "a.attrelid = d.adrelid AND a.attnum = k.attnum), '') "
        "FROM pg_attribute a LEFT JOIN pg_collation c ON c.oid = a.attcollation "
        "LEFT JOIN pg_attrdef d ON d.adrelid = a.attrelid AND d.adnum = a.attnum "
        "WHERE a.attrelid = to_regclass($1) AND a.attnum > 0 AND NOT a.attisdropped ORDER BY a.attnum";
    
    const std::string constraintsSql =
        "SELECT c.contype::text, c.conname::text, coalesce((SELECT string_agg('\"' || replace(a.attname, '\"', "
        "'\"\"') || '\"', ', ' ORDER BY k.n) FROM unnest(c.conkey) WITH ORDINALITY AS k(attnum, n) JOIN pg_attribute a "
        "ON a.attrelid = c.conrelid AND a.attnum = k.attnum), ''), coalesce(pg_get_expr(c.conbin, c.conrelid), ''), "
        "coalesce(r.relname::text, ''), coalesce((SELECT string_agg('\"' || replace(a.attname, '\"', '\"\"') || '\"', "
        "', ' ORDER BY k.n) FROM unnest(c.confkey) WITH ORDINALITY AS k(attnum, n) JOIN pg_attribute a ON a.attrelid "
        "= c.confrelid AND a.attnum = k.attnum), ''), c.confupdtype::text, c.confdeltype::text FROM pg_constraint c "
        "LEFT JOIN pg_class r ON r.oid = c.confrelid WHERE c.conrelid = to_regclass($1) AND c.contype IN ('p', 'u', "
        "'c', 'f') ORDER BY c.conname";
    
    auto makeShopStorage() {
        return make_storage("dbname=app",
                            LibpqFake::make(),
                            make_table<Product>("products",
                                                make_column("shop_id", &Product::shopId, references(&Shop::id)),
                                                make_column("code", &Product::code, primary_key())),
                            make_table<Shop>("shops",
                                             make_column("id", &Shop::id, primary_key()),
                                             make_column("name", &Shop::name)));
    }
    
    //  the SQL of every PQexec and PQexecParams, in order
    std::vector<std::string> sentStatements() {
        std::vector<std::string> result;
        for (const LibpqProxy::Call &call : LibpqProxy::calls) {
            if (const auto *exec = std::get_if<LibpqProxy::PQexecCall>(&call)) {
                result.push_back(exec->query);
            } else if (const auto *execParams = std::get_if<LibpqProxy::PQexecParamsCall>(&call)) {
                result.push_back(execParams->command);
            }
        }
        return result;
    }
    
    LibpqFake::Reply rowsReply(std::vector<Oid> columnTypes,
                               std::vector<std::vector<std::optional<std::string>>> rows) {
        LibpqFake::Reply reply;
        reply.status = PGRES_TUPLES_OK;
        reply.columnTypes = std::move(columnTypes);
        reply.rows = std::move(rows);
        return reply;
    }
    
    LibpqFake::Reply existsReply(bool exists) {
        return rowsReply({16}, {{exists ? binary("\1") : binary("\0")}});
    }
    
    LibpqFake::Reply columnsReply(std::vector<std::vector<std::optional<std::string>>> rows) {
        return rowsReply({25, 25, 25, 16, 25, 25, 25, 25}, std::move(rows));
    }
    
    LibpqFake::Reply constraintsReply(std::vector<std::vector<std::optional<std::string>>> rows) {
        return rowsReply({25, 25, 25, 25, 25, 25, 25, 25}, std::move(rows));
    }
    
    //  shops in the database with `nameType` for its name column; its declaration as the temporary table
    void replyExistingShops(const std::string &nameType) {
        LibpqFake::replies.push_back(LibpqFake::Reply{});
        LibpqFake::replies.push_back(existsReply(true));
        LibpqFake::replies.push_back(columnsReply({{"id", "integer", "", binary("\1"), "", "", "", ""},
                                                   {"name", nameType, "default", binary("\1"), "", "", "", ""}}));
        LibpqFake::replies.push_back(constraintsReply({{"p", "shops_pkey", "\"id\"", "", "", "", " ", " "}}));
        LibpqFake::replies.push_back(LibpqFake::Reply{});
        LibpqFake::replies.push_back(columnsReply({{"id", "integer", "", binary("\1"), "", "", "", ""},
                                                   {"name", "text", "default", binary("\1"), "", "", "", ""}}));
        LibpqFake::replies.push_back(
            constraintsReply({{"p", "psql_orm_sync_schema_pkey", "\"id\"", "", "", "", " ", " "}}));
    }
    
    std::vector<std::string> readingShops() {
        return {tableExistsSql,
                columnsSql,
                constraintsSql,
                "CREATE TEMPORARY TABLE \"psql_orm_sync_schema\" (\"id\" integer NOT NULL PRIMARY KEY, "
                "\"name\" text NOT NULL)",
                columnsSql,
                constraintsSql,
                "DROP TABLE \"psql_orm_sync_schema\""};
    }
}

TEST_CASE("sync_schema of missing tables: one transaction, foreign keys after all the tables") {
    LibpqFake::reset();
    auto storage = makeShopStorage();
    storage.open();
    LibpqProxy::calls.clear();
    LibpqFake::replies = {LibpqFake::Reply{}, existsReply(false), existsReply(false)};
    const auto results = storage.sync_schema();
    REQUIRE(results == std::map<std::string, sync_schema_result>{{"products", sync_schema_result::new_table_created},
                                                                 {"shops", sync_schema_result::new_table_created}});
    REQUIRE(sentStatements() ==
            std::vector<std::string>{
                "BEGIN",
                tableExistsSql,
                tableExistsSql,
                "CREATE TABLE \"products\" (\"shop_id\" integer NOT NULL, \"code\" text NOT NULL PRIMARY KEY)",
                "CREATE TABLE \"shops\" (\"id\" integer NOT NULL PRIMARY KEY, \"name\" text NOT NULL)",
                "ALTER TABLE \"products\" ADD FOREIGN KEY (\"shop_id\") REFERENCES \"shops\" (\"id\")",
                "COMMIT",
            });
    const auto exists = std::find_if(LibpqProxy::calls.begin(), LibpqProxy::calls.end(), [](auto &call) {
        return std::holds_alternative<LibpqProxy::PQexecParamsCall>(call);
    });
    REQUIRE(*exists == LibpqProxy::Call(LibpqProxy::PQexecParamsCall{LibpqFake::connection(),
                                                                     tableExistsSql,
                                                                     {25},
                                                                     {"\"products\""},
                                                                     {1},
                                                                     1}));
    REQUIRE(LibpqFake::liveResults == 0);
}

TEST_CASE("sync_schema of an existing table: read from pg_catalog, compared with the temporary table") {
    LibpqFake::reset();
    auto storage = make_storage("dbname=app",
                                LibpqFake::make(),
                                make_table<Shop>("shops",
                                                 make_column("id", &Shop::id, primary_key()),
                                                 make_column("name", &Shop::name)));
    storage.open();
    
    SECTION("in sync: nothing to do") {
        LibpqProxy::calls.clear();
        replyExistingShops("text");
        REQUIRE(storage.sync_schema() ==
                std::map<std::string, sync_schema_result>{{"shops", sync_schema_result::already_in_sync}});
        std::vector<std::string> expected = {"BEGIN"};
        append(expected, readingShops());
        expected.push_back("COMMIT");
        REQUIRE(sentStatements() == expected);
    }
    SECTION("another type: altered in place") {
        LibpqProxy::calls.clear();
        replyExistingShops("character varying(10)");
        REQUIRE(storage.sync_schema() ==
                std::map<std::string, sync_schema_result>{{"shops", sync_schema_result::altered}});
        std::vector<std::string> expected = {"BEGIN"};
        append(expected, readingShops());
        expected.push_back("ALTER TABLE \"shops\" ALTER COLUMN \"name\" TYPE text COLLATE \"default\" USING "
                           "\"name\"::text");
        expected.push_back("COMMIT");
        REQUIRE(sentStatements() == expected);
    }
    SECTION("simulated: the same reading, rolled back, nothing applied") {
        LibpqProxy::calls.clear();
        replyExistingShops("character varying(10)");
        REQUIRE(storage.sync_schema_simulate() ==
                std::map<std::string, sync_schema_result>{{"shops", sync_schema_result::altered}});
        std::vector<std::string> expected = {"BEGIN"};
        append(expected, readingShops());
        expected.push_back("ROLLBACK");
        REQUIRE(sentStatements() == expected);
    }
    SECTION("in a transaction already open: a savepoint of it") {
        LibpqFake::transactionStatus = PQTRANS_INTRANS;
        LibpqProxy::calls.clear();
        replyExistingShops("character varying(10)");
        storage.sync_schema(true);
        std::vector<std::string> expected = {"SAVEPOINT psql_orm_sync_schema"};
        append(expected, readingShops());
        expected.push_back("ALTER TABLE \"shops\" ALTER COLUMN \"name\" TYPE text COLLATE \"default\" USING "
                           "\"name\"::text");
        expected.push_back("RELEASE SAVEPOINT psql_orm_sync_schema");
        REQUIRE(sentStatements() == expected);
        
        LibpqProxy::calls.clear();
        replyExistingShops("text");
        storage.sync_schema_simulate();
        expected = {"SAVEPOINT psql_orm_sync_schema"};
        append(expected, readingShops());
        expected.push_back("ROLLBACK TO SAVEPOINT psql_orm_sync_schema");
        expected.push_back("RELEASE SAVEPOINT psql_orm_sync_schema");
        REQUIRE(sentStatements() == expected);
    }
    REQUIRE(LibpqFake::liveResults == 0);
}

TEST_CASE("sync_schema: a failed statement rolls everything back and is rethrown") {
    LibpqFake::reset();
    auto storage = makeShopStorage();
    storage.open();
    LibpqProxy::calls.clear();
    LibpqFake::Reply failure;
    failure.status = PGRES_FATAL_ERROR;
    failure.errorFields = {{PG_DIAG_SQLSTATE, "42P07"}, {PG_DIAG_MESSAGE_PRIMARY, "relation already exists"}};
    LibpqFake::replies = {LibpqFake::Reply{}, existsReply(false), existsReply(false), LibpqFake::Reply{}, failure};
    REQUIRE_THROWS_MATCHES(storage.sync_schema(),
                           pg_error,
                           Catch::Matchers::Predicate<pg_error>([](const pg_error &error) {
                               return error.code() == sqlstate::duplicate_table;
                           }));
    REQUIRE(sentStatements() ==
            std::vector<std::string>{
                "BEGIN",
                tableExistsSql,
                tableExistsSql,
                "CREATE TABLE \"products\" (\"shop_id\" integer NOT NULL, \"code\" text NOT NULL PRIMARY KEY)",
                "CREATE TABLE \"shops\" (\"id\" integer NOT NULL PRIMARY KEY, \"name\" text NOT NULL)",
                "ROLLBACK",
            });
    REQUIRE(LibpqFake::liveResults == 0);
}

namespace {
    const std::string schemaExistsSql = "SELECT EXISTS (SELECT FROM pg_namespace WHERE nspname = $1)";
}

TEST_CASE("sync_schema of a table in a schema: the schema created first if the database has none") {
    LibpqFake::reset();
    auto storage = make_storage("dbname=app",
                                LibpqFake::make(),
                                make_table<Shop>("shops",
                                                 make_column("id", &Shop::id, primary_key()),
                                                 make_column("name", &Shop::name))
                                    .schema("app"));
    storage.open();
    LibpqProxy::calls.clear();
    const std::map<std::string, sync_schema_result> created = {{"app.shops", sync_schema_result::new_table_created}};
    
    SECTION("no schema yet") {
        LibpqFake::replies = {LibpqFake::Reply{}, existsReply(false), existsReply(false)};
        REQUIRE(storage.sync_schema() == created);
        REQUIRE(sentStatements() ==
                std::vector<std::string>{
                    "BEGIN",
                    schemaExistsSql,
                    tableExistsSql,
                    "CREATE SCHEMA \"app\"",
                    "CREATE TABLE \"app\".\"shops\" (\"id\" integer NOT NULL PRIMARY KEY, \"name\" text NOT NULL)",
                    "COMMIT",
                });
    }
    SECTION("the schema is there: not created again") {
        LibpqFake::replies = {LibpqFake::Reply{}, existsReply(true), existsReply(false)};
        REQUIRE(storage.sync_schema() == created);
        REQUIRE(sentStatements() ==
                std::vector<std::string>{
                    "BEGIN",
                    schemaExistsSql,
                    tableExistsSql,
                    "CREATE TABLE \"app\".\"shops\" (\"id\" integer NOT NULL PRIMARY KEY, \"name\" text NOT NULL)",
                    "COMMIT",
                });
    }
    const auto schemaLookup = std::find_if(LibpqProxy::calls.begin(), LibpqProxy::calls.end(), [](auto &call) {
        return std::holds_alternative<LibpqProxy::PQexecParamsCall>(call);
    });
    REQUIRE(std::get<LibpqProxy::PQexecParamsCall>(*schemaLookup).paramValues ==
            std::vector<std::optional<std::string>>{"app"});
    REQUIRE(LibpqFake::liveResults == 0);
}
