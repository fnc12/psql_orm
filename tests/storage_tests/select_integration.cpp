#include <catch2/catch_all.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <system_error>
#include <tuple>
#include <vector>

#include "psql_orm.hpp"
#include "../tests_common.hpp"

using namespace psql_orm;

namespace {
    struct Employee {
        int64_t id = 0;
        std::string email;
        std::optional<std::string> name;
        int32_t visits = 0;
        int64_t teamId = 0;
        int64_t salary = 0;
    };

    struct Team {
        int64_t id = 0;
        std::string name;
        double budget = 0;
    };

    auto makeSelectStorage(const std::string &connectionString) {
        return make_storage(connectionString,
                            make_table<Employee>("employees",
                                                 make_column("id", &Employee::id, primary_key(), identity()),
                                                 make_column("email", &Employee::email),
                                                 make_column("name", &Employee::name),
                                                 make_column("visits", &Employee::visits),
                                                 make_column("team_id", &Employee::teamId),
                                                 make_column("salary", &Employee::salary)),
                            make_table<Team>("teams",
                                             make_column("id", &Team::id, primary_key(), identity()),
                                             make_column("name", &Team::name),
                                             make_column("budget", &Team::budget)));
    }

    template<class S>
    void fillTeams(const std::string &connectionString, S &storage) {
        execTestSql(connectionString, "DROP TABLE IF EXISTS employees");
        execTestSql(connectionString, "DROP TABLE IF EXISTS teams");
        storage.sync_schema();
        storage.insert(Team{0, "R&D", 1.5});
        storage.insert(Team{0, "Sales", 0.25});
        storage.insert(Team{0, "Empty", 0});
        storage.insert(Employee{0, "ann@example.com", std::string("Ann"), 3, 1, 4000000000});
        storage.insert(Employee{0, "bob@example.com", std::nullopt, 0, 1, 4000000000});
        storage.insert(Employee{0, "cy@example.com", std::string("Cy"), 10, 2, 100});
        storage.insert(Employee{0, "dan@example.com", std::string("Dan"), 7, 2, 200});
        storage.insert(Employee{0, "eve@example.com", std::nullopt, 7, 9, 300});
    }
}

TEST_CASE("select: columns, expressions, conditions", "[integration]") {
    const std::string connectionString = testConnectionString();
    auto storage = makeSelectStorage(connectionString);
    fillTeams(connectionString, storage);

    REQUIRE(storage.select(&Employee::email, where(c(&Employee::visits) == 7), order_by(&Employee::id)) ==
            std::vector<std::string>{"dan@example.com", "eve@example.com"});
    REQUIRE(storage.select(columns(&Employee::id, &Employee::name), where(c(&Employee::id) < 3),
                           order_by(&Employee::id)) ==
            std::vector<std::tuple<int64_t, std::optional<std::string>>>{{1, "Ann"}, {2, std::nullopt}});
    REQUIRE(storage.select(columns(&Employee::id), order_by(&Employee::id).desc(), limit(1)) ==
            std::vector<std::tuple<int64_t>>{{5}});
    REQUIRE(storage.select(cast<int64_t>(c(&Employee::visits) * 2 + 1), where(c(&Employee::id) == 3)) ==
            std::vector<int64_t>{21});
    REQUIRE(storage.select(columns(std::string("x"), 2)) == std::vector<std::tuple<std::string, int>>{{"x", 2}});
}

