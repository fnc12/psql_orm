#include <catch2/catch_all.hpp>

#include <cmath>  //  std::isnan, std::signbit
#include <cstdint>
#include <limits>
#include <optional>
#include <string>

#include "LibpqProxy.hpp"
#include "psql_orm.hpp"
#include "../framework/algorithm.hpp"
#include "../tests_common.hpp"

using namespace psql_orm;

namespace {
    struct Values {
        int64_t id = 0;
        bool flag = false;
        int16_t small = 0;
        int32_t regular = 0;
        int64_t big = 0;
        float single = 0;
        double twice = 0;
        std::string label;
        std::optional<std::string> maybeText;
        std::optional<int32_t> maybeInt;
    };
    
    auto makeValuesStorage(const std::string &connectionString) {
        return make_storage(connectionString,
                            make_table<Values>("psql_orm values",
                                               make_column("id", &Values::id, primary_key()),
                                               make_column("flag", &Values::flag),
                                               make_column("small", &Values::small),
                                               make_column("regular", &Values::regular),
                                               make_column("select", &Values::big),
                                               make_column("single", &Values::single),
                                               make_column("Twice", &Values::twice),
                                               make_column("label", &Values::label),
                                               make_column("maybe \"text\"", &Values::maybeText),
                                               make_column("maybe_int", &Values::maybeInt)));
    }
    
    void createValuesTable(const std::string &connectionString) {
        execTestSql(connectionString, "DROP TABLE IF EXISTS \"psql_orm values\"");
        execTestSql(connectionString,
                    "CREATE TABLE \"psql_orm values\" (id bigint PRIMARY KEY, flag boolean NOT NULL, "
                    "small smallint NOT NULL, regular integer NOT NULL, \"select\" bigint NOT NULL, "
                    "single real NOT NULL, \"Twice\" double precision NOT NULL, label text NOT NULL, "
                    "\"maybe \"\"text\"\"\" text, maybe_int integer)");
    }
    
    void requireSame(const Values &actual, const Values &expected) {
        REQUIRE(actual.id == expected.id);
        REQUIRE(actual.flag == expected.flag);
        REQUIRE(actual.small == expected.small);
        REQUIRE(actual.regular == expected.regular);
        REQUIRE(actual.big == expected.big);
        if (std::isnan(expected.single)) {
            REQUIRE(std::isnan(actual.single));
        } else {
            REQUIRE(actual.single == expected.single);
            REQUIRE(std::signbit(actual.single) == std::signbit(expected.single));
        }
        if (std::isnan(expected.twice)) {
            REQUIRE(std::isnan(actual.twice));
        } else {
            REQUIRE(actual.twice == expected.twice);
            REQUIRE(std::signbit(actual.twice) == std::signbit(expected.twice));
        }
        REQUIRE(actual.label == expected.label);
        REQUIRE(actual.maybeText == expected.maybeText);
        REQUIRE(actual.maybeInt == expected.maybeInt);
    }
}

TEST_CASE("types survive the round trip through a real server", "[integration]") {
    const std::string connectionString = testConnectionString();
    createValuesTable(connectionString);
    auto storage = makeValuesStorage(connectionString);
    
    const Values extremes{1,
                          true,
                          std::numeric_limits<int16_t>::min(),
                          std::numeric_limits<int32_t>::max(),
                          std::numeric_limits<int64_t>::min(),
                          std::numeric_limits<float>::denorm_min(),
                          0.1,
                          "it's a \\ \"quoted\" Привет",
                          std::string(""),
                          -7};
    const Values others{2,
                        false,
                        std::numeric_limits<int16_t>::max(),
                        std::numeric_limits<int32_t>::min(),
                        std::numeric_limits<int64_t>::max(),
                        -0.0f,
                        std::numeric_limits<double>::infinity(),
                        "",
                        std::nullopt,
                        std::nullopt};
    const Values nans{3,
                      true,
                      -1,
                      -1,
                      -1,
                      std::numeric_limits<float>::quiet_NaN(),
                      std::numeric_limits<double>::quiet_NaN(),
                      "NaN",
                      std::string("NULL"),
                      0};
    storage.insert(extremes);
    storage.insert(others);
    storage.insert(nans);
    requireSame(storage.get<Values>(1), extremes);
    requireSame(storage.get<Values>(2), others);
    requireSame(storage.get<Values>(3), nans);
    
    //  the server stored the values, not their text: compare with what it computes itself
    REQUIRE(execTestSql(connectionString,
                            "SELECT concat_ws(',', flag, small, regular, \"select\", \"Twice\" = 0.1::float8, "
                            "label, \"maybe \"\"text\"\"\" IS NULL, maybe_int) FROM \"psql_orm values\" "
                            "WHERE id = 1") ==
            "t,-32768,2147483647,-9223372036854775808,t,it's a \\ \"quoted\" Привет,f,-7");
    REQUIRE(execTestSql(connectionString,
                            "SELECT concat_ws(',', single::text, \"Twice\", \"maybe \"\"text\"\"\" IS NULL, "
                            "maybe_int IS NULL) FROM \"psql_orm values\" WHERE id = 2") == "-0,Infinity,t,t");
    
    Values changed = others;
    changed.maybeText = "now set";
    changed.maybeInt = 42;
    changed.twice = -1e300;
    storage.update(changed);
    requireSame(storage.get<Values>(2), changed);
    changed.maybeText = std::nullopt;
    storage.update(changed);
    requireSame(storage.get<Values>(2), changed);
    
    const auto all = storage.get_all<Values>();
    REQUIRE(all.size() == 3);
    
    storage.remove<Values>(2);
    REQUIRE(storage.get_all<Values>().size() == 2);
    storage.remove_all<Values>();
    REQUIRE(storage.get_all<Values>().empty());
    execTestSql(connectionString, "DROP TABLE \"psql_orm values\"");
}

