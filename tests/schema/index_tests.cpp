#include <catch2/catch_all.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <type_traits>
#include <vector>

#include "psql_orm.hpp"

using namespace psql_orm;

namespace {
    struct Account {
        int64_t id = 0;
        std::string email;
        std::optional<std::string> name;
        bool active = false;
        int32_t visits = 0;
    };
    
    struct Order {
        int64_t id = 0;
        int64_t accountId = 0;
    };
    
    auto makeAccounts() {
        return make_table<Account>("accounts",
                                   make_column("id", &Account::id, primary_key()),
                                   make_column("email", &Account::email),
                                   make_column("name", &Account::name),
                                   make_column("active", &Account::active),
                                   make_column("visits", &Account::visits));
    }
    
    template<class Table, class Index>
    std::string createIndexSql(const Table &table, const Index &index) {
        return internal::create_index_sql(table,
                                          index,
                                          internal::quote_identifier(index.name),
                                          internal::quote_table_name(table));
    }
}

TEST_CASE("make_index: the table is that of the columns, or named explicitly") {
    const auto table = makeAccounts();
    
    SECTION("columns in their order") {
        const auto index = make_index("accounts_email_name", &Account::email, &Account::name);
        STATIC_REQUIRE(std::is_same<decltype(index)::object_type, Account>::value);
        REQUIRE(createIndexSql(table, index) ==
                "CREATE INDEX \"accounts_email_name\" ON \"accounts\" (\"email\", \"name\")");
    }
    SECTION("unique") {
        REQUIRE(createIndexSql(table, make_unique_index("accounts_email", &Account::email)) ==
                "CREATE UNIQUE INDEX \"accounts_email\" ON \"accounts\" (\"email\")");
    }
    SECTION("an expression in parentheses, the column of c(...) as a column") {
        REQUIRE(createIndexSql(table, make_index("accounts_email_lower", lower(&Account::email), c(&Account::id))) ==
                "CREATE INDEX \"accounts_email_lower\" ON \"accounts\" ((lower(\"email\")), \"id\")");
    }
    SECTION("make_index<O>: the table named explicitly") {
        const auto index = make_unique_index<Account>("accounts_visits", &Account::visits);
        STATIC_REQUIRE(std::is_same<decltype(index)::object_type, Account>::value);
        REQUIRE(createIndexSql(table, index) == "CREATE UNIQUE INDEX \"accounts_visits\" ON \"accounts\" (\"visits\")");
    }
}

TEST_CASE("make_index: using_, include and where") {
    const auto table = makeAccounts();
    
    SECTION("using_: the access method") {
        REQUIRE(createIndexSql(table, make_index("accounts_email_lower", lower(&Account::email))
                                          .using_(index_method::btree)) ==
                "CREATE INDEX \"accounts_email_lower\" ON \"accounts\" USING btree ((lower(\"email\")))");
        REQUIRE(createIndexSql(table, make_index("i", &Account::visits).using_(index_method::hash)) ==
                "CREATE INDEX \"i\" ON \"accounts\" USING hash (\"visits\")");
        REQUIRE(createIndexSql(table, make_index("i", &Account::visits).using_(index_method::gist)) ==
                "CREATE INDEX \"i\" ON \"accounts\" USING gist (\"visits\")");
        REQUIRE(createIndexSql(table, make_index("i", &Account::visits).using_(index_method::spgist)) ==
                "CREATE INDEX \"i\" ON \"accounts\" USING spgist (\"visits\")");
        REQUIRE(createIndexSql(table, make_index("i", &Account::visits).using_(index_method::gin)) ==
                "CREATE INDEX \"i\" ON \"accounts\" USING gin (\"visits\")");
        REQUIRE(createIndexSql(table, make_index("i", &Account::visits).using_(index_method::brin)) ==
                "CREATE INDEX \"i\" ON \"accounts\" USING brin (\"visits\")");
    }
    SECTION("include: columns stored without being in the key") {
        REQUIRE(createIndexSql(table, make_unique_index("accounts_email", &Account::email)
                                          .include(&Account::name, &Account::visits)) ==
                "CREATE UNIQUE INDEX \"accounts_email\" ON \"accounts\" (\"email\") INCLUDE (\"name\", \"visits\")");
    }
    SECTION("where(...), the last argument: a partial index, its constants as literals") {
        REQUIRE(createIndexSql(table, make_index("accounts_active_email",
                                                     &Account::email,
                                                     where(c(&Account::active) == true && c(&Account::visits) > 10))) ==
                "CREATE INDEX \"accounts_active_email\" ON \"accounts\" (\"email\") WHERE (\"active\" = TRUE) AND "
                "(\"visits\" > 10)");
        REQUIRE(createIndexSql(table,
                               make_index("accounts_named", &Account::email, where(is_not_null(&Account::name)))) ==
                "CREATE INDEX \"accounts_named\" ON \"accounts\" (\"email\") WHERE \"name\" IS NOT NULL");
    }
    SECTION("all of them, in the order of CREATE INDEX whatever the order of the calls") {
        const auto index = make_unique_index("accounts_all", &Account::email, where(c(&Account::active) == true))
                               .include(&Account::name)
                               .using_(index_method::btree);
        REQUIRE(createIndexSql(table, index) ==
                "CREATE UNIQUE INDEX \"accounts_all\" ON \"accounts\" USING btree (\"email\") INCLUDE (\"name\") "
                "WHERE \"active\" = TRUE");
    }
    SECTION("a table in a schema") {
        const auto inSchema = makeAccounts().schema("app");
        REQUIRE(createIndexSql(inSchema, make_index("accounts_email", &Account::email)) ==
                "CREATE INDEX \"accounts_email\" ON \"app\".\"accounts\" (\"email\")");
    }
}

