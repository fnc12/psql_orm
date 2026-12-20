#include <catch2/catch_all.hpp>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <tuple>
#include <type_traits>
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
    };

    struct Team {
        int64_t id = 0;
        std::string name;
        double budget = 0;
    };

    auto makeQueriesStorage(const std::string &connectionString) {
        return make_storage(connectionString,
                            make_table<Employee>("q_employees",
                                                 make_column("id", &Employee::id, primary_key(), identity()),
                                                 make_column("email", &Employee::email),
                                                 make_column("name", &Employee::name),
                                                 make_column("visits", &Employee::visits),
                                                 make_column("team_id", &Employee::teamId)),
                            make_table<Team>("q_teams",
                                             make_column("id", &Team::id, primary_key(), identity()),
                                             make_column("name", &Team::name),
                                             make_column("budget", &Team::budget)));
    }

    /**
     *  Teams 1 R&D, 2 Sales, 3 Empty; employees 1 ann (team 1, 3 visits), 2 bob (1, 0), 3 cy (2, 10), 4 dan (2, 7),
     *  5 eve (team 9, which does not exist, 7).
     */
    template<class S>
    void fill(const std::string &connectionString, S &storage) {
        execTestSql(connectionString, "DROP TABLE IF EXISTS q_employees");
        execTestSql(connectionString, "DROP TABLE IF EXISTS q_teams");
        storage.sync_schema();
        storage.insert(Team{0, "R&D", 1.5});
        storage.insert(Team{0, "Sales", 0.25});
        storage.insert(Team{0, "Empty", 0});
        storage.insert(Employee{0, "ann@example.com", std::string("Ann"), 3, 1});
        storage.insert(Employee{0, "bob@example.com", std::nullopt, 0, 1});
        storage.insert(Employee{0, "cy@example.com", std::string("Cy"), 10, 2});
        storage.insert(Employee{0, "dan@example.com", std::string("Dan"), 7, 2});
        storage.insert(Employee{0, "eve@example.com", std::nullopt, 7, 9});
    }

    template<class T>
    std::vector<T> sorted(std::vector<T> values) {
        std::sort(values.begin(), values.end());
        return values;
    }

    std::vector<int64_t> ids(const std::vector<Employee> &employees) {
        std::vector<int64_t> result;
        for (const Employee &employee : employees) {
            result.push_back(employee.id);
        }
        return result;
    }
}

TEST_CASE("subqueries: IN, NOT IN, EXISTS, a value, correlated by from<T>()", "[integration]") {
    const std::string connectionString = testConnectionString();
    auto storage = makeQueriesStorage(connectionString);
    fill(connectionString, storage);

    REQUIRE(storage.select(&Employee::email,
                           where(in(&Employee::teamId, select(&Team::id, where(c(&Team::budget) > 1.0)))),
                           order_by(&Employee::id)) == std::vector<std::string>{"ann@example.com", "bob@example.com"});
    REQUIRE(storage.select(&Employee::email, where(c(&Employee::teamId).not_in(select(&Team::id)))) ==
            std::vector<std::string>{"eve@example.com"});
    REQUIRE(storage.select(&Team::name,
                           where(exists(select(1, from<Employee>(), where(c(&Employee::teamId) == &Team::id)))),
                           order_by(&Team::id)) == std::vector<std::string>{"R&D", "Sales"});
    REQUIRE(storage.select(&Team::name,
                           where(!exists(select(1, from<Employee>(), where(c(&Employee::teamId) == &Team::id))))) ==
            std::vector<std::string>{"Empty"});

    const auto counts = storage.select(
        columns(&Team::name, select(count(), from<Employee>(), where(c(&Employee::teamId) == &Team::id))),
        order_by(&Team::id));
    REQUIRE(counts == std::vector<std::tuple<std::string, std::optional<int64_t>>>{{"R&D", 2}, {"Sales", 2}, {"Empty", 0}});
    REQUIRE(storage.select(&Employee::email,
                           where(c(&Employee::visits) > select(avg(&Employee::visits), from<Employee>())),
                           order_by(&Employee::id)) ==
            std::vector<std::string>{"cy@example.com", "dan@example.com", "eve@example.com"});
    REQUIRE(storage.select(select(max(&Employee::visits), where(c(&Employee::teamId) == 9))) ==
            std::vector<std::optional<int32_t>>{7});
}

