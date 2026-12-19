#include <catch2/catch_all.hpp>

#include <string>
#include <utility>
#include <vector>

#include "psql_orm.hpp"

using psql_orm::numeric;
using psql_orm::orm_error_code;

TEST_CASE("numeric: the text as the server prints it") {
    //  the text of v::numeric::text on PostgreSQL 17 for each input v
    const std::vector<std::pair<std::string, std::string>> printed{
        {"0", "0"},
        {"0.00", "0.00"},
        {"12.50", "12.50"},
        {"-12.50", "-12.50"},
        {"123456789.000123", "123456789.000123"},
        {"1e3", "1000"},
        {"1.5e3", "1500"},
        {"1.50e1", "15.0"},
        {"1e-3", "0.001"},
        {"1.5E+2", "150"},
        {"007.10", "7.10"},
        {"-0", "0"},
        {"-0.000", "0.000"},
        {"+5", "5"},
        {".5", "0.5"},
        {"5.", "5"},
        {"0e5", "0"},
        {"NaN", "NaN"},
        {"nan", "NaN"},
        {"Infinity", "Infinity"},
        {"+infinity", "Infinity"},
        {"-Infinity", "-Infinity"},
        {"inf", "Infinity"},
        {"-INF", "-Infinity"},
    };
    for (const auto &pair: printed) {
        INFO(pair.first);
        REQUIRE(numeric(pair.first).str() == pair.second);
    }
    REQUIRE(numeric().str() == "0");
    REQUIRE(numeric(42).str() == "42");
    REQUIRE(numeric(-9223372036854775807LL - 1).str() == "-9223372036854775808");
    REQUIRE(numeric(18446744073709551615ULL).str() == "18446744073709551615");
    REQUIRE(numeric("1e1001").str() == "1" + std::string(1001, '0'));
    REQUIRE(numeric("1e-1001").str() == "0." + std::string(1000, '0') + "1");
}

TEST_CASE("numeric: equal when the texts are") {
    REQUIRE(numeric("1.5") == numeric("15e-1"));
    REQUIRE(numeric("1.5") != numeric("1.50"));
    REQUIRE(numeric("-0") == numeric("0"));
    REQUIRE(numeric("NaN") == numeric("nan"));
    REQUIRE(numeric("NaN").is_nan());
    REQUIRE_FALSE(numeric("1").is_nan());
    REQUIRE(numeric("-inf").is_infinite());
    REQUIRE_FALSE(numeric("NaN").is_infinite());
}

TEST_CASE("numeric: text that is not a number throws invalid_numeric") {
    const std::vector<std::string> invalid{
        "",
        "-",
        ".",
        "abc",
        "1.2.3",
        "1e",
        "1e+",
        "e5",
        "1,5",
        " 1",
        "1 ",
        "0x10",
        "1_000",
        "+nan",
        "--1",
        "1e2000000",
        "1" + std::string(131072, '0'),
        "0." + std::string(16383, '0') + "1",
    };
    for (const std::string &text: invalid) {
        INFO(text);
        REQUIRE_THROWS_MATCHES(numeric(text),
                               std::system_error,
                               Catch::Matchers::Predicate<std::system_error>([&text](const std::system_error &error) {
                                   return error.code() == orm_error_code::invalid_numeric &&
                                       std::string(error.what()) == "\"" + text + "\": Text is not a numeric value";
                               }));
    }
    //  the limits themselves are numbers
    REQUIRE(numeric("1" + std::string(131071, '0')).str().size() == 131072);
    REQUIRE(numeric("0." + std::string(16382, '0') + "1").str().size() == 16385);
}