TEST_CASE("std::string is read from varchar, char and name", "[integration]") {
    struct Texts {
        int32_t id = 0;
        std::string variable;
        std::string fixed;
        std::string identifier;
    };
    const std::string connectionString = testConnectionString();
    execTestSql(connectionString, "DROP TABLE IF EXISTS psql_orm_texts");
    execTestSql(connectionString,
                "CREATE TABLE psql_orm_texts (id integer PRIMARY KEY, variable varchar(10) NOT NULL, "
                "fixed char(4) NOT NULL, identifier name NOT NULL)");
    auto storage = make_storage(connectionString,
                                make_table<Texts>("psql_orm_texts",
                                                  make_column("id", &Texts::id, primary_key()),
                                                  make_column("variable", &Texts::variable),
                                                  make_column("fixed", &Texts::fixed),
                                                  make_column("identifier", &Texts::identifier)));
    storage.insert(Texts{1, "short", "ab", "pg_class"});
    const Texts texts = storage.get<Texts>(1);
    REQUIRE(texts.variable == "short");
    REQUIRE(texts.fixed == "ab  ");
    REQUIRE(texts.identifier == "pg_class");
    
    //  the server checks the length of varchar(10) against the text parameter
    bool caught = false;
    try {
        storage.insert(Texts{2, "far too long", "x", "y"});
    } catch (const pg_error &error) {
        caught = true;
        REQUIRE(error.code() == sqlstate::string_data_right_truncation);
    }
    REQUIRE(caught);
    execTestSql(connectionString, "DROP TABLE psql_orm_texts");
}

TEST_CASE("a column of another type on a real server is type_mismatch", "[integration]") {
    struct Narrow {
        int32_t id = 0;
        std::string name;
    };
    const std::string connectionString = testConnectionString();
    execTestSql(connectionString, "DROP TABLE IF EXISTS psql_orm_wide");
    execTestSql(connectionString, "CREATE TABLE psql_orm_wide (id bigint PRIMARY KEY, name text)");
    execTestSql(connectionString, "INSERT INTO psql_orm_wide VALUES (1, NULL)");
    auto storage = make_storage(connectionString,
                                make_table<Narrow>("psql_orm_wide",
                                                   make_column("id", &Narrow::id, primary_key()),
                                                   make_column("name", &Narrow::name)));
    REQUIRE_THROWS_MATCHES(storage.get_all<Narrow>(),
                           std::system_error,
                           Catch::Matchers::Predicate<std::system_error>([](const std::system_error &error) {
                               return error.code() == orm_error_code::type_mismatch &&
                                   std::string(error.what()) == "column \"id\": type OID 20 received, 23 (integer) "
                                                                "expected: Type of a result column does not match "
                                                                "the C++ type";
                           }));
    //  with the column narrowed to integer the type matches, and the NULL name is what does not fit
    execTestSql(connectionString, "ALTER TABLE psql_orm_wide ALTER COLUMN id TYPE integer");
    REQUIRE_THROWS_MATCHES(storage.get<Narrow>(1),
                           std::system_error,
                           Catch::Matchers::Predicate<std::system_error>([](const std::system_error &error) {
                               return error.code() == orm_error_code::type_mismatch &&
                                   std::string(error.what()) == "column \"name\": NULL received, the C++ type is "
                                                                "not nullable (use std::optional): Type of a result "
                                                                "column does not match the C++ type";
                           }));
    execTestSql(connectionString, "DROP TABLE psql_orm_wide");
}
