#include <catch2/catch_all.hpp>

#include "LibpqProxy.hpp"
#include "psql_orm.hpp"
#include "../tests_common.hpp"
#include "../framework/algorithm.hpp"

using namespace psql_orm;

TEST_CASE("remove_all", "[integration]") {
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
    storage.connect();
    
    storage.insert(Object{1, "Inna"});
    
    REQUIRE(storage.get_all<Object>().size() == 1);
    
    LibpqProxy::calls.clear();
    storage.remove_all<Object>();
    append(expectedCalls, {
        LibpqProxy::PQexecCall{Ignored(), "DELETE FROM \"t\""},
        LibpqProxy::PQresultStatusCall{Ignored()},
        LibpqProxy::PQclearCall{Ignored()},
    });
    REQUIRE(LibpqProxy::calls == expectedCalls);
    REQUIRE(storage.get_all<Object>().size() == 0);
}

TEST_CASE("get_all", "[integration]") {
    using Catch::Matchers::UnorderedEquals;
    
    struct Object {
        int id = 0;
        std::string name;
        
        bool operator==(const Object &other) const {
            return this->id == other.id && this->name == other.name;
        }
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
    storage.connect();
    
    //  get 0 objects
    LibpqProxy::calls.clear();
    auto objects = storage.get_all<Object>();
    decltype(objects) expectedObjects;
    append(expectedCalls, {
        LibpqProxy::PQexecCall{Ignored(), "SELECT id, name FROM \"t\""},
        LibpqProxy::PQresultStatusCall{Ignored()},
        LibpqProxy::PQnfieldsCall{Ignored()},
        LibpqProxy::PQntuplesCall{Ignored()},
        LibpqProxy::PQclearCall{Ignored()}
    });
    REQUIRE(LibpqProxy::calls == expectedCalls);
    REQUIRE_THAT(objects, UnorderedEquals(expectedObjects));
    
    //  insert 1 object
    Object object1{1, "Pokeyz"};
    storage.insert(object1);
    expectedObjects.push_back(object1);
    
    //  get 1 object
    LibpqProxy::calls.clear();
    expectedCalls.clear();
    objects = storage.get_all<Object>();
    append(expectedCalls, {
        LibpqProxy::PQexecCall{Ignored(), "SELECT id, name FROM \"t\""},
        LibpqProxy::PQresultStatusCall{Ignored()},
        LibpqProxy::PQnfieldsCall{Ignored()},
        LibpqProxy::PQntuplesCall{Ignored()},
        LibpqProxy::PQgetvalueCall{Ignored(), 0, 0},
        LibpqProxy::PQgetvalueCall{Ignored(), 0, 1},
        LibpqProxy::PQclearCall{Ignored()}
    });
    REQUIRE(LibpqProxy::calls == expectedCalls);
    REQUIRE_THAT(objects, UnorderedEquals(expectedObjects));
    
    //  insert 1 more object
    Object object2{2, "Sertab Erener"};
    storage.insert(object2);
    expectedObjects.push_back(object2);
    
    //  get 2 objects
    LibpqProxy::calls.clear();
    expectedCalls.clear();
    objects = storage.get_all<Object>();
    append(expectedCalls, {
        LibpqProxy::PQexecCall{Ignored(), "SELECT id, name FROM \"t\""},
        LibpqProxy::PQresultStatusCall{Ignored()},
        LibpqProxy::PQnfieldsCall{Ignored()},
        LibpqProxy::PQntuplesCall{Ignored()},
        LibpqProxy::PQgetvalueCall{Ignored(), 0, 0},
        LibpqProxy::PQgetvalueCall{Ignored(), 0, 1},
        LibpqProxy::PQgetvalueCall{Ignored(), 1, 0},
        LibpqProxy::PQgetvalueCall{Ignored(), 1, 1},
        LibpqProxy::PQclearCall{Ignored()}
    });
    REQUIRE(LibpqProxy::calls == expectedCalls);
    REQUIRE_THAT(objects, UnorderedEquals(expectedObjects));
    
    //  insert 1 more object
    Object object3{3, "Becky Hill"};
    storage.insert(object3);
    expectedObjects.push_back(object3);
    
    //  get 3 objects
    LibpqProxy::calls.clear();
    expectedCalls.clear();
    objects = storage.get_all<Object>();
    append(expectedCalls, {
        LibpqProxy::PQexecCall{Ignored(), "SELECT id, name FROM \"t\""},
        LibpqProxy::PQresultStatusCall{Ignored()},
        LibpqProxy::PQnfieldsCall{Ignored()},
        LibpqProxy::PQntuplesCall{Ignored()},
        LibpqProxy::PQgetvalueCall{Ignored(), 0, 0},
        LibpqProxy::PQgetvalueCall{Ignored(), 0, 1},
        LibpqProxy::PQgetvalueCall{Ignored(), 1, 0},
        LibpqProxy::PQgetvalueCall{Ignored(), 1, 1},
        LibpqProxy::PQgetvalueCall{Ignored(), 2, 0},
        LibpqProxy::PQgetvalueCall{Ignored(), 2, 1},
        LibpqProxy::PQclearCall{Ignored()}
    });
    REQUIRE(LibpqProxy::calls == expectedCalls);
    REQUIRE_THAT(objects, UnorderedEquals(expectedObjects));
    
}