TEST_CASE("select: aggregates and their types as the server gives them", "[integration]") {
    const std::string connectionString = testConnectionString();
    auto storage = makeSelectStorage(connectionString);
    fillTeams(connectionString, storage);

    REQUIRE(storage.select(columns(count(),
                                   count(&Employee::name),
                                   sum(&Employee::visits),
                                   min(&Employee::name),
                                   max(&Employee::visits),
                                   avg(&Team::budget),
                                   sum(&Team::budget),
                                   cast<std::optional<double>>(avg(&Employee::visits)),
                                   cast<std::optional<int64_t>>(sum(&Employee::salary)),
                                   count().filter(where(c(&Employee::visits) >= 7))),
                           from<Employee>(),
                           inner_join<Team>(on(c(&Employee::teamId) == &Team::id))) ==
            std::vector<std::tuple<int64_t,
                                   int64_t,
                                   std::optional<int64_t>,
                                   std::optional<std::string>,
                                   std::optional<int32_t>,
                                   std::optional<double>,
                                   std::optional<double>,
                                   std::optional<double>,
                                   std::optional<int64_t>,
                                   int64_t>>{{4, 3, 20, "Ann", 10, 0.875, 3.5, 5.0, 8000000300, 2}});

    //  no rows: count is 0, the others NULL
    REQUIRE(storage.select(columns(count(), sum(&Employee::visits), max(&Employee::email)),
                           where(c(&Employee::id) > 100)) ==
            std::vector<std::tuple<int64_t, std::optional<int64_t>, std::optional<std::string>>>{
                {0, std::nullopt, std::nullopt}});

    REQUIRE(storage.count<Employee>() == 5);
    REQUIRE(storage.count<Employee>(where(c(&Employee::visits) > 5)) == 3);
    REQUIRE(storage.count(&Employee::name) == 3);
    REQUIRE(storage.sum(&Employee::visits) == std::optional<int64_t>(27));
    REQUIRE(storage.sum(&Employee::salary, where(c(&Employee::teamId) == 1)) == std::optional<int64_t>(8000000000));
    REQUIRE(storage.sum(&Team::budget) == std::optional<double>(1.75));
    REQUIRE(storage.avg(&Employee::visits, where(c(&Employee::teamId) == 2)) == std::optional<double>(8.5));
    REQUIRE(storage.avg(&Team::budget, where(c(&Team::id) > 10)) == std::nullopt);
    REQUIRE(storage.min(&Employee::email) == std::optional<std::string>("ann@example.com"));
    REQUIRE(storage.max(&Employee::visits, where(c(&Employee::id) < 3)) == std::optional<int32_t>(3));
    REQUIRE(storage.max(&Employee::name, where(is_null(&Employee::name))) == std::nullopt);

    //  selected as they are, sum of bigint and avg of an integer are numeric, exact past bigint
    execTestSql(connectionString, "UPDATE employees SET salary = 9223372036854775807");
    REQUIRE(storage.select(columns(sum(&Employee::salary), avg(&Employee::visits)), where(c(&Employee::id) < 3)) ==
            std::vector<std::tuple<std::optional<numeric>, std::optional<numeric>>>{
                {numeric("18446744073709551614"), numeric("1.5000000000000000")}});

    //  storage.sum casts the numeric back to bigint: an overflow is the server's error
    try {
        storage.sum(&Employee::salary);
        FAIL("no overflow");
    } catch (const pg_error &error) {
        REQUIRE(error.code() == sqlstate::numeric_value_out_of_range);
    }
}

