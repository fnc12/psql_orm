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
    struct Person {
        int64_t id = 0;
        std::string email;
        std::optional<std::string> name;
        int32_t visits = 0;
    };

    auto makeConditionsStorage(const std::string &connectionString) {
        return make_storage(connectionString,
                            make_table<Person>("people",
                                               make_column("id", &Person::id, primary_key(), identity()),
                                               make_column("email", &Person::email, unique()),
                                               make_column("name", &Person::name),
                                               make_column("visits", &Person::visits, default_value(0))));
    }

    template<class S>
    void fillPeople(const std::string &connectionString, S &storage) {
        execTestSql(connectionString, "DROP TABLE IF EXISTS people");
        storage.template create_table<Person>();
        storage.insert(Person{0, "ann@example.com", std::string("Ann"), 3});
        storage.insert(Person{0, "bob@EXAMPLE.org", std::nullopt, 0});
        storage.insert(Person{0, "cy@example.com", std::string("Cy"), 10});
        storage.insert(Person{0, "dan@test.net", std::string("Dan"), 7});
        storage.insert(Person{0, "eve@example.com", std::nullopt, 7});
    }

    template<class S, class ...Cs>
    std::vector<int64_t> ids(S &storage, const Cs &...conditions) {
        std::vector<int64_t> result;
        for (const Person &person : storage.template get_all<Person>(conditions...)) {
            result.push_back(person.id);
        }
        return result;
    }
}

TEST_CASE("get_all: operators as the server evaluates them", "[integration]") {
    const std::string connectionString = testConnectionString();
    auto storage = makeConditionsStorage(connectionString);
    fillPeople(connectionString, storage);

    REQUIRE(ids(storage, where(c(&Person::visits) == 7), order_by(&Person::id)) == std::vector<int64_t>{4, 5});
    REQUIRE(ids(storage, where(c(&Person::visits) != 7 && c(&Person::visits) >= 3), order_by(&Person::id)) ==
            std::vector<int64_t>{1, 3});
    REQUIRE(ids(storage, where(!(c(&Person::visits) < 7) || c(&Person::id) == 2), order_by(&Person::id)) ==
            std::vector<int64_t>{2, 3, 4, 5});
    REQUIRE(ids(storage, where(c(&Person::visits) % 2 == 1 && c(&Person::visits) * 2 - 1 > 5),
                order_by(&Person::id)) == std::vector<int64_t>{4, 5});
    REQUIRE(ids(storage, where(is_null(&Person::name)), order_by(&Person::id)) == std::vector<int64_t>{2, 5});
    REQUIRE(ids(storage, where(c(&Person::name).is_not_null()), order_by(&Person::id)) ==
            std::vector<int64_t>{1, 3, 4});

    //  `<>` is unknown for NULL, IS DISTINCT FROM is not
    REQUIRE(ids(storage, where(c(&Person::name) != "Ann"), order_by(&Person::id)) == std::vector<int64_t>{3, 4});
    REQUIRE(ids(storage, where(c(&Person::name).is_distinct_from("Ann")), order_by(&Person::id)) ==
            std::vector<int64_t>{2, 3, 4, 5});
    REQUIRE(ids(storage,
                where(is_not_distinct_from(&Person::name, std::optional<std::string>())),
                order_by(&Person::id)) == std::vector<int64_t>{2, 5});

    REQUIRE(ids(storage, where(in(&Person::id, {5, 1, 3})), order_by(&Person::id)) == std::vector<int64_t>{1, 3, 5});
    REQUIRE(ids(storage, where(c(&Person::id).not_in(std::vector<int64_t>{1, 2})), order_by(&Person::id)) ==
            std::vector<int64_t>{3, 4, 5});
    REQUIRE(ids(storage, where(c(&Person::visits).in(c(&Person::id) + 2, 0)), order_by(&Person::id)) ==
            std::vector<int64_t>{1, 2, 5});
    REQUIRE(ids(storage, where(in(&Person::id, std::vector<int64_t>{}))).empty());
    REQUIRE(ids(storage, where(not_in(&Person::id, std::vector<int64_t>{})), order_by(&Person::id)) ==
            std::vector<int64_t>{1, 2, 3, 4, 5});

    REQUIRE(ids(storage, where(c(&Person::visits).between(3, 7)), order_by(&Person::id)) ==
            std::vector<int64_t>{1, 4, 5});
    REQUIRE(ids(storage, where(not_between(&Person::visits, 1, 9)), order_by(&Person::id)) ==
            std::vector<int64_t>{2, 3});

    REQUIRE(ids(storage, where(c(&Person::email).like("%@example.com")), order_by(&Person::id)) ==
            std::vector<int64_t>{1, 3, 5});
    REQUIRE(ids(storage, where(ilike(&Person::email, "%@example.%")), order_by(&Person::id)) ==
            std::vector<int64_t>{1, 2, 3, 5});
    REQUIRE(ids(storage, where(c(&Person::email).not_ilike("%example%")), order_by(&Person::id)) ==
            std::vector<int64_t>{4});
    REQUIRE(ids(storage, where(regex_match(&Person::email, "^[a-c].*\\.com$")), order_by(&Person::id)) ==
            std::vector<int64_t>{1, 3});
    REQUIRE(ids(storage, where(c(&Person::email).iregex_match("EXAMPLE\\.ORG$")), order_by(&Person::id)) ==
            std::vector<int64_t>{2});
    REQUIRE(ids(storage, where(conc(&Person::name, "!") == "Cy!")) == std::vector<int64_t>{3});
    REQUIRE(ids(storage, where(lower(c(&Person::email)).like("bob@example%"))) == std::vector<int64_t>{2});
}

