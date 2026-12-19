#include <catch2/catch_all.hpp>

#include <string>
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
    LibpqProxy::PQexecParamsCall utilityStatement(std::string sql) {
        return {LibpqFake::connection(), std::move(sql), {}, {}, {}, 1};
    }
    
    std::vector<LibpqProxy::Call> commandCalls(LibpqProxy::PQexecParamsCall call) {
        return {call, LibpqProxy::PQresultStatusCall{Ignored()}, LibpqProxy::PQclearCall{Ignored()}};
    }
    
    //  a statement with RETURNING one column and the reading of its one row
    std::vector<LibpqProxy::Call> returningOneCalls(LibpqProxy::PQexecParamsCall call) {
        std::vector<LibpqProxy::Call> result = {call,
                                                LibpqProxy::PQresultStatusCall{Ignored()},
                                                LibpqProxy::PQnfieldsCall{Ignored()},
                                                LibpqProxy::PQftypeCall{Ignored(), 0},
                                                LibpqProxy::PQntuplesCall{Ignored()}};
        append(result, LibpqProxy::readValueCalls(0, 0));
        result.push_back(LibpqProxy::PQclearCall{Ignored()});
        return result;
    }
    
    LibpqFake::Reply oneValue(Oid type, std::string value) {
        LibpqFake::Reply reply;
        reply.status = PGRES_TUPLES_OK;
        reply.columnTypes = {type};
        reply.rows = {{std::move(value)}};
        return reply;
    }
}

TEST_CASE("drop_table and drop_table_if_exists: one utility statement each, without parameters") {
    LibpqFake::reset();
    auto storage = makeSchemaStorage("dbname=app", LibpqFake::make());
    storage.open();
    LibpqProxy::calls.clear();
    storage.drop_table<OrderLine>();
    storage.drop_table("old \"logs\"");
    storage.drop_table_if_exists("archive");
    
    std::vector<LibpqProxy::Call> expectedCalls;
    append(expectedCalls, commandCalls(utilityStatement("DROP TABLE \"order lines\"")));
    append(expectedCalls, commandCalls(utilityStatement("DROP TABLE \"old \"\"logs\"\"\"")));
    append(expectedCalls, commandCalls(utilityStatement("DROP TABLE IF EXISTS \"archive\"")));
    REQUIRE(LibpqProxy::calls == expectedCalls);
    REQUIRE(LibpqFake::liveResults == 0);
}

TEST_CASE("insert leaves identity and generated columns to the server") {
    LibpqFake::reset();
    auto storage = makeSchemaStorage("dbname=app", LibpqFake::make());
    storage.open();
    LibpqProxy::calls.clear();
    LibpqFake::replies.push_back(oneValue(20, binary("\0\0\0\0\0\0\0\x0b")));
    LibpqFake::replies.push_back(oneValue(23, binary("\0\0\0\1")));
    LibpqFake::replies.push_back(oneValue(25, "T-1"));
    LibpqFake::replies.push_back(oneValue(20, binary("\0\0\0\0\0\0\0\x0c")));
    //  the key as the server has it, not as the object had it
    REQUIRE(storage.insert(Department{5, "R&D"}) == 11);
    REQUIRE(storage.insert(Item{1, 2.5, 3, std::nullopt, 99, "n", true}) == 1);
    REQUIRE(storage.insert(Ticket{"T-1", 10, 20}) == "T-1");
    REQUIRE(storage.insert(Counter{3, 6}) == 12);
    
    std::vector<LibpqProxy::Call> expectedCalls;
    append(expectedCalls,
           returningOneCalls({LibpqFake::connection(),
                              "INSERT INTO \"departments\" (\"name\") VALUES ($1) RETURNING \"id\"",
                              {25},
                              {"R&D"},
                              {1},
                              1}));
    append(expectedCalls,
           returningOneCalls({LibpqFake::connection(),
                              "INSERT INTO \"items\" (\"id\", \"price\", \"quantity\", \"discount\", \"note\", "
                              "\"active\") VALUES ($1, $2, $3, $4, $5, $6) RETURNING \"id\"",
                              {23, 701, 23, 701, 25, 16},
                              {binary("\0\0\0\1"), binary("\x40\x04\0\0\0\0\0\0"), binary("\0\0\0\3"),
                               std::nullopt, "n", binary("\1")},
                              {1, 1, 1, 1, 1, 1},
                              1}));
    append(expectedCalls,
           returningOneCalls({LibpqFake::connection(),
                              "INSERT INTO \"tickets\" (\"code\") VALUES ($1) RETURNING \"code\"",
                              {25},
                              {"T-1"},
                              {1},
                              1}));
    append(expectedCalls,
           returningOneCalls(utilityStatement("INSERT INTO \"counters\" DEFAULT VALUES RETURNING \"id\"")));
    REQUIRE(LibpqProxy::calls == expectedCalls);
}

