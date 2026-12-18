#include <catch2/catch_all.hpp>

#include "schema/table.hpp"
#include "schema/column.hpp"
#include "schema/constraints.hpp"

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
