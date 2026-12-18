#include <catch2/catch_all.hpp>

#include <string>
#include <vector>

#include "LibpqFake.hpp"
#include "LibpqProxy.hpp"
#include "psql_orm.hpp"
#include "../framework/algorithm.hpp"
#include "../tests_common.hpp"

using namespace psql_orm;

namespace {
    struct Membership {
        std::string team;
        int32_t userId = 0;
        std::string role;
        int16_t level = 0;
    };
    
    template<class ...Args>
    auto makeMembershipStorage(Args ...args) {
        return make_storage(args...,
                            make_table<Membership>("memberships",
                                                   make_column("team", &Membership::team, primary_key()),
                                                   make_column("role", &Membership::role),
                                                   make_column("user_id", &Membership::userId, primary_key()),
                                                   make_column("level", &Membership::level)));
    }
}

TEST_CASE("composite primary key: every key column in get, remove and update, joined with AND") {
    LibpqFake::reset();
    auto storage = makeMembershipStorage("dbname=app", LibpqFake::make());
    storage.open();
    LibpqProxy::calls.clear();
    storage.update(Membership{"core", 7, "owner", 3});
    storage.remove<Membership>("core", 7);
    LibpqFake::Reply reply;
    reply.status = PGRES_TUPLES_OK;
    reply.columnTypes = {25, 25, 23, 21};
    reply.rows = {{std::string("core"), std::string("owner"), binary("\0\0\0\7"), binary("\0\3")}};
    LibpqFake::replies.push_back(reply);
    //  the ids are converted to the types of the key columns: text and integer; 7 fits integer exactly
    const Membership membership = storage.get<Membership>("core", int64_t(7));
    REQUIRE(membership.team == "core");
    REQUIRE(membership.userId == 7);
    REQUIRE(membership.role == "owner");
    REQUIRE(membership.level == 3);
    
    std::vector<LibpqProxy::Call> expectedCalls = {
        LibpqProxy::PQexecParamsCall{LibpqFake::connection(),
                                     "UPDATE \"memberships\" SET \"role\" = $1, \"level\" = $2 "
                                     "WHERE \"team\" = $3 AND \"user_id\" = $4",
                                     {25, 21, 25, 23},
                                     {"owner", binary("\0\3"), "core", binary("\0\0\0\7")},
                                     {1, 1, 1, 1},
                                     1},
        LibpqProxy::PQresultStatusCall{Ignored()},
        LibpqProxy::PQclearCall{Ignored()},
        LibpqProxy::PQexecParamsCall{LibpqFake::connection(),
                                     "DELETE FROM \"memberships\" WHERE \"team\" = $1 AND \"user_id\" = $2",
                                     {25, 23},
                                     {"core", binary("\0\0\0\7")},
                                     {1, 1},
                                     1},
        LibpqProxy::PQresultStatusCall{Ignored()},
        LibpqProxy::PQclearCall{Ignored()},
        LibpqProxy::PQexecParamsCall{LibpqFake::connection(),
                                     "SELECT \"team\", \"role\", \"user_id\", \"level\" FROM \"memberships\" "
                                     "WHERE \"team\" = $1 AND \"user_id\" = $2",
                                     {25, 23},
                                     {"core", binary("\0\0\0\7")},
                                     {1, 1},
                                     1},
        LibpqProxy::PQresultStatusCall{Ignored()},
        LibpqProxy::PQntuplesCall{Ignored()},
        LibpqProxy::PQnfieldsCall{Ignored()},
        LibpqProxy::PQftypeCall{Ignored(), 0},
        LibpqProxy::PQftypeCall{Ignored(), 1},
        LibpqProxy::PQftypeCall{Ignored(), 2},
        LibpqProxy::PQftypeCall{Ignored(), 3},
    };
    for (int column = 0; column < 4; ++column) {
        append(expectedCalls, LibpqProxy::readValueCalls(0, column));
    }
    append(expectedCalls, {LibpqProxy::PQclearCall{Ignored()}});
    REQUIRE(LibpqProxy::calls == expectedCalls);
    REQUIRE(LibpqFake::liveResults == 0);
}

