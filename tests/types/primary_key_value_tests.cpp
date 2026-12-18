#include <catch2/catch_all.hpp>

#include <cstdint>
#include <limits>
#include <optional>
#include <string>

#include "psql_orm.hpp"

using psql_orm::orm_error_code;
using psql_orm::internal::primary_key_value;

namespace {
    auto isOutOfRange(std::string message) {
        return Catch::Matchers::Predicate<std::system_error>([message](const std::system_error &error) {
            return error.code() == orm_error_code::primary_key_out_of_range && std::string(error.what()) == message;
        });
    }
    
    std::string outOfRange(std::string what) {
        return "column \"id\": " + what + ": Primary key value does not fit the type of its column";
    }
}

TEST_CASE("primary_key_value: an id that fits is converted to the type of the column") {
    REQUIRE(primary_key_value<std::int32_t>(std::int64_t(-2147483648LL), "id") == -2147483647 - 1);
    REQUIRE(primary_key_value<std::int32_t>(std::int64_t(2147483647), "id") == 2147483647);
    REQUIRE(primary_key_value<std::int16_t>(-32768, "id") == -32768);
    REQUIRE(primary_key_value<std::int64_t>(std::uint64_t(9223372036854775807ULL), "id") == 9223372036854775807LL);
    REQUIRE(primary_key_value<std::int64_t>(std::int16_t(-5), "id") == -5);
    REQUIRE(primary_key_value<std::optional<std::int16_t>>(std::int64_t(70), "id") == std::int16_t(70));
    REQUIRE(primary_key_value<bool>(1, "id") == true);
    REQUIRE(primary_key_value<std::int32_t>(true, "id") == 1);
    REQUIRE(primary_key_value<double>(std::int64_t(9007199254740992LL), "id") == 9007199254740992.0);
    REQUIRE(primary_key_value<double>(std::int64_t(-9223372036854775807LL - 1), "id") == -9223372036854775808.0);
    REQUIRE(primary_key_value<float>(0.5, "id") == 0.5f);
    REQUIRE(primary_key_value<double>(1.9f, "id") == double(1.9f));
    REQUIRE(primary_key_value<std::string>("core", "id") == "core");
}

TEST_CASE("primary_key_value: an id the column cannot hold exactly throws") {
    REQUIRE_THROWS_MATCHES(primary_key_value<std::int32_t>(std::int64_t(4294967297LL), "id"),
                           std::system_error,
                           isOutOfRange(outOfRange("4294967297 does not fit integer")));
    REQUIRE_THROWS_MATCHES(primary_key_value<std::int16_t>(70000, "id"),
                           std::system_error,
                           isOutOfRange(outOfRange("70000 does not fit smallint")));
    REQUIRE_THROWS_MATCHES(primary_key_value<std::optional<std::int16_t>>(70000, "id"),
                           std::system_error,
                           isOutOfRange(outOfRange("70000 does not fit smallint")));
    REQUIRE_THROWS_MATCHES(primary_key_value<std::int16_t>(-32769, "id"),
                           std::system_error,
                           isOutOfRange(outOfRange("-32769 does not fit smallint")));
    //  the same bits, another sign
    REQUIRE_THROWS_MATCHES(primary_key_value<std::int64_t>(std::uint64_t(18446744073709551615ULL), "id"),
                           std::system_error,
                           isOutOfRange(outOfRange("18446744073709551615 does not fit bigint")));
    REQUIRE_THROWS_MATCHES(primary_key_value<bool>(2, "id"),
                           std::system_error,
                           isOutOfRange(outOfRange("2 does not fit boolean")));
    //  2^53 + 1 rounds to 2^53 in double
    REQUIRE_THROWS_MATCHES(primary_key_value<double>(std::int64_t(9007199254740993LL), "id"),
                           std::system_error,
                           isOutOfRange(outOfRange("9007199254740993 does not fit double precision")));
    //  rounds up to 2^63, which int64_t cannot hold
    REQUIRE_THROWS_MATCHES(primary_key_value<double>(std::numeric_limits<std::int64_t>::max(), "id"),
                           std::system_error,
                           isOutOfRange(outOfRange("9223372036854775807 does not fit double precision")));
    REQUIRE_THROWS_MATCHES(primary_key_value<float>(0.1, "id"),
                           std::system_error,
                           isOutOfRange(outOfRange("0.100000 does not fit real")));
    REQUIRE_THROWS_MATCHES(primary_key_value<float>(1e300, "id"),
                           std::system_error,
                           isOutOfRange(outOfRange(std::to_string(1e300) + " does not fit real")));
}