TEST_CASE("select: joins, NULL from outer joins", "[integration]") {
    const std::string connectionString = testConnectionString();
    auto storage = makeSelectStorage(connectionString);
    fillTeams(connectionString, storage);

    REQUIRE(storage.select(columns(&Employee::email, &Team::name),
                           inner_join<Team>(on(c(&Employee::teamId) == &Team::id)),
                           where(c(&Team::name) == "R&D"),
                           order_by(&Employee::id)) ==
            std::vector<std::tuple<std::string, std::string>>{{"ann@example.com", "R&D"}, {"bob@example.com", "R&D"}});

    //  eve's team does not exist
    REQUIRE(storage.select(columns(&Employee::email, &Team::name),
                           left_join<Team>(on(c(&Employee::teamId) == &Team::id)),
                           where(c(&Employee::visits) == 7),
                           order_by(&Employee::id)) ==
            std::vector<std::tuple<std::string, std::optional<std::string>>>{{"dan@example.com", "Sales"},
                                                                             {"eve@example.com", std::nullopt}});
    //  nobody is in Empty
    REQUIRE(storage.select(columns(&Employee::email, &Team::name),
                           right_join<Team>(on(c(&Employee::teamId) == &Team::id)),
                           where(c(&Team::id) > 1),
                           multi_order_by(order_by(&Team::id), order_by(&Employee::id))) ==
            std::vector<std::tuple<std::optional<std::string>, std::string>>{{"cy@example.com", "Sales"},
                                                                             {"dan@example.com", "Sales"},
                                                                             {std::nullopt, "Empty"}});
    REQUIRE(storage.select(columns(&Employee::id, &Team::id),
                           full_join<Team>(on(c(&Employee::teamId) == &Team::id)),
                           where(is_null(&Employee::id) || is_null(&Team::id)),
                           order_by(&Team::id).nulls_first()) ==
            std::vector<std::tuple<std::optional<int64_t>, std::optional<int64_t>>>{{5, std::nullopt},
                                                                                     {std::nullopt, 3}});
    REQUIRE(storage.count<Employee>(cross_join<Team>()) == 15);
    //  employees only in ON: FROM "employees"
    REQUIRE(storage.select(&Team::name,
                           inner_join<Team>(on(c(&Employee::teamId) == &Team::id)),
                           order_by(&Team::name)) ==
            std::vector<std::string>{"R&D", "R&D", "Sales", "Sales"});
    REQUIRE(storage.select(count(), inner_join<Team>(on(c(&Employee::teamId) == &Team::id))) ==
            std::vector<int64_t>{4});

    //  ON refers to employees, the first of two tables of FROM: FROM "employees" CROSS JOIN "offices" INNER JOIN
    //  "teams" ON ..., which a comma instead of CROSS JOIN would make an error of the server
    struct Office {
        int64_t id = 0;
        std::string city;
    };
    auto withOffices = make_storage(connectionString,
                                    make_table<Employee>("employees",
                                                         make_column("id", &Employee::id, primary_key()),
                                                         make_column("email", &Employee::email),
                                                         make_column("team_id", &Employee::teamId)),
                                    make_table<Team>("teams",
                                                     make_column("id", &Team::id, primary_key()),
                                                     make_column("name", &Team::name)),
                                    make_table<Office>("offices",
                                                       make_column("id", &Office::id, primary_key()),
                                                       make_column("city", &Office::city)));
    //  not sync_schema: it would drop the columns of employees that withOffices does not declare
    execTestSql(connectionString, "DROP TABLE IF EXISTS offices");
    execTestSql(connectionString, "CREATE TABLE offices (id bigint PRIMARY KEY, city text NOT NULL)");
    withOffices.insert(Office{1, "Almaty"});
    withOffices.insert(Office{2, "Astana"});
    REQUIRE(withOffices.select(columns(&Employee::email, &Office::city),
                               inner_join<Team>(on(c(&Employee::teamId) == &Team::id)),
                               where(c(&Team::name) == "Sales"),
                               multi_order_by(order_by(&Employee::id), order_by(&Office::id))) ==
            std::vector<std::tuple<std::string, std::string>>{{"cy@example.com", "Almaty"},
                                                              {"cy@example.com", "Astana"},
                                                              {"dan@example.com", "Almaty"},
                                                              {"dan@example.com", "Astana"}});
    REQUIRE(withOffices.select(count(),
                               inner_join<Team>(on(c(&Employee::teamId) == &Team::id)),
                               where(c(&Office::id) == 1)) == std::vector<int64_t>{4});
    REQUIRE(withOffices.select(count(),
                               from<Employee, Office>(),
                               inner_join<Team>(on(c(&Employee::teamId) == &Team::id))) == std::vector<int64_t>{8});
    execTestSql(connectionString, "DROP TABLE offices");

    execTestSql(connectionString, "ALTER TABLE teams ADD COLUMN visits integer NOT NULL DEFAULT 7");
    struct Visits {
        int64_t id = 0;
        int32_t visits = 0;
    };
    auto byVisits = make_storage(connectionString,
                                 make_table<Employee>("employees",
                                                      make_column("id", &Employee::id, primary_key()),
                                                      make_column("visits", &Employee::visits)),
                                 make_table<Visits>("teams",
                                                    make_column("id", &Visits::id, primary_key()),
                                                    make_column("visits", &Visits::visits)));
    REQUIRE(byVisits.select(&Employee::id, inner_join<Visits>(using_(&Visits::visits)), order_by(&Employee::id)) ==
            std::vector<int64_t>{4, 4, 4, 5, 5, 5});
}

TEST_CASE("select: group_by and having", "[integration]") {
    const std::string connectionString = testConnectionString();
    auto storage = makeSelectStorage(connectionString);
    fillTeams(connectionString, storage);

    REQUIRE(storage.select(columns(&Employee::teamId, count(), sum(&Employee::visits)),
                           group_by(&Employee::teamId),
                           order_by(&Employee::teamId)) ==
            std::vector<std::tuple<int64_t, int64_t, std::optional<int64_t>>>{{1, 2, 3}, {2, 2, 17}, {9, 1, 7}});
    REQUIRE(storage.select(columns(&Team::name, count(&Employee::id)),
                           left_join<Employee>(on(c(&Employee::teamId) == &Team::id)),
                           group_by(&Team::id, &Team::name).having(count(&Employee::id) < 2),
                           order_by(&Team::id)) == std::vector<std::tuple<std::string, int64_t>>{{"Empty", 0}});
    REQUIRE(storage.select(&Team::name,
                           inner_join<Employee>(on(c(&Employee::teamId) == &Team::id)),
                           group_by(&Team::name).having(sum(&Employee::visits) > 5 &&
                                                        count().filter(where(is_null(&Employee::name))) == 0)) ==
            std::vector<std::string>{"Sales"});

    //  no group, no row: count is 0, the others NULL
    REQUIRE(storage.count<Employee>(where(c(&Employee::visits) > 100), group_by(&Employee::teamId)) == 0);
    REQUIRE(storage.sum(&Employee::visits, limit(0)) == std::nullopt);
    REQUIRE(storage.max(&Employee::email, offset(1)) == std::nullopt);
}
