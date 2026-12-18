#include <catch2/catch_all.hpp>

#include <optional>
#include <string>

#include "LibpqFake.hpp"
#include "LibpqProxy.hpp"
#include "psql_orm.hpp"
#include "../framework/algorithm.hpp"
#include "../tests_common.hpp"

using namespace psql_orm;

namespace {
    struct User {
        int id = 0;
        std::string name;
        std::optional<double> score;
    };
    
    auto makeFakeStorage() {
        return make_storage("dbname=app",
                            LibpqFake::make(),
                            make_table<User>("users",
                                             make_column("id", &User::id, primary_key()),
                                             make_column("name", &User::name),
                                             make_column("score", &User::score)));
    }
    
    LibpqFake::Reply rows(std::vector<Oid> columnTypes, std::vector<std::vector<std::optional<std::string>>> values) {
        LibpqFake::Reply reply;
        reply.status = PGRES_TUPLES_OK;
        reply.columnTypes = std::move(columnTypes);
        reply.rows = std::move(values);
        return reply;
    }
    
    auto isTypeMismatch(std::string message) {
        return Catch::Matchers::Predicate<std::system_error>([message](const std::system_error &error) {
            return error.code() == orm_error_code::type_mismatch && std::string(error.what()) == message;
        });
    }
}

TEST_CASE("result: values are read from the binary format, NULL into std::optional") {
    LibpqFake::reset();
    auto storage = makeFakeStorage();
    storage.open();
    LibpqProxy::calls.clear();
    LibpqFake::replies.push_back(rows({23, 1043, 701},
                                      {
                                          {binary("\0\0\0\1"), std::string("Ann"), binary("\x3f\xf8\0\0\0\0\0\0")},
                                          {binary("\xff\xff\xff\xfe"), std::string(""), std::nullopt},
                                      }));
    const auto users = storage.get_all<User>();
    REQUIRE(users.size() == 2);
    REQUIRE(users[0].id == 1);
    REQUIRE(users[0].name == "Ann");
    REQUIRE(users[0].score == 1.5);
    REQUIRE(users[1].id == -2);
    REQUIRE(users[1].name == "");
    REQUIRE_FALSE(users[1].score.has_value());
    
    std::vector<LibpqProxy::Call> expectedCalls = {
        LibpqProxy::PQexecParamsCall{LibpqFake::connection(),
                                     "SELECT \"id\", \"name\", \"score\" FROM \"users\"",
                                     {},
                                     {},
                                     {},
                                     1},
        LibpqProxy::PQresultStatusCall{Ignored()},
        LibpqProxy::PQnfieldsCall{Ignored()},
        LibpqProxy::PQftypeCall{Ignored(), 0},
        LibpqProxy::PQftypeCall{Ignored(), 1},
        LibpqProxy::PQftypeCall{Ignored(), 2},
        LibpqProxy::PQntuplesCall{Ignored()},
    };
    append(expectedCalls, LibpqProxy::readValueCalls(0, 0));
    append(expectedCalls, LibpqProxy::readValueCalls(0, 1));
    append(expectedCalls, LibpqProxy::readValueCalls(0, 2));
    append(expectedCalls, LibpqProxy::readValueCalls(1, 0));
    append(expectedCalls, LibpqProxy::readValueCalls(1, 1));
    append(expectedCalls, {
        LibpqProxy::PQgetisnullCall{Ignored(), 1, 2},
        LibpqProxy::PQclearCall{Ignored()},
    });
    REQUIRE(LibpqProxy::calls == expectedCalls);
    REQUIRE(LibpqFake::liveResults == 0);
}

TEST_CASE("result: a column of another type is type_mismatch, before any row is read") {
    LibpqFake::reset();
    auto storage = makeFakeStorage();
    storage.open();
    LibpqProxy::calls.clear();
    LibpqFake::replies.push_back(rows({20, 25, 701}, {{binary("\0\0\0\0\0\0\0\1"), std::string("Ann"), std::nullopt}}));
    REQUIRE_THROWS_MATCHES(storage.get_all<User>(),
                           std::system_error,
                           isTypeMismatch("column \"id\": type OID 20 received, 23 (integer) expected: "
                                          "Type of a result column does not match the C++ type"));
    const std::vector<LibpqProxy::Call> expectedCalls = {
        LibpqProxy::PQexecParamsCall{LibpqFake::connection(),
                                     "SELECT \"id\", \"name\", \"score\" FROM \"users\"",
                                     {},
                                     {},
                                     {},
                                     1},
        LibpqProxy::PQresultStatusCall{Ignored()},
        LibpqProxy::PQnfieldsCall{Ignored()},
        LibpqProxy::PQftypeCall{Ignored(), 0},
        LibpqProxy::PQclearCall{Ignored()},
    };
    REQUIRE(LibpqProxy::calls == expectedCalls);
    REQUIRE(LibpqFake::liveResults == 0);
    
    //  std::optional<double> checks the type of double
    LibpqFake::replies.push_back(rows({23, 25, 700}, {}));
    REQUIRE_THROWS_MATCHES(storage.get_all<User>(),
                           std::system_error,
                           isTypeMismatch("column \"score\": type OID 700 received, 701 (double precision) expected: "
                                          "Type of a result column does not match the C++ type"));
}