TEST_CASE("compound selects: UNION, UNION ALL, INTERSECT, EXCEPT, prepared", "[integration]") {
    const std::string connectionString = testConnectionString();
    auto storage = makeQueriesStorage(connectionString);
    fill(connectionString, storage);

    REQUIRE(sorted(storage.select(union_(select(&Employee::teamId), select(&Team::id)))) ==
            std::vector<int64_t>{1, 2, 3, 9});
    REQUIRE(storage.select(union_all(select(&Employee::teamId), select(&Team::id))).size() == 8);
    REQUIRE(sorted(storage.select(intersect(select(&Employee::teamId), select(&Team::id)))) ==
            std::vector<int64_t>{1, 2});
    REQUIRE(storage.select(except(select(&Team::id), select(&Employee::teamId))) == std::vector<int64_t>{3});
    REQUIRE(sorted(storage.select(union_all(select(&Employee::id, order_by(&Employee::id).desc(), limit(1)),
                                            select(&Team::id, order_by(&Team::id), limit(1))))) ==
            std::vector<int64_t>{1, 5});
    REQUIRE(sorted(storage.select(union_(select(columns(&Employee::email, &Employee::visits),
                                                where(c(&Employee::visits) > 8)),
                                         select(columns(&Team::name, cast<int32_t>(0)), where(c(&Team::id) == 3))))) ==
            std::vector<std::tuple<std::string, int32_t>>{{"Empty", 0}, {"cy@example.com", 10}});

    auto statement = storage.prepare(union_all(select(&Employee::id, where(c(&Employee::teamId) == 1)),
                                               select(&Team::id, where(c(&Team::id) == 3))));
    REQUIRE(sorted(storage.execute(statement)) == std::vector<int64_t>{1, 2, 3});
    get<0>(statement) = 2;
    REQUIRE(sorted(storage.execute(statement)) == std::vector<int64_t>{3, 3, 4});
}

TEST_CASE("DISTINCT, count(DISTINCT ...), DISTINCT ON", "[integration]") {
    const std::string connectionString = testConnectionString();
    auto storage = makeQueriesStorage(connectionString);
    fill(connectionString, storage);

    REQUIRE(storage.select(distinct(&Employee::teamId), order_by(&Employee::teamId)) ==
            std::vector<int64_t>{1, 2, 9});
    REQUIRE(storage.select(distinct(columns(&Employee::visits)), order_by(&Employee::visits)) ==
            std::vector<std::tuple<int32_t>>{{0}, {3}, {7}, {10}});
    REQUIRE(storage.select(count(distinct(&Employee::visits))) == std::vector<int64_t>{4});
    REQUIRE(storage.select(columns(&Employee::teamId, &Employee::email),
                           distinct_on(&Employee::teamId),
                           multi_order_by(order_by(&Employee::teamId), order_by(&Employee::visits).desc())) ==
            std::vector<std::tuple<int64_t, std::string>>{
                {1, "ann@example.com"}, {2, "cy@example.com"}, {9, "eve@example.com"}});
}

TEST_CASE("row locks: FOR UPDATE held against another session, NOWAIT, SKIP LOCKED, the other strengths",
          "[integration]") {
    const std::string connectionString = testConnectionString();
    auto locker = makeQueriesStorage(connectionString);
    fill(connectionString, locker);
    auto other = makeQueriesStorage(connectionString);

    locker.begin_transaction();
    REQUIRE(ids(locker.get_all<Employee>(where(c(&Employee::teamId) == 1), order_by(&Employee::id), for_update())) ==
            std::vector<int64_t>{1, 2});

    other.begin_transaction();
    REQUIRE_THROWS_MATCHES(other.get_all<Employee>(where(c(&Employee::teamId) == 1), for_update().nowait()),
                           pg_error,
                           Catch::Matchers::Predicate<pg_error>([](const pg_error &error) {
                               return error.code() == sqlstate::lock_not_available;
                           }));
    other.rollback();

    other.begin_transaction();
    REQUIRE(ids(other.get_all<Employee>(order_by(&Employee::id), for_update().skip_locked())) ==
            std::vector<int64_t>{3, 4, 5});
    other.rollback();

    other.begin_transaction();
    REQUIRE(ids(other.get_all<Employee>(where(c(&Employee::teamId) == 2), for_share().nowait())).size() == 2);
    REQUIRE(ids(other.get_all<Employee>(where(c(&Employee::teamId) == 2), for_key_share().nowait())).size() == 2);
    REQUIRE(other.select(columns(&Employee::email, &Team::name),
                         inner_join<Team>(on(c(&Employee::teamId) == &Team::id)),
                         where(c(&Team::id) == 1),
                         for_no_key_update().of<Team>().nowait()) ==
            std::vector<std::tuple<std::string, std::string>>{{"ann@example.com", "R&D"}, {"bob@example.com", "R&D"}});
    other.rollback();
    locker.rollback();
}

