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
    
    const std::string indexSql =
        "SELECT i.indisunique, a.amname::text, i.indnkeyatts::integer, coalesce(pg_get_expr(i.indpred, i.indrelid), "
        "''), coalesce(i.indrelid = to_regclass($2), false) FROM pg_index i JOIN pg_class c ON c.oid = i.indexrelid "
        "JOIN pg_am a ON a.oid = c.relam WHERE i.indexrelid = to_regclass($1)";
    
    const std::string indexColumnsSql =
        "SELECT pg_get_indexdef(i.indexrelid, k, true) FROM pg_index i CROSS JOIN generate_series(1, "
        "i.indnatts::integer) AS k WHERE i.indexrelid = to_regclass($1) ORDER BY k";
    
    LibpqFake::Reply noIndexReply() {
        return rowsReply({16, 25, 23, 25, 16}, {});
    }
    
    LibpqFake::Reply indexReply(const std::string &predicate) {
        return rowsReply({16, 25, 23, 25, 16}, {{binary("\0"), "btree", binary("\0\0\0\1"), predicate, binary("\1")}});
    }
    
    LibpqFake::Reply indexColumnsReply() {
        return rowsReply({25}, {{std::string("name")}});
    }
    
    auto makeIndexedShopStorage() {
        return make_storage("dbname=app",
                            LibpqFake::make(),
                            make_index("shops_name", &Shop::name, where(c(&Shop::id) > 0)),
                            make_table<Shop>("shops",
                                             make_column("id", &Shop::id, primary_key()),
                                             make_column("name", &Shop::name)));
    }
    
    //  the PQexecParams of describe_index, with its two values
    std::vector<std::vector<std::optional<std::string>>> indexLookups() {
        std::vector<std::vector<std::optional<std::string>>> result;
        for (const LibpqProxy::Call &call : LibpqProxy::calls) {
            const auto *execParams = std::get_if<LibpqProxy::PQexecParamsCall>(&call);
            if (execParams && execParams->command == indexSql) {
                result.push_back(execParams->paramValues);
            }
        }
        return result;
    }
}

TEST_CASE("sync_schema of a missing table creates its indexes after the tables") {
    LibpqFake::reset();
    auto storage = makeIndexedShopStorage();
    storage.open();
    LibpqProxy::calls.clear();
    LibpqFake::replies = {LibpqFake::Reply{}, existsReply(false), noIndexReply()};
    REQUIRE(storage.sync_schema() ==
            std::map<std::string, sync_schema_result>{{"shops", sync_schema_result::new_table_created},
                                                      {"shops_name", sync_schema_result::new_table_created}});
    REQUIRE(sentStatements() ==
            std::vector<std::string>{
                "BEGIN",
                tableExistsSql,
                indexSql,
                "CREATE TABLE \"shops\" (\"id\" integer NOT NULL PRIMARY KEY, \"name\" text NOT NULL)",
                "CREATE INDEX \"shops_name\" ON \"shops\" (\"name\") WHERE \"id\" > 0",
                "COMMIT",
            });
    REQUIRE(indexLookups() == std::vector<std::vector<std::optional<std::string>>>{{"\"shops_name\"", "\"shops\""}});
    REQUIRE(LibpqFake::liveResults == 0);
}