TEST_CASE("make_index: where(...) as the last argument, as in sqlite_orm") {
    const auto table = makeAccounts();
    const auto index = make_index("accounts_visited", &Account::email, &Account::visits, where(c(&Account::visits) > 0));
    STATIC_REQUIRE(std::tuple_size<decltype(index)::columns_type>::value == 2);
    REQUIRE(createIndexSql(table, index) ==
            "CREATE INDEX \"accounts_visited\" ON \"accounts\" (\"email\", \"visits\") WHERE \"visits\" > 0");
    REQUIRE(createIndexSql(table, make_unique_index<Account>("accounts_lower", lower(&Account::email), where(true))) ==
            "CREATE UNIQUE INDEX \"accounts_lower\" ON \"accounts\" ((lower(\"email\"))) WHERE TRUE");
}

TEST_CASE("make_index: every column of an element or of where(...) is of the table of the index") {
    using internal::is_index_element_of;
    using internal::operand_t;
    STATIC_REQUIRE(is_index_element_of<Account, decltype(in(&Account::id, 1, 2))>::value);
    STATIC_REQUIRE_FALSE(is_index_element_of<Account, decltype(in(&Order::id, 1, 2))>::value);
    STATIC_REQUIRE_FALSE(is_index_element_of<Account, decltype(in(&Account::id, &Order::id, 2))>::value);
    STATIC_REQUIRE(is_index_element_of<Account, decltype(in(&Account::id, std::vector<int64_t>{1, 2}))>::value);
    STATIC_REQUIRE_FALSE(is_index_element_of<Account, decltype(in(&Order::id, std::vector<int64_t>{1, 2}))>::value);
    STATIC_REQUIRE(is_index_element_of<Account, decltype(c(&Account::visits).between(1, 10))>::value);
    STATIC_REQUIRE_FALSE(is_index_element_of<Account, decltype(c(&Order::id).between(1, 10))>::value);
    STATIC_REQUIRE_FALSE(is_index_element_of<Account, decltype(c(&Account::id).between(&Order::id, 10))>::value);
    STATIC_REQUIRE(is_index_element_of<Account, decltype(cast<int64_t>(&Account::visits))>::value);
    STATIC_REQUIRE_FALSE(is_index_element_of<Account, decltype(cast<int64_t>(&Order::accountId))>::value);
    
    //  the second operand of an expression counts as well as the first
    STATIC_REQUIRE_FALSE(is_index_element_of<Account, decltype(c(&Account::id) == c(&Order::accountId))>::value);
    STATIC_REQUIRE_FALSE(is_index_element_of<Account, decltype(lower(&Account::email) || lower(&Order::id))>::value);
    STATIC_REQUIRE(is_index_element_of<Account, operand_t<int>>::value);
}
