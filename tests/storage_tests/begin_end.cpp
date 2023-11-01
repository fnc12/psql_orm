#include <catch2/catch_all.hpp>

#include "LibpqProxy.hpp"
#include "psql_orm.hpp"

using namespace psql_orm;

TEST_CASE("begin end") {
    LibpqProxy::calls.clear();
    decltype(LibpqProxy::calls) expectedCalls;
    const std::string_view connectionString = "dbname = postgres";
    {
        auto storage = make_storage(connectionString, LibpqProxy::make());
        
        REQUIRE(LibpqProxy::calls.empty());
        
        storage.connect();
        expectedCalls.push_back(LibpqProxy::PQconnectdbCall{std::string(connectionString)});
        expectedCalls.push_back(LibpqProxy::PQstatusCall{Ignored()});
        REQUIRE(LibpqProxy::calls == expectedCalls);
        
        storage.begin();
        expectedCalls.push_back(LibpqProxy::PQexecCall{Ignored(), "BEGIN"});
        expectedCalls.push_back(LibpqProxy::PQresultStatusCall{Ignored()});
        expectedCalls.push_back(LibpqProxy::PQclearCall{Ignored()});
        REQUIRE(LibpqProxy::calls == expectedCalls);
        
        storage.end();
        expectedCalls.push_back(LibpqProxy::PQexecCall{Ignored(), "END"});
        expectedCalls.push_back(LibpqProxy::PQclearCall{Ignored()});
        REQUIRE(LibpqProxy::calls == expectedCalls);
    }
    
    expectedCalls.push_back(LibpqProxy::PQfinishCall{Ignored()});
    REQUIRE(LibpqProxy::calls == expectedCalls);
}
