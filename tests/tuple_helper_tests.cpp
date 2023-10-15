#include <catch2/catch_all.hpp>
#include <any>
#include <variant>

#include "tuple_helper.hpp"

using namespace psql_orm;

TEST_CASE("tuple iteration tests") {
    using Value = std::variant<int, std::string, float>;
    
    auto tuple = std::make_tuple(1, std::string("123"), 50.f);
    std::vector<Value> expected{1, std::string("123"), 50.f};
    std::vector<Value> values;
    internal::iterate_tuple(tuple, [&values] (auto &value) {
        values.push_back(value);
    });
    REQUIRE(values == expected);
}

TEST_CASE("tuple_contains") {
    using internal::tuple_contains;
    {
        using Tuple = std::tuple<>;
        STATIC_REQUIRE(!tuple_contains<int, Tuple>::value);
        STATIC_REQUIRE(!tuple_contains<float, Tuple>::value);
        STATIC_REQUIRE(!tuple_contains<std::string, Tuple>::value);
    }
    {
        using Tuple = std::tuple<int>;
        STATIC_REQUIRE(tuple_contains<int, Tuple>::value);
        STATIC_REQUIRE(!tuple_contains<float, Tuple>::value);
        STATIC_REQUIRE(!tuple_contains<std::string, Tuple>::value);
    }
    {
        using Tuple = std::tuple<float>;
        STATIC_REQUIRE(!tuple_contains<int, Tuple>::value);
        STATIC_REQUIRE(tuple_contains<float, Tuple>::value);
        STATIC_REQUIRE(!tuple_contains<std::string, Tuple>::value);
    }
    {
        using Tuple = std::tuple<std::string>;
        STATIC_REQUIRE(!tuple_contains<int, Tuple>::value);
        STATIC_REQUIRE(!tuple_contains<float, Tuple>::value);
        STATIC_REQUIRE(tuple_contains<std::string, Tuple>::value);
    }
    {
        using Tuple = std::tuple<int, float>;
        STATIC_REQUIRE(tuple_contains<int, Tuple>::value);
        STATIC_REQUIRE(tuple_contains<float, Tuple>::value);
        STATIC_REQUIRE(!tuple_contains<std::string, Tuple>::value);
    }
    {
        using Tuple = std::tuple<float, int>;
        STATIC_REQUIRE(tuple_contains<int, Tuple>::value);
        STATIC_REQUIRE(tuple_contains<float, Tuple>::value);
        STATIC_REQUIRE(!tuple_contains<std::string, Tuple>::value);
    }
    {
        using Tuple = std::tuple<int, std::string>;
        STATIC_REQUIRE(tuple_contains<int, Tuple>::value);
        STATIC_REQUIRE(!tuple_contains<float, Tuple>::value);
        STATIC_REQUIRE(tuple_contains<std::string, Tuple>::value);
    }
    {
        using Tuple = std::tuple<std::string, int>;
        STATIC_REQUIRE(tuple_contains<int, Tuple>::value);
        STATIC_REQUIRE(!tuple_contains<float, Tuple>::value);
        STATIC_REQUIRE(tuple_contains<std::string, Tuple>::value);
    }
    {
        using Tuple = std::tuple<int, float, std::string>;
        STATIC_REQUIRE(tuple_contains<int, Tuple>::value);
        STATIC_REQUIRE(tuple_contains<float, Tuple>::value);
        STATIC_REQUIRE(tuple_contains<std::string, Tuple>::value);
    }
    {
        using Tuple = std::tuple<int, std::string, float>;
        STATIC_REQUIRE(tuple_contains<int, Tuple>::value);
        STATIC_REQUIRE(tuple_contains<float, Tuple>::value);
        STATIC_REQUIRE(tuple_contains<std::string, Tuple>::value);
    }
    {
        using Tuple = std::tuple<float, std::string, int>;
        STATIC_REQUIRE(tuple_contains<int, Tuple>::value);
        STATIC_REQUIRE(tuple_contains<float, Tuple>::value);
        STATIC_REQUIRE(tuple_contains<std::string, Tuple>::value);
    }
    {
        using Tuple = std::tuple<float, int, std::string>;
        STATIC_REQUIRE(tuple_contains<int, Tuple>::value);
        STATIC_REQUIRE(tuple_contains<float, Tuple>::value);
        STATIC_REQUIRE(tuple_contains<std::string, Tuple>::value);
    }
}
