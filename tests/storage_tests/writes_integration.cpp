#include <catch2/catch_all.hpp>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include "psql_orm.hpp"
#include "../tests_common.hpp"

using namespace psql_orm;

namespace {
    struct Account {
        int64_t id = 0;
        std::string email;
        std::optional<std::string> name;
        int32_t visits = 0;
    };

    struct Label {
        std::string name;
        int32_t uses = 0;
    };

    struct Pair {
        int32_t left = 0;
        int32_t right = 0;
    };

    auto makeWritesStorage(const std::string &connectionString) {
        return make_storage(connectionString,
                            make_table<Account>("accounts",
                                                make_column("id", &Account::id, primary_key(), identity()),
                                                make_column("email", &Account::email, unique()),
                                                make_column("name", &Account::name),
                                                make_column("visits", &Account::visits, default_value(0))),
                            make_table<Label>("labels",
                                              make_column("name", &Label::name, primary_key()),
                                              make_column("uses", &Label::uses)),
                            make_table<Pair>("pairs",
                                             make_column("left", &Pair::left),
                                             make_column("right", &Pair::right),
                                             primary_key(&Pair::right, &Pair::left)));
    }

    template<class S>
    auto recreateTables(const std::string &connectionString, S &storage) {
        execTestSql(connectionString, "DROP TABLE IF EXISTS accounts, labels, pairs");
        storage.template create_table<Account>();
        storage.template create_table<Label>();
        storage.template create_table<Pair>();
    }
}

TEST_CASE("insert returns the key the server gave; returning(...) the values it filled", "[integration]") {
    const std::string connectionString = testConnectionString();
    auto storage = makeWritesStorage(connectionString);
    recreateTables(connectionString, storage);

    REQUIRE(storage.insert(Account{100, "ann@example.com", std::nullopt, 5}) == 1);
    REQUIRE(storage.insert(Account{100, "bob@example.com", std::string("Bob"), 0}) == 2);
    REQUIRE(storage.insert(Label{"cpp", 1}) == "cpp");
    REQUIRE(storage.insert(Pair{1, 2}) == std::make_tuple(2, 1));
    REQUIRE(execTestSql(connectionString, "INSERT INTO accounts (email) VALUES ('cy@example.com') RETURNING id") ==
            "3");

    //  RETURNING reads the row as stored: the identity the server gave, the values sent
    const std::tuple<int64_t, std::optional<std::string>, int32_t> returned =
        storage.insert(Account{0, "dan@example.com", std::nullopt, 7},
                       returning(&Account::id, &Account::name, &Account::visits));
    REQUIRE(returned == std::make_tuple(int64_t(4), std::optional<std::string>(), 7));
    REQUIRE(storage.get<Account>(4).email == "dan@example.com");
}

TEST_CASE("insert_range: one statement, or several in one transaction", "[integration]") {
    const std::string connectionString = testConnectionString();
    auto storage = makeWritesStorage(connectionString);
    recreateTables(connectionString, storage);

    std::vector<Account> accounts;
    for (int number = 0; number < 3; ++number) {
        accounts.push_back(Account{0, "user" + std::to_string(number) + "@example.com", std::nullopt, number});
    }
    const std::vector<std::tuple<int64_t, std::string>> returned =
        storage.insert_range(accounts.begin(), accounts.end(), returning(&Account::id, &Account::email));
    REQUIRE(returned == std::vector<std::tuple<int64_t, std::string>>{{1, "user0@example.com"},
                                                                      {2, "user1@example.com"},
                                                                      {3, "user2@example.com"}});
    REQUIRE(storage.get<Account>(3).visits == 2);

    //  two columns, 32767 rows in a statement: 40000 labels take two statements
    std::vector<Label> labels;
    for (int number = 0; number < 40000; ++number) {
        labels.push_back(Label{"l" + std::to_string(number), number});
    }
    storage.insert_range(labels.begin(), labels.end());
    REQUIRE(execTestSql(connectionString, "SELECT count(*) FROM labels") == "40000");
    REQUIRE(storage.get<Label>("l39999").uses == 39999);

    //  a duplicate in the second statement: the first is rolled back too
    storage.remove_all<Label>();
    labels.back().name = "l0";
    REQUIRE_THROWS_MATCHES(storage.insert_range(labels.begin(), labels.end()),
                           pg_error,
                           Catch::Matchers::Predicate<pg_error>([](const pg_error &error) {
                               return error.code() == sqlstate::unique_violation;
                           }));
    REQUIRE(execTestSql(connectionString, "SELECT count(*) FROM labels") == "0");
    REQUIRE(storage.transaction_status() == PQTRANS_IDLE);
}

