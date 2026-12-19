#include <catch2/catch_all.hpp>

#include "LibpqProxy.hpp"
#include "psql_orm.hpp"
#include "../tests_common.hpp"

using namespace psql_orm;

TEST_CASE("begin_transaction commit", "[integration]") {
    LibpqProxy::calls.clear();
    decltype(LibpqProxy::calls) expectedCalls;
    const std::string connectionString = testConnectionString();
    {
        auto storage = make_storage(connectionString, LibpqProxy::make());
        
        REQUIRE(LibpqProxy::calls.empty());
        
        storage.open();
        expectedCalls.push_back(LibpqProxy::PQconnectdbCall{std::string(connectionString)});
        expectedCalls.push_back(LibpqProxy::PQstatusCall{Ignored()});
        expectedCalls.push_back(LibpqProxy::PQparameterStatusCall{Ignored(), "standard_conforming_strings"});
        REQUIRE(LibpqProxy::calls == expectedCalls);
        
        storage.begin_transaction();
        expectedCalls.push_back(LibpqProxy::PQexecCall{Ignored(), "BEGIN"});
        expectedCalls.push_back(LibpqProxy::PQresultStatusCall{Ignored()});
        expectedCalls.push_back(LibpqProxy::PQclearCall{Ignored()});
        REQUIRE(LibpqProxy::calls == expectedCalls);
        
        storage.commit();
        expectedCalls.push_back(LibpqProxy::PQtransactionStatusCall{Ignored()});
        expectedCalls.push_back(LibpqProxy::PQexecCall{Ignored(), "COMMIT"});
        expectedCalls.push_back(LibpqProxy::PQresultStatusCall{Ignored()});
        expectedCalls.push_back(LibpqProxy::PQclearCall{Ignored()});
        REQUIRE(LibpqProxy::calls == expectedCalls);
    }
    
    expectedCalls.push_back(LibpqProxy::PQfinishCall{Ignored()});
    REQUIRE(LibpqProxy::calls == expectedCalls);
}