TEST_CASE("sync_schema of an index: compared with the same index on the temporary table") {
    LibpqFake::reset();
    auto storage = makeIndexedShopStorage();
    storage.open();
    LibpqProxy::calls.clear();
    replyExistingShops("text");
    
    //  the reading of shops with the reading of its index before the temporary table is dropped
    std::vector<std::string> reading = readingShops();
    reading.pop_back();
    
    SECTION("the same: nothing to do") {
        append(LibpqFake::replies,
               {indexReply("(id > 0)"), indexColumnsReply(), LibpqFake::Reply{}, indexReply("(id > 0)"),
                indexColumnsReply()});
        REQUIRE(storage.sync_schema() ==
                std::map<std::string, sync_schema_result>{{"shops", sync_schema_result::already_in_sync},
                                                          {"shops_name", sync_schema_result::already_in_sync}});
        std::vector<std::string> expected = {"BEGIN"};
        append(expected, reading);
        append(expected,
               {indexSql,
                indexColumnsSql,
                "CREATE INDEX \"psql_orm_sync_schema_index\" ON \"psql_orm_sync_schema\" (\"name\") WHERE \"id\" > 0",
                indexSql,
                indexColumnsSql,
                "DROP INDEX \"psql_orm_sync_schema_index\"",
                "DROP TABLE \"psql_orm_sync_schema\"",
                "COMMIT"});
        REQUIRE(sentStatements() == expected);
        REQUIRE(indexLookups() ==
                std::vector<std::vector<std::optional<std::string>>>{
                    {"\"shops_name\"", "\"shops\""},
                    {"\"psql_orm_sync_schema_index\"", "\"psql_orm_sync_schema\""}});
    }
    SECTION("another predicate: dropped before the tables change, created after them") {
        append(LibpqFake::replies,
               {indexReply(""), indexColumnsReply(), LibpqFake::Reply{}, indexReply("(id > 0)"), indexColumnsReply()});
        REQUIRE(storage.sync_schema() ==
                std::map<std::string, sync_schema_result>{{"shops", sync_schema_result::already_in_sync},
                                                          {"shops_name", sync_schema_result::dropped_and_recreated}});
        std::vector<std::string> expected = {"BEGIN"};
        append(expected, reading);
        append(expected,
               {indexSql,
                indexColumnsSql,
                "CREATE INDEX \"psql_orm_sync_schema_index\" ON \"psql_orm_sync_schema\" (\"name\") WHERE \"id\" > 0",
                indexSql,
                indexColumnsSql,
                "DROP INDEX \"psql_orm_sync_schema_index\"",
                "DROP TABLE \"psql_orm_sync_schema\"",
                "DROP INDEX \"shops_name\"",
                "CREATE INDEX \"shops_name\" ON \"shops\" (\"name\") WHERE \"id\" > 0",
                "COMMIT"});
        REQUIRE(sentStatements() == expected);
    }
    SECTION("simulated: the same reading, rolled back, nothing applied") {
        append(LibpqFake::replies,
               {indexReply(""), indexColumnsReply(), LibpqFake::Reply{}, indexReply("(id > 0)"), indexColumnsReply()});
        REQUIRE(storage.sync_schema_simulate() ==
                std::map<std::string, sync_schema_result>{{"shops", sync_schema_result::already_in_sync},
                                                          {"shops_name", sync_schema_result::dropped_and_recreated}});
        const std::vector<std::string> sent = sentStatements();
        REQUIRE(sent.back() == "ROLLBACK");
        REQUIRE(std::find(sent.begin(), sent.end(), "DROP INDEX \"shops_name\"") == sent.end());
    }
    SECTION("an index the database does not have: created, no temporary index") {
        append(LibpqFake::replies, {noIndexReply()});
        REQUIRE(storage.sync_schema() ==
                std::map<std::string, sync_schema_result>{{"shops", sync_schema_result::already_in_sync},
                                                          {"shops_name", sync_schema_result::new_table_created}});
        std::vector<std::string> expected = {"BEGIN"};
        append(expected, reading);
        append(expected,
               {indexSql,
                "DROP TABLE \"psql_orm_sync_schema\"",
                "CREATE INDEX \"shops_name\" ON \"shops\" (\"name\") WHERE \"id\" > 0",
                "COMMIT"});
        REQUIRE(sentStatements() == expected);
    }
    REQUIRE(LibpqFake::liveResults == 0);
}

namespace {
    struct Folded {
        int id = 0;
        std::string name;
        std::string folded;
    };
    
    const std::string indexReadsSql =
        "SELECT a.attname::text FROM pg_depend d JOIN pg_attribute a ON a.attrelid = d.refobjid AND a.attnum = "
        "d.refobjsubid WHERE d.classid = 'pg_class'::regclass AND d.objid = to_regclass($1) AND d.refclassid = "
        "'pg_class'::regclass AND d.refobjsubid > 0 ORDER BY a.attnum";
    
    //  folded in the database as lower(name), its declaration as the temporary table upper(name)
    void replyExistingFolded() {
        LibpqFake::replies.push_back(LibpqFake::Reply{});
        LibpqFake::replies.push_back(existsReply(true));
        LibpqFake::replies.push_back(
            columnsReply({{"id", "integer", "", binary("\1"), "", "", "", ""},
                          {"name", "text", "default", binary("\1"), "", "", "", ""},
                          {"folded", "text", "default", binary("\1"), "", "s", "lower(name)", "\"name\""}}));
        LibpqFake::replies.push_back(constraintsReply({{"p", "folded_pkey", "\"id\"", "", "", "", " ", " "}}));
        LibpqFake::replies.push_back(LibpqFake::Reply{});
        LibpqFake::replies.push_back(
            columnsReply({{"id", "integer", "", binary("\1"), "", "", "", ""},
                          {"name", "text", "default", binary("\1"), "", "", "", ""},
                          {"folded", "text", "default", binary("\1"), "", "s", "upper(name)", "\"name\""}}));
        LibpqFake::replies.push_back(
            constraintsReply({{"p", "psql_orm_sync_schema_pkey", "\"id\"", "", "", "", " ", " "}}));
    }
}

