#include <catch2/catch_all.hpp>

#include "schema/table.hpp"
#include "schema/column.hpp"
#include "schema/constraints.hpp"
#include "expressions/operators.hpp"

#include <string>
#include <vector>

using namespace psql_orm;

TEST_CASE("columns_count & primary_key_columns_count") {
    struct User {
        int id = 0;
        std::string name;
        int date = 0;
    };
    {
        auto table = make_table<User>("users",
                                      make_column("id", &User::id));
        STATIC_REQUIRE(table.columns_count == 1);
        STATIC_REQUIRE(table.primary_key_columns_count == 0);
    }
    {
        auto table = make_table<User>("users",
                                      make_column("id", &User::id, primary_key()));
        STATIC_REQUIRE(table.columns_count == 1);
        STATIC_REQUIRE(table.primary_key_columns_count == 1);
    }
    {
        auto table = make_table<User>("users",
                                      make_column("id", &User::id),
                                      make_column("name", &User::name));
        STATIC_REQUIRE(table.columns_count == 2);
        STATIC_REQUIRE(table.primary_key_columns_count == 0);
    }
    {
        auto table = make_table<User>("users",
                                      make_column("id", &User::id, primary_key()),
                                      make_column("name", &User::name));
        STATIC_REQUIRE(table.columns_count == 2);
        STATIC_REQUIRE(table.primary_key_columns_count == 1);
    }
    {
        auto table = make_table<User>("users",
                                      make_column("id", &User::id),
                                      make_column("name", &User::name, primary_key()));
        STATIC_REQUIRE(table.columns_count == 2);
        STATIC_REQUIRE(table.primary_key_columns_count == 1);
    }
    {
        auto table = make_table<User>("users",
                                      make_column("id", &User::id, primary_key()),
                                      make_column("name", &User::name, primary_key()));
        STATIC_REQUIRE(table.columns_count == 2);
        STATIC_REQUIRE(table.primary_key_columns_count == 2);
    }
    {
        auto table = make_table<User>("users",
                                      make_column("id", &User::id),
                                      make_column("name", &User::name),
                                      make_column("date", &User::date));
        STATIC_REQUIRE(table.columns_count == 3);
        STATIC_REQUIRE(table.primary_key_columns_count == 0);
    }
    {
        auto table = make_table<User>("users",
                                      make_column("id", &User::id, primary_key()),
                                      make_column("name", &User::name),
                                      make_column("date", &User::date));
        STATIC_REQUIRE(table.columns_count == 3);
        STATIC_REQUIRE(table.primary_key_columns_count == 1);
    }
    {
        auto table = make_table<User>("users",
                                      make_column("id", &User::id),
                                      make_column("name", &User::name, primary_key()),
                                      make_column("date", &User::date));
        STATIC_REQUIRE(table.columns_count == 3);
        STATIC_REQUIRE(table.primary_key_columns_count == 1);
    }
    {
        auto table = make_table<User>("users",
                                      make_column("id", &User::id),
                                      make_column("name", &User::name),
                                      make_column("date", &User::date, primary_key()));
        STATIC_REQUIRE(table.columns_count == 3);
        STATIC_REQUIRE(table.primary_key_columns_count == 1);
    }
    {
        auto table = make_table<User>("users",
                                      make_column("id", &User::id, primary_key()),
                                      make_column("name", &User::name, primary_key()),
                                      make_column("date", &User::date));
        STATIC_REQUIRE(table.columns_count == 3);
        STATIC_REQUIRE(table.primary_key_columns_count == 2);
    }
    {
        auto table = make_table<User>("users",
                                      make_column("id", &User::id, primary_key()),
                                      make_column("name", &User::name),
                                      make_column("date", &User::date, primary_key()));
        STATIC_REQUIRE(table.columns_count == 3);
        STATIC_REQUIRE(table.primary_key_columns_count == 2);
    }
    {
        auto table = make_table<User>("users",
                                      make_column("id", &User::id),
                                      make_column("name", &User::name, primary_key()),
                                      make_column("date", &User::date, primary_key()));
        STATIC_REQUIRE(table.columns_count == 3);
        STATIC_REQUIRE(table.primary_key_columns_count == 2);
    }
    {
        auto table = make_table<User>("users",
                                      make_column("id", &User::id, primary_key()),
                                      make_column("name", &User::name, primary_key()),
                                      make_column("date", &User::date, primary_key()));
        STATIC_REQUIRE(table.columns_count == 3);
        STATIC_REQUIRE(table.primary_key_columns_count == 3);
    }
}

TEST_CASE("table constraints are not columns; primary_key(...) gives the key and its order") {
    struct User {
        int id = 0;
        std::string name;
        int date = 0;
    };
    auto table = make_table<User>("users",
                                  make_column("id", &User::id),
                                  make_column("name", &User::name),
                                  make_column("date", &User::date),
                                  unique(&User::name),
                                  check(c(&User::date) > 0),
                                  primary_key(&User::date, &User::id));
    STATIC_REQUIRE(table.columns_count == 3);
    STATIC_REQUIRE(table.column_primary_keys_count == 0);
    STATIC_REQUIRE(table.primary_key_columns_count == 2);
    std::vector<std::string> columns;
    table.for_each_column([&columns](auto &column) {
        columns.push_back(column.name);
    });
    REQUIRE(columns == std::vector<std::string>{"id", "name", "date"});
    std::vector<std::string> key;
    table.for_each_primary_key_column([&key](auto &column) {
        key.push_back(column.name);
    });
    REQUIRE(key == std::vector<std::string>{"date", "id"});
    std::vector<std::string> inKey;
    table.for_each_column([&table, &inKey](auto &column) {
        inKey.push_back(column.name + (table.is_primary_key_column(column) ? "+" : "-"));
    });
    REQUIRE(inKey == std::vector<std::string>{"id+", "name-", "date+"});
    int constraints = 0;
    table.for_each_table_constraint([&constraints](auto &) {
        ++constraints;
    });
    REQUIRE(constraints == 3);
}
