#include <catch2/catch_all.hpp>
#include <iostream>

#include "LibpqProxy.hpp"
#include "psql_orm.hpp"
#include "../framework/algorithm.hpp"
#include "../tests_common.hpp"

using namespace psql_orm;

using std::cout;
using std::endl;

TEST_CASE("crud", "[integration]") {
    struct Object {
        int id = 0;
        std::string name;
    };
    
    const std::string connectionString = testConnectionString();
    initTestDb(connectionString);
    
    LibpqProxy::calls.clear();
    decltype(LibpqProxy::calls) expectedCalls;
    auto storage = make_storage(connectionString,
                                LibpqProxy::make(),
                                make_table<Object>("t",
                                                   make_column("id", &Object::id, primary_key()),
                                                   make_column("name", &Object::name)));
    storage.open();
    append(expectedCalls, {
        LibpqProxy::PQconnectdbCall{std::string(connectionString)},
        LibpqProxy::PQstatusCall{Ignored()},
        LibpqProxy::PQparameterStatusCall{Ignored(), "standard_conforming_strings"},
    });
    REQUIRE(LibpqProxy::calls == expectedCalls);
    
    //  insert
    Object object{1, "Hello"};
    storage.insert(object);
    append(expectedCalls, {
        LibpqProxy::PQexecCall{Ignored(), "INSERT INTO \"t\"(id, name) VALUES (1, 'Hello')"},
        LibpqProxy::PQresultStatusCall{Ignored()},
        LibpqProxy::PQclearCall{Ignored()},
    });
    REQUIRE(LibpqProxy::calls == expectedCalls);
    
    //  update
    object.name = "world";
    storage.update(object);
    append(expectedCalls, {
        LibpqProxy::PQexecCall{Ignored(), "UPDATE \"t\" SET name = 'world' WHERE id = 1"},
        LibpqProxy::PQresultStatusCall{Ignored()},
        LibpqProxy::PQclearCall{Ignored()},
    });
    REQUIRE(LibpqProxy::calls == expectedCalls);
    
    //  get
    const Object extratedObject = storage.get<Object>(1);
    REQUIRE(extratedObject.id == object.id);
    REQUIRE(extratedObject.name == object.name);
    append(expectedCalls, {
        LibpqProxy::PQexecCall{Ignored(), "SELECT id, name FROM \"t\" WHERE id = 1"},
        LibpqProxy::PQresultStatusCall{Ignored()},
        LibpqProxy::PQntuplesCall{Ignored()},
        LibpqProxy::PQnfieldsCall{Ignored()},
        LibpqProxy::PQgetvalueCall{Ignored(), 0, 0},
        LibpqProxy::PQgetvalueCall{Ignored(), 0, 1},
        LibpqProxy::PQclearCall{Ignored()}
    });
    REQUIRE(LibpqProxy::calls == expectedCalls);
    
    //  remove
    storage.remove<Object>(1);
    append(expectedCalls, {
        LibpqProxy::PQexecCall{Ignored(), "DELETE FROM \"t\" WHERE id = 1"},
        LibpqProxy::PQresultStatusCall{Ignored()},
        LibpqProxy::PQclearCall{Ignored()},
    });
    REQUIRE(LibpqProxy::calls == expectedCalls);
}