TEST_CASE("window functions over partitions, frames and a WINDOW of the select", "[integration]") {
    const std::string connectionString = testConnectionString();
    auto storage = makeQueriesStorage(connectionString);
    fill(connectionString, storage);

    REQUIRE(storage.select(columns(&Employee::email,
                                   row_number().over(partition_by(&Employee::teamId),
                                                     order_by(&Employee::visits).desc())),
                           order_by(&Employee::id)) ==
            std::vector<std::tuple<std::string, int64_t>>{{"ann@example.com", 1},
                                                         {"bob@example.com", 2},
                                                         {"cy@example.com", 1},
                                                         {"dan@example.com", 2},
                                                         {"eve@example.com", 1}});
    REQUIRE(storage.select(columns(rank().over(window_ref("w")), dense_rank().over(window_ref("w"))),
                           window("w", order_by(&Employee::visits).desc()),
                           order_by(&Employee::id)) ==
            std::vector<std::tuple<int64_t, int64_t>>{{4, 3}, {5, 4}, {1, 1}, {2, 2}, {2, 2}});
    REQUIRE(storage.select(columns(lag(&Employee::visits).over(order_by(&Employee::id)),
                                   lead(&Employee::email, 1, std::string("-")).over(order_by(&Employee::id)),
                                   ntile(2).over(order_by(&Employee::id)),
                                   percent_rank().over(order_by(&Employee::id)),
                                   cume_dist().over(order_by(&Employee::id))),
                           order_by(&Employee::id)) ==
            std::vector<std::tuple<std::optional<int32_t>, std::optional<std::string>, int32_t, double, double>>{
                {std::nullopt, "bob@example.com", 1, 0, 0.2},
                {3, "cy@example.com", 1, 0.25, 0.4},
                {0, "dan@example.com", 1, 0.5, 0.6},
                {10, "eve@example.com", 2, 0.75, 0.8},
                {7, "-", 2, 1, 1}});
    REQUIRE(storage.select(sum(&Employee::visits).over(order_by(&Employee::id), rows(preceding(1), current_row())),
                           order_by(&Employee::id)) == std::vector<std::optional<int64_t>>{3, 3, 10, 17, 14});
    REQUIRE(storage.select(sum(&Employee::visits)
                               .over(order_by(&Employee::visits), range(preceding(int32_t(3)), following(int32_t(0)))),
                           order_by(&Employee::id)) == std::vector<std::optional<int64_t>>{3, 0, 24, 14, 14});
    REQUIRE(storage.select(count().over(order_by(&Employee::visits), groups(current_row(), following(1))),
                           order_by(&Employee::id)) == std::vector<int64_t>{3, 2, 1, 3, 3});
    REQUIRE(storage.select(first_value(&Employee::email)
                               .over(order_by(&Employee::id),
                                     rows(unbounded_preceding(), unbounded_following()).exclude_current_row()),
                           order_by(&Employee::id)) ==
            std::vector<std::optional<std::string>>{
                "bob@example.com", "ann@example.com", "ann@example.com", "ann@example.com", "ann@example.com"});
    REQUIRE(storage.select(count().filter(where(c(&Employee::visits) > 5)).over(partition_by(&Employee::teamId)),
                           order_by(&Employee::id)) == std::vector<int64_t>{0, 0, 2, 2, 1});
}

TEST_CASE("with, with_recursive: common table expressions read as tables, prepared", "[integration]") {
    const std::string connectionString = testConnectionString();
    auto storage = makeQueriesStorage(connectionString);
    fill(connectionString, storage);

    using staff = decltype(1_ctealias);
    using big = decltype(2_ctealias);
    REQUIRE(storage.with(cte<staff>().as(select(columns(&Employee::teamId, as<colalias_a>(count())),
                                                group_by(&Employee::teamId))),
                         select(columns(column<staff>(&Employee::teamId), column<staff>(colalias_a{})),
                                where(column<staff>(colalias_a{}) > 1),
                                order_by(column<staff>(&Employee::teamId)))) ==
            std::vector<std::tuple<int64_t, int64_t>>{{1, 2}, {2, 2}});
    REQUIRE(storage.with(std::make_tuple(cte<staff>().as(select(columns(&Employee::teamId, as<colalias_a>(count())),
                                                                group_by(&Employee::teamId))),
                                         cte<big>().as(select(column<staff>(&Employee::teamId),
                                                              where(column<staff>(colalias_a{}) > 1)))),
                         select(&Team::name,
                                inner_join<big>(on(column<big>(1_colalias) == &Team::id)),
                                order_by(&Team::id))) == std::vector<std::string>{"R&D", "Sales"});

    using cnt = decltype(1_ctealias);
    const auto numbers = storage.with_recursive(
        cte<cnt>(colalias_i{})
            .as(union_all(select(1),
                          select(cast<int>(column<cnt>(colalias_i{}) + 1), where(column<cnt>(colalias_i{}) < 5)))),
        select(column<cnt>(colalias_i{})));
    REQUIRE(sorted(numbers) == std::vector<int>{1, 2, 3, 4, 5});

    auto statement = storage.prepare(with_recursive(
        cte<cnt>(colalias_i{})
            .as(union_all(select(1),
                          select(cast<int>(column<cnt>(colalias_i{}) + 1), where(column<cnt>(colalias_i{}) < 5)))),
        select(sum(column<cnt>(colalias_i{})))));
    REQUIRE(storage.execute(statement) == std::vector<std::optional<int64_t>>{15});
    get<2>(statement) = 3;
    REQUIRE(storage.execute(statement) == std::vector<std::optional<int64_t>>{6});

#if __cpp_nontype_template_args >= 201911L
    constexpr auto ladder = "ladder"_cte;
    constexpr auto step = "step"_col;
    REQUIRE(sorted(storage.with_recursive(
                ladder(step).as(union_all(select(1), select(cast<int>(ladder->*step * 2), where(ladder->*step < 8)))),
                select(ladder->*step))) == std::vector<int>{1, 2, 4, 8});
#endif
}