TEST_CASE("result: NULL into a type that is not nullable is type_mismatch") {
    LibpqFake::reset();
    auto storage = makeFakeStorage();
    storage.open();
    LibpqFake::replies.push_back(rows({23, 25, 701}, {{binary("\0\0\0\1"), std::nullopt, std::nullopt}}));
    REQUIRE_THROWS_MATCHES(storage.get<User>(1),
                           std::system_error,
                           isTypeMismatch("column \"name\": NULL received, the C++ type is not nullable "
                                          "(use std::optional): Type of a result column does not match the C++ type"));
    REQUIRE(LibpqFake::liveResults == 0);
}

TEST_CASE("result: a wrong number of columns is column_count_mismatch") {
    LibpqFake::reset();
    auto storage = makeFakeStorage();
    storage.open();
    LibpqFake::replies.push_back(rows({23, 25}, {}));
    REQUIRE_THROWS_MATCHES(storage.get_all<User>(),
                           std::system_error,
                           Catch::Matchers::Predicate<std::system_error>([](const std::system_error &error) {
                               return error.code() == orm_error_code::column_count_mismatch &&
                                   std::string(error.what()) == "2 received, 3 expected: Number of result columns "
                                                                "does not match the number of mapped columns";
                           }));
    REQUIRE(LibpqFake::liveResults == 0);
}

TEST_CASE("parameters: std::optional goes as NULL with the OID of its type") {
    LibpqFake::reset();
    auto storage = makeFakeStorage();
    storage.open();
    LibpqProxy::calls.clear();
    LibpqFake::replies.push_back(rows({23}, {{binary("\0\0\0\3")}}));
    REQUIRE(storage.insert(User{3, "it's \"me\"", std::nullopt}) == 3);
    storage.update(User{3, "x", 0.5});
    std::vector<LibpqProxy::Call> expectedCalls = {
        LibpqProxy::PQexecParamsCall{LibpqFake::connection(),
                                     "INSERT INTO \"users\" (\"id\", \"name\", \"score\") VALUES ($1, $2, $3) "
                                     "RETURNING \"id\"",
                                     {23, 25, 701},
                                     {binary("\0\0\0\3"), "it's \"me\"", std::nullopt},
                                     {1, 1, 1},
                                     1},
        LibpqProxy::PQresultStatusCall{Ignored()},
        LibpqProxy::PQnfieldsCall{Ignored()},
        LibpqProxy::PQftypeCall{Ignored(), 0},
        LibpqProxy::PQntuplesCall{Ignored()},
    };
    append(expectedCalls, LibpqProxy::readValueCalls(0, 0));
    append(expectedCalls, {
        LibpqProxy::PQclearCall{Ignored()},
        LibpqProxy::PQexecParamsCall{LibpqFake::connection(),
                                     "UPDATE \"users\" SET \"name\" = $1, \"score\" = $2 WHERE \"id\" = $3",
                                     {25, 701, 23},
                                     {"x", binary("\x3f\xe0\0\0\0\0\0\0"), binary("\0\0\0\3")},
                                     {1, 1, 1},
                                     1},
        LibpqProxy::PQresultStatusCall{Ignored()},
        LibpqProxy::PQclearCall{Ignored()},
    });
    REQUIRE(LibpqProxy::calls == expectedCalls);
}

TEST_CASE("identifiers are quoted everywhere") {
    struct Odd {
        int64_t order = 0;
        std::string select;
    };
    LibpqFake::reset();
    auto storage = make_storage("dbname=app",
                                LibpqFake::make(),
                                make_table<Odd>("my \"odd\" table",
                                                make_column("order", &Odd::order, primary_key()),
                                                make_column("Select", &Odd::select)));
    storage.open();
    LibpqProxy::calls.clear();
    LibpqFake::replies.push_back(rows({20}, {{binary("\0\0\0\0\0\0\0\1")}}));
    storage.insert(Odd{1, "a"});
    storage.update(Odd{1, "b"});
    storage.remove<Odd>(1);
    storage.remove_all<Odd>();
    LibpqFake::replies.push_back(rows({20, 25}, {}));
    REQUIRE(storage.get_all<Odd>().empty());
    LibpqFake::replies.push_back(rows({20, 25}, {{binary("\0\0\0\0\0\0\0\1"), std::string("b")}}));
    REQUIRE(storage.get<Odd>(1).select == "b");
    
    std::vector<std::string> commands;
    for (auto &call : LibpqProxy::calls) {
        if (auto execParamsCall = std::get_if<LibpqProxy::PQexecParamsCall>(&call)) {
            commands.push_back(execParamsCall->command);
        }
    }
    const std::vector<std::string> expectedCommands = {
        "INSERT INTO \"my \"\"odd\"\" table\" (\"order\", \"Select\") VALUES ($1, $2) RETURNING \"order\"",
        "UPDATE \"my \"\"odd\"\" table\" SET \"Select\" = $1 WHERE \"order\" = $2",
        "DELETE FROM \"my \"\"odd\"\" table\" WHERE \"order\" = $1",
        "DELETE FROM \"my \"\"odd\"\" table\"",
        "SELECT \"order\", \"Select\" FROM \"my \"\"odd\"\" table\"",
        "SELECT \"order\", \"Select\" FROM \"my \"\"odd\"\" table\" WHERE \"order\" = $1",
    };
    REQUIRE(commands == expectedCommands);
}