TEST_CASE("update sets neither generated columns nor identity().always() ones") {
    LibpqFake::reset();
    auto storage = makeSchemaStorage("dbname=app", LibpqFake::make());
    storage.open();
    LibpqProxy::calls.clear();
    storage.update(Item{1, 2.5, 3, 0.5, 99, "n", false});
    storage.update(Ticket{"T-1", 10, 20});
    //  nothing but the key and a generated column: nothing to send
    storage.update(Counter{3, 6});
    
    std::vector<LibpqProxy::Call> expectedCalls;
    append(expectedCalls,
           commandCalls({LibpqFake::connection(),
                         "UPDATE \"items\" SET \"price\" = $1, \"quantity\" = $2, \"discount\" = $3, \"note\" = $4, "
                         "\"active\" = $5 WHERE \"id\" = $6",
                         {701, 23, 701, 25, 16, 23},
                         {binary("\x40\x04\0\0\0\0\0\0"), binary("\0\0\0\3"), binary("\x3f\xe0\0\0\0\0\0\0"), "n",
                          binary("\0"), binary("\0\0\0\1")},
                         {1, 1, 1, 1, 1, 1},
                         1}));
    append(expectedCalls,
           commandCalls({LibpqFake::connection(),
                         "UPDATE \"tickets\" SET \"sequence\" = $1 WHERE \"code\" = $2",
                         {23, 25},
                         {binary("\0\0\0\x14"), "T-1"},
                         {1, 1},
                         1}));
    REQUIRE(LibpqProxy::calls == expectedCalls);
}

TEST_CASE("primary_key(...) of the table: get, remove and update take the ids in its order") {
    LibpqFake::reset();
    auto storage = makeSchemaStorage("dbname=app", LibpqFake::make());
    storage.open();
    LibpqProxy::calls.clear();
    storage.update(Product{7, "A-1", "Pen"});
    storage.remove<Product>("A-1", 7);
    
    std::vector<LibpqProxy::Call> expectedCalls;
    append(expectedCalls,
           commandCalls({LibpqFake::connection(),
                         "UPDATE \"products\" SET \"title\" = $1 WHERE \"code\" = $2 AND \"shop_id\" = $3",
                         {25, 25, 23},
                         {"Pen", "A-1", binary("\0\0\0\7")},
                         {1, 1, 1},
                         1}));
    append(expectedCalls,
           commandCalls({LibpqFake::connection(),
                         "DELETE FROM \"products\" WHERE \"code\" = $1 AND \"shop_id\" = $2",
                         {25, 23},
                         {"A-1", binary("\0\0\0\7")},
                         {1, 1},
                         1}));
    REQUIRE(LibpqProxy::calls == expectedCalls);
    
    LibpqProxy::calls.clear();
    LibpqFake::Reply reply;
    reply.status = PGRES_TUPLES_OK;
    reply.columnTypes = {23, 25, 25};
    reply.rows = {{binary("\0\0\0\7"), std::string("A-1"), std::string("Pen")}};
    LibpqFake::replies.push_back(reply);
    const Product product = storage.get<Product>("A-1", 7);
    REQUIRE(product.shopId == 7);
    REQUIRE(product.code == "A-1");
    REQUIRE(product.title == "Pen");
    REQUIRE(LibpqProxy::calls.front() ==
            LibpqProxy::Call(LibpqProxy::PQexecParamsCall{LibpqFake::connection(),
                                                          "SELECT \"shop_id\", \"code\", \"title\" FROM \"products\" "
                                                          "WHERE \"code\" = $1 AND \"shop_id\" = $2",
                                                          {25, 23},
                                                          {"A-1", binary("\0\0\0\7")},
                                                          {1, 1},
                                                          1}));
    REQUIRE(LibpqFake::liveResults == 0);
}
