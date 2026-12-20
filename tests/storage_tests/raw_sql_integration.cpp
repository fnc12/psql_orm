#include <catch2/catch_all.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include "psql_orm.hpp"
#include "../tests_common.hpp"

using namespace psql_orm;

namespace {
    struct Visitor {
        int64_t id = 0;
        std::string name;
        int32_t age = 0;
    };
    
    auto makeVisitorStorage(const std::string &connectionString) {
        return make_storage(connectionString,
                            make_table<Visitor>("raw_visitors",
                                                make_column("id", &Visitor::id, primary_key(), identity()),
                                                make_column("name", &Visitor::name),
                                                make_column("age", &Visitor::age)));
    }
}

TEST_CASE("execute_sql and select_sql: what the DSL does not cover", "[integration]") {
    const std::string connectionString = testConnectionString();
    execTestSql(connectionString, "DROP VIEW IF EXISTS raw_adults");
    execTestSql(connectionString, "DROP TABLE IF EXISTS raw_visitors CASCADE");
    execTestSql(connectionString, "DROP SEQUENCE IF EXISTS raw_tickets");
    auto storage = makeVisitorStorage(connectionString);
    storage.sync_schema();
    storage.insert(Visitor{0, "ann", 30});
    storage.insert(Visitor{0, "bob", 12});
    storage.insert(Visitor{0, "it's", 45});
    
    //  a view and a sequence in one text, without values
    storage.execute_sql("CREATE VIEW raw_adults AS SELECT id, name FROM raw_visitors WHERE age >= 18; "
                        "CREATE SEQUENCE raw_tickets START 100");
    REQUIRE(storage.select_sql<std::tuple<int64_t, std::string>>("SELECT id, name FROM raw_adults ORDER BY id") ==
            std::vector<std::tuple<int64_t, std::string>>{{1, "ann"}, {3, "it's"}});
    REQUIRE(storage.select_sql<int64_t>("SELECT nextval('raw_tickets')") == std::vector<int64_t>{100});
    
    //  values are parameters, never text: a quote in a value is a character of it
    storage.execute_sql("UPDATE raw_visitors SET age = age + $1 WHERE name = $2", int32_t(1), std::string("it's"));
    REQUIRE(storage.select_sql<int32_t>("SELECT age FROM raw_visitors WHERE name = $1", std::string("it's")) ==
            std::vector<int32_t>{46});
    REQUIRE(storage.select_sql<std::tuple<std::optional<std::string>, int64_t>>(
                "SELECT nullif(name, $1), count(*) OVER () FROM raw_visitors WHERE age < $2 ORDER BY id",
                std::string("bob"),
                int32_t(40)) == std::vector<std::tuple<std::optional<std::string>, int64_t>>{{"ann", 2},
                                                                                             {std::nullopt, 2}});
    REQUIRE(storage.select_sql<std::string>("SELECT name FROM raw_visitors WHERE age > $1", int32_t(100)).empty());
    
    //  the columns are checked as every result is
    REQUIRE_THROWS_MATCHES(storage.select_sql<int64_t>("SELECT name FROM raw_visitors"),
                           std::system_error,
                           Catch::Matchers::Predicate<std::system_error>([](const std::system_error &error) {
                               return error.code() == orm_error_code::type_mismatch;
                           }));
    REQUIRE_THROWS_MATCHES(storage.execute_sql("SELEC 1"),
                           pg_error,
                           Catch::Matchers::Predicate<pg_error>([](const pg_error &error) {
                               return error.code() == sqlstate::syntax_error;
                           }));
    
    execTestSql(connectionString, "DROP VIEW raw_adults");
    execTestSql(connectionString, "DROP TABLE raw_visitors");
    execTestSql(connectionString, "DROP SEQUENCE raw_tickets");
}