TEST_CASE("upsert: ON CONFLICT DO UPDATE and DO NOTHING on a real server", "[integration]") {
    const std::string connectionString = testConnectionString();
    auto storage = makeWritesStorage(connectionString);
    recreateTables(connectionString, storage);

    //  the existing row is "labels"."uses", the proposed one excluded."uses"
    const auto addUses =
        on_conflict(&Label::name).do_update(set(c(&Label::uses) = c(&Label::uses) + excluded(&Label::uses)));
    storage.upsert(Label{"cpp", 1}, addUses);
    storage.upsert(Label{"cpp", 2}, addUses);
    REQUIRE(storage.get<Label>("cpp").uses == 3);
    REQUIRE(storage.upsert(Label{"cpp", 10}, addUses, returning(&Label::uses)) == 13);

    //  DO NOTHING and a false WHERE write nothing and return no row
    REQUIRE(storage.upsert(Label{"cpp", 100}, on_conflict().do_nothing(), returning(&Label::uses)) == std::nullopt);
    REQUIRE(storage.upsert(Label{"cpp", 100},
                           on_conflict(&Label::name)
                               .do_update(set(c(&Label::uses) = excluded(&Label::uses)))
                               .where(c(&Label::uses) > 100),
                           returning(&Label::uses)) == std::nullopt);
    REQUIRE(storage.get<Label>("cpp").uses == 13);
    REQUIRE(storage.upsert(Label{"rust", 4}, on_conflict().do_nothing(), returning(&Label::uses)) == 4);

    //  by a unique constraint by name and by a composite key
    storage.insert(Account{0, "ann@example.com", std::nullopt, 1});
    const std::optional<std::tuple<int64_t, std::optional<std::string>>> updated =
        storage.upsert(Account{0, "ann@example.com", std::string("Ann"), 0},
                       on_conflict(on_constraint("accounts_email_key"))
                           .do_update(set(c(&Account::name) = excluded(&Account::name),
                                          c(&Account::visits) = c(&Account::visits) + 1)),
                       returning(&Account::id, &Account::name));
    REQUIRE(updated == std::make_tuple(int64_t(1), std::optional<std::string>("Ann")));
    REQUIRE(storage.get<Account>(1).visits == 2);
    storage.insert(Pair{1, 2});
    storage.upsert(Pair{1, 2}, on_conflict(&Pair::left, &Pair::right).do_nothing());
    REQUIRE(storage.get_all<Pair>().size() == 1);
    REQUIRE_THROWS_MATCHES(storage.upsert(Pair{1, 2}, on_conflict(&Pair::left).do_nothing()),
                           pg_error,
                           Catch::Matchers::Predicate<pg_error>([](const pg_error &error) {
                               //  no unique index on "left" alone
                               return error.sqlstate() == "42P10";
                           }));
}

TEST_CASE("update, remove and remove_all return the rows they wrote", "[integration]") {
    const std::string connectionString = testConnectionString();
    auto storage = makeWritesStorage(connectionString);
    recreateTables(connectionString, storage);
    storage.insert(Account{0, "ann@example.com", std::nullopt, 1});
    storage.insert(Account{0, "bob@example.com", std::nullopt, 1});

    REQUIRE(storage.update(Account{1, "ann@example.org", std::string("Ann"), 2}, returning(&Account::email)) ==
            std::string("ann@example.org"));
    REQUIRE(storage.update(Account{9, "x@example.org", std::nullopt, 2}, returning(&Account::email)) == std::nullopt);
    REQUIRE(storage.remove<Account>(2, returning(&Account::email, &Account::visits)) ==
            std::make_tuple(std::string("bob@example.com"), 1));
    REQUIRE(storage.remove<Account>(2, returning(&Account::email)) == std::nullopt);
    storage.insert(Pair{1, 2});
    REQUIRE(storage.remove<Pair>(2, 1, returning(&Pair::left)) == 1);
    storage.insert(Label{"a", 1});
    storage.insert(Label{"b", 2});
    std::vector<std::string> removed = storage.remove_all<Label>(returning(&Label::name));
    std::sort(removed.begin(), removed.end());
    REQUIRE(removed == std::vector<std::string>{"a", "b"});
    REQUIRE(storage.get_all<Label>().empty());
}