TEST_CASE("composite primary key: an id that does not fit its key column throws before the query") {
    LibpqFake::reset();
    auto storage = makeMembershipStorage("dbname=app", LibpqFake::make());
    storage.open();
    LibpqProxy::calls.clear();
    const auto outOfRange = [](const std::string &what) {
        return Catch::Matchers::Predicate<std::system_error>([what](const std::system_error &error) {
            return error.code() == orm_error_code::primary_key_out_of_range && error.what() == what;
        });
    };
    //  narrowed to int32_t it would be 7, another row
    const int64_t wide = (int64_t(1) << 32) | 7;
    REQUIRE_THROWS_MATCHES(storage.remove<Membership>("core", wide),
                           std::system_error,
                           outOfRange("column \"user_id\": 4294967303 does not fit integer: "
                                      "Primary key value does not fit the type of its column"));
    REQUIRE_THROWS_MATCHES(storage.get<Membership>("core", wide),
                           std::system_error,
                           outOfRange("column \"user_id\": 4294967303 does not fit integer: "
                                      "Primary key value does not fit the type of its column"));
    REQUIRE_THROWS_MATCHES(storage.get<Membership>("core", int64_t(-2147483649LL)),
                           std::system_error,
                           outOfRange("column \"user_id\": -2147483649 does not fit integer: "
                                      "Primary key value does not fit the type of its column"));
    REQUIRE_THROWS_MATCHES(storage.remove<Membership>("core", uint32_t(4294967295)),
                           std::system_error,
                           outOfRange("column \"user_id\": 4294967295 does not fit integer: "
                                      "Primary key value does not fit the type of its column"));
    REQUIRE(LibpqProxy::calls.empty());
}

TEST_CASE("composite primary key on a real server", "[integration]") {
    const std::string connectionString = testConnectionString();
    execTestSql(connectionString, "DROP TABLE IF EXISTS memberships");
    execTestSql(connectionString,
                "CREATE TABLE memberships (team text, role text NOT NULL, user_id integer, level smallint NOT NULL, "
                "PRIMARY KEY (team, user_id))");
    auto storage = makeMembershipStorage(connectionString);
    storage.insert(Membership{"core", 1, "owner", 3});
    storage.insert(Membership{"core", 2, "member", 1});
    storage.insert(Membership{"docs", 1, "member", 2});
    
    //  only the row with both key values changes
    storage.update(Membership{"core", 2, "maintainer", 2});
    REQUIRE(storage.get<Membership>("core", 2).role == "maintainer");
    REQUIRE(storage.get<Membership>("core", 1).role == "owner");
    REQUIRE(storage.get<Membership>("docs", 1).role == "member");
    REQUIRE(storage.get<Membership>("docs", 1).level == 2);
    
    storage.remove<Membership>("core", 1);
    REQUIRE_THROWS_MATCHES(storage.get<Membership>("core", 1),
                           std::system_error,
                           Catch::Matchers::Predicate<std::system_error>([](const std::system_error &error) {
                               return error.code() == orm_error_code::not_found;
                           }));
    REQUIRE(storage.get<Membership>("docs", 1).team == "docs");
    REQUIRE(storage.get_all<Membership>().size() == 2);
    
    //  (1 << 32) | 2 narrowed to integer would be 2: the row with user_id 2 stays
    REQUIRE_THROWS_AS(storage.remove<Membership>("core", (int64_t(1) << 32) | 2), std::system_error);
    REQUIRE_THROWS_AS(storage.get<Membership>("core", (int64_t(1) << 32) | 2), std::system_error);
    REQUIRE(storage.get<Membership>("core", 2).role == "maintainer");
    REQUIRE(storage.get_all<Membership>().size() == 2);
    execTestSql(connectionString, "DROP TABLE memberships");
}