TEST_CASE("get_all: order_by, NULL first or last, limit and offset", "[integration]") {
    const std::string connectionString = testConnectionString();
    auto storage = makeConditionsStorage(connectionString);
    fillPeople(connectionString, storage);

    REQUIRE(ids(storage, multi_order_by(order_by(&Person::name), order_by(&Person::id))) ==
            std::vector<int64_t>{1, 3, 4, 2, 5});
    REQUIRE(ids(storage, multi_order_by(order_by(&Person::name).desc(), order_by(&Person::id).desc())) ==
            std::vector<int64_t>{5, 2, 4, 3, 1});
    REQUIRE(ids(storage, multi_order_by(order_by(&Person::name).nulls_first(), order_by(&Person::id))) ==
            std::vector<int64_t>{2, 5, 1, 3, 4});
    REQUIRE(ids(storage, multi_order_by(order_by(&Person::visits).desc().nulls_last(), order_by(&Person::id))) ==
            std::vector<int64_t>{3, 4, 5, 1, 2});
    REQUIRE(ids(storage, multi_order_by(order_by(c(&Person::visits) * -1).asc(), order_by(&Person::id)), limit(2)) ==
            std::vector<int64_t>{3, 4});
    REQUIRE(ids(storage, order_by(&Person::id), limit(2, offset(1))) == std::vector<int64_t>{2, 3});
    REQUIRE(ids(storage, offset(3), order_by(&Person::id)) == std::vector<int64_t>{4, 5});
    REQUIRE(ids(storage, order_by(&Person::id), offset(1), limit(2)) == std::vector<int64_t>{2, 3});
    REQUIRE(ids(storage, where(c(&Person::visits) > 0), order_by(&Person::id).desc(), limit(10, offset(1))) ==
            std::vector<int64_t>{4, 3, 1});
    REQUIRE(ids(storage, order_by(&Person::id), limit(0)).empty());
}

TEST_CASE("update_all and remove_all with where", "[integration]") {
    const std::string connectionString = testConnectionString();
    auto storage = makeConditionsStorage(connectionString);
    fillPeople(connectionString, storage);

    storage.update_all(set(c(&Person::visits) = c(&Person::visits) + 1), where(c(&Person::visits) == 7));
    REQUIRE(ids(storage, where(c(&Person::visits) == 8), order_by(&Person::id)) == std::vector<int64_t>{4, 5});
    REQUIRE(ids(storage, where(c(&Person::visits) == 7)).empty());

    std::vector<std::tuple<int64_t, std::optional<std::string>>> named =
        storage.update_all(set(c(&Person::name) = upper(c(&Person::email))),
                           where(is_null(&Person::name)),
                           returning(&Person::id, &Person::name));
    std::sort(named.begin(), named.end());
    REQUIRE(named == std::vector<std::tuple<int64_t, std::optional<std::string>>>{{2, "BOB@EXAMPLE.ORG"},
                                                                                {5, "EVE@EXAMPLE.COM"}});
    REQUIRE(storage.get<Person>(2).name == std::optional<std::string>("BOB@EXAMPLE.ORG"));
    REQUIRE(storage.get<Person>(5).name == std::optional<std::string>("EVE@EXAMPLE.COM"));

    storage.remove_all<Person>(where(c(&Person::email).like("%.net")));
    REQUIRE(ids(storage, order_by(&Person::id)) == std::vector<int64_t>{1, 2, 3, 5});

    std::vector<std::string> removed =
        storage.remove_all<Person>(where(c(&Person::visits) < 5), returning(&Person::email));
    std::sort(removed.begin(), removed.end());
    REQUIRE(removed == std::vector<std::string>{"ann@example.com", "bob@EXAMPLE.org"});
    REQUIRE(ids(storage, order_by(&Person::id)) == std::vector<int64_t>{3, 5});

    storage.update_all(set(c(&Person::visits) = 0));
    REQUIRE(ids(storage, where(c(&Person::visits) == 0), order_by(&Person::id)) == std::vector<int64_t>{3, 5});
}
