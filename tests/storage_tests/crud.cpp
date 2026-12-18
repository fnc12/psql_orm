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
    REQUIRE(storage.insert(object) == 1);
    append(expectedCalls, {
        LibpqProxy::PQexecParamsCall{Ignored(),
                                     "INSERT INTO \"t\" (\"id\", \"name\") VALUES ($1, $2) RETURNING \"id\"",
                                     {23, 25},
                                     {binary("\0\0\0\1"), "Hello"},
                                     {1, 1},
                                     1},
        LibpqProxy::PQresultStatusCall{Ignored()},
        LibpqProxy::PQnfieldsCall{Ignored()},
        LibpqProxy::PQftypeCall{Ignored(), 0},
        LibpqProxy::PQntuplesCall{Ignored()},
    });
    append(expectedCalls, LibpqProxy::readValueCalls(0, 0));
    append(expectedCalls, {
        LibpqProxy::PQclearCall{Ignored()},
    });
    REQUIRE(LibpqProxy::calls == expectedCalls);
    
    //  update
    object.name = "world";
    storage.update(object);
    append(expectedCalls, {
        LibpqProxy::PQexecParamsCall{Ignored(),
                                     "UPDATE \"t\" SET \"name\" = $1 WHERE \"id\" = $2",
                                     {25, 23},
                                     {"world", binary("\0\0\0\1")},
                                     {1, 1},
                                     1},
        LibpqProxy::PQresultStatusCall{Ignored()},
        LibpqProxy::PQclearCall{Ignored()},
    });
    REQUIRE(LibpqProxy::calls == expectedCalls);
    
    //  get
    const Object extratedObject = storage.get<Object>(1);
    REQUIRE(extratedObject.id == object.id);
    REQUIRE(extratedObject.name == object.name);
    append(expectedCalls, {
        LibpqProxy::PQexecParamsCall{Ignored(),
                                     "SELECT \"id\", \"name\" FROM \"t\" WHERE \"id\" = $1",
                                     {23},
                                     {binary("\0\0\0\1")},
                                     {1},
                                     1},
        LibpqProxy::PQresultStatusCall{Ignored()},
        LibpqProxy::PQntuplesCall{Ignored()},
        LibpqProxy::PQnfieldsCall{Ignored()},
        LibpqProxy::PQftypeCall{Ignored(), 0},
        LibpqProxy::PQftypeCall{Ignored(), 1},
    });
    append(expectedCalls, LibpqProxy::readValueCalls(0, 0));
    append(expectedCalls, LibpqProxy::readValueCalls(0, 1));
    append(expectedCalls, {
        LibpqProxy::PQclearCall{Ignored()},
    });
    REQUIRE(LibpqProxy::calls == expectedCalls);
    
    //  remove
    storage.remove<Object>(1);
    append(expectedCalls, {
        LibpqProxy::PQexecParamsCall{Ignored(),
                                     "DELETE FROM \"t\" WHERE \"id\" = $1",
                                     {23},
                                     {binary("\0\0\0\1")},
                                     {1},
                                     1},
        LibpqProxy::PQresultStatusCall{Ignored()},
        LibpqProxy::PQclearCall{Ignored()},
    });
    REQUIRE(LibpqProxy::calls == expectedCalls);
    REQUIRE_THROWS_MATCHES(storage.get<Object>(1),
                           std::system_error,
                           Catch::Matchers::Predicate<std::system_error>([](const std::system_error &error) {
                               return error.code() == orm_error_code::not_found;
                           }));
}