TEST_CASE("sync_schema of an index on a column dropped and added again: the index is created again") {
    LibpqFake::reset();
    auto storage =
        make_storage("dbname=app",
                     LibpqFake::make(),
                     make_table<Folded>("folded",
                                        make_column("id", &Folded::id, primary_key()),
                                        make_column("name", &Folded::name),
                                        make_column("folded",
                                                    &Folded::folded,
                                                    generated_always_as(upper(&Folded::name)).stored())),
                     make_index("folded_folded", &Folded::folded));
    storage.open();
    LibpqProxy::calls.clear();
    replyExistingFolded();
    
    //  the same index in the database and on the temporary table: only the columns it reads tell
    append(LibpqFake::replies,
           {indexReply(""),
            rowsReply({25}, {{std::string("folded")}}),
            rowsReply({25}, {{std::string("folded")}}),
            LibpqFake::Reply{},
            indexReply(""),
            rowsReply({25}, {{std::string("folded")}})});
    const std::map<std::string, sync_schema_result> planned = {
        {"folded", sync_schema_result::altered},
        {"folded_folded", sync_schema_result::dropped_and_recreated}};
    std::vector<std::string> expected = {
        "BEGIN",
        tableExistsSql,
        columnsSql,
        constraintsSql,
        "CREATE TEMPORARY TABLE \"psql_orm_sync_schema\" (\"id\" integer NOT NULL PRIMARY KEY, \"name\" text NOT "
        "NULL, \"folded\" text NOT NULL GENERATED ALWAYS AS (upper(\"name\")) STORED)",
        columnsSql,
        constraintsSql,
        indexSql,
        indexColumnsSql,
        indexReadsSql,
        "CREATE INDEX \"psql_orm_sync_schema_index\" ON \"psql_orm_sync_schema\" (\"folded\")",
        indexSql,
        indexColumnsSql,
        "DROP INDEX \"psql_orm_sync_schema_index\"",
        "DROP TABLE \"psql_orm_sync_schema\""};
    
    SECTION("the index is dropped before the column and created after it is added again") {
        REQUIRE(storage.sync_schema() == planned);
        append(expected,
               {"DROP INDEX \"folded_folded\"",
                "ALTER TABLE \"folded\" DROP COLUMN \"folded\"",
                "ALTER TABLE \"folded\" ADD COLUMN \"folded\" text NOT NULL GENERATED ALWAYS AS (upper(\"name\")) "
                "STORED",
                "CREATE INDEX \"folded_folded\" ON \"folded\" (\"folded\")",
                "COMMIT"});
        REQUIRE(sentStatements() == expected);
    }
    SECTION("simulated: the same plan, rolled back") {
        REQUIRE(storage.sync_schema_simulate() == planned);
        expected.push_back("ROLLBACK");
        REQUIRE(sentStatements() == expected);
    }
    REQUIRE(LibpqFake::liveResults == 0);
}

TEST_CASE("sync_schema of a table in a schema: the schema created first if the database has none") {
    LibpqFake::reset();
    auto storage = make_storage("dbname=app",
                                LibpqFake::make(),
                                make_table<Shop>("shops",
                                                 make_column("id", &Shop::id, primary_key()),
                                                 make_column("name", &Shop::name))
                                    .schema("app"),
                                make_unique_index("shops_name", &Shop::name));
    storage.open();
    LibpqProxy::calls.clear();
    const std::map<std::string, sync_schema_result> created = {
        {"app.shops", sync_schema_result::new_table_created},
        {"app.shops_name", sync_schema_result::new_table_created}};
    
    SECTION("no schema yet") {
        LibpqFake::replies = {LibpqFake::Reply{}, existsReply(false), existsReply(false), noIndexReply()};
        REQUIRE(storage.sync_schema() == created);
        REQUIRE(sentStatements() ==
                std::vector<std::string>{
                    "BEGIN",
                    schemaExistsSql,
                    tableExistsSql,
                    indexSql,
                    "CREATE SCHEMA \"app\"",
                    "CREATE TABLE \"app\".\"shops\" (\"id\" integer NOT NULL PRIMARY KEY, \"name\" text NOT NULL)",
                    "CREATE UNIQUE INDEX \"shops_name\" ON \"app\".\"shops\" (\"name\")",
                    "COMMIT",
                });
        REQUIRE(indexLookups() ==
                std::vector<std::vector<std::optional<std::string>>>{{"\"app\".\"shops_name\"", "\"app\".\"shops\""}});
    }
    SECTION("the schema is there: not created again") {
        LibpqFake::replies = {LibpqFake::Reply{}, existsReply(true), existsReply(false), noIndexReply()};
        REQUIRE(storage.sync_schema() == created);
        REQUIRE(sentStatements() ==
                std::vector<std::string>{
                    "BEGIN",
                    schemaExistsSql,
                    tableExistsSql,
                    indexSql,
                    "CREATE TABLE \"app\".\"shops\" (\"id\" integer NOT NULL PRIMARY KEY, \"name\" text NOT NULL)",
                    "CREATE UNIQUE INDEX \"shops_name\" ON \"app\".\"shops\" (\"name\")",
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
