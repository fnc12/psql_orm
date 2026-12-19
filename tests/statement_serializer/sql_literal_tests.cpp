#include <catch2/catch_all.hpp>

#include <chrono>
#include <cmath>  //  std::ldexp
#include <cstddef>  //  std::byte
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "psql_orm.hpp"
#include "statement_serializer/sql_literal.hpp"

using psql_orm::internal::sql_literal;
using psql_orm::orm_error_code;

namespace {
    struct Money {
        std::string digits;
    };
}

namespace psql_orm {
    //  A type of the user with a text form for constants of the schema (D8).
    template<>
    struct type_traits<Money, void> {
        static constexpr std::string_view sql_type_name = "money";
        
        static std::string to_literal(const Money &value) {
            return value.digits;
        }
    };
}

TEST_CASE("sql_literal: strings are standard literals with apostrophes doubled") {
    REQUIRE(sql_literal(std::string("admin")) == "'admin'");
    REQUIRE(sql_literal(std::string()) == "''");
    REQUIRE(sql_literal(std::string("it's")) == "'it''s'");
    REQUIRE(sql_literal(std::string("''")) == "''''''");
    //  standard_conforming_strings is on: a backslash is an ordinary character, never E'...'
    REQUIRE(sql_literal(std::string("C:\\temp\\n")) == "'C:\\temp\\n'");
    REQUIRE(sql_literal("x\"y") == "'x\"y'");
    REQUIRE(sql_literal(std::string_view("view")) == "'view'");
    REQUIRE(sql_literal(std::string("Ünïcødé")) == "'Ünïcødé'");
}

TEST_CASE("sql_literal: a string with a NUL character throws") {
    const std::string text("a\0b", 3);
    REQUIRE_THROWS_MATCHES(sql_literal(text),
                           std::system_error,
                           Catch::Matchers::Predicate<std::system_error>([](const std::system_error &error) {
                               return error.code() == orm_error_code::nul_in_string_literal;
                           }));
}

TEST_CASE("sql_literal: integers, negative ones in parentheses") {
    REQUIRE(sql_literal(0) == "0");
    REQUIRE(sql_literal(42) == "42");
    REQUIRE(sql_literal(-1) == "(-1)");
    REQUIRE(sql_literal(std::int16_t(-32768)) == "(-32768)");
    REQUIRE(sql_literal(std::numeric_limits<std::int64_t>::min()) == "(-9223372036854775808)");
    REQUIRE(sql_literal(std::numeric_limits<std::int64_t>::max()) == "9223372036854775807");
    REQUIRE(sql_literal(std::numeric_limits<std::uint64_t>::max()) == "18446744073709551615");
}

TEST_CASE("sql_literal: bool and NULL") {
    REQUIRE(sql_literal(true) == "TRUE");
    REQUIRE(sql_literal(false) == "FALSE");
    REQUIRE(sql_literal(nullptr) == "NULL");
    REQUIRE(sql_literal(std::nullopt) == "NULL");
    REQUIRE(sql_literal(std::optional<int>()) == "NULL");
    REQUIRE(sql_literal(std::optional<int>(-3)) == "(-3)");
    REQUIRE(sql_literal(std::optional<std::string>("o'k")) == "'o''k'");
}

TEST_CASE("sql_literal: double and float round-trip") {
    //  std::to_chars gives the shortest form; without it (libc++, GCC before 11) max_digits10 digits
#if defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 201611L
    REQUIRE(sql_literal(0.1) == "0.1");
    REQUIRE(sql_literal(0.1f) == "0.1");
    REQUIRE(sql_literal(1e20) == "1e+20");
    REQUIRE(sql_literal(1.0 / 3) == "0.3333333333333333");
    REQUIRE(sql_literal(-std::ldexp(1.0, -30)) == "(-9.313225746154785e-10)");
#else
    REQUIRE(sql_literal(0.1) == "0.10000000000000001");
    REQUIRE(sql_literal(0.1f) == "0.100000001");
    REQUIRE(sql_literal(1e20) == "1e+20");
    REQUIRE(sql_literal(1.0 / 3) == "0.33333333333333331");
    REQUIRE(sql_literal(-std::ldexp(1.0, -30)) == "(-9.3132257461547852e-10)");
#endif
    //  the same in both: exact in few digits
    REQUIRE(sql_literal(1.5) == "1.5");
    REQUIRE(sql_literal(-0.25f) == "(-0.25)");
    //  a whole number stays numeric, not integer: 100.0 / 3 is not an integer division
    REQUIRE(sql_literal(100.0) == "100.0");
    REQUIRE(sql_literal(0.0) == "0.0");
    REQUIRE(sql_literal(-0.0) == "(-0.0)");
    REQUIRE(sql_literal(-7.0f) == "(-7.0)");
}

TEST_CASE("sql_literal: NaN and the infinities as typed strings") {
    REQUIRE(sql_literal(std::numeric_limits<double>::quiet_NaN()) == "'NaN'::double precision");
    REQUIRE(sql_literal(std::numeric_limits<double>::infinity()) == "'Infinity'::double precision");
    REQUIRE(sql_literal(-std::numeric_limits<double>::infinity()) == "'-Infinity'::double precision");
    REQUIRE(sql_literal(std::numeric_limits<float>::quiet_NaN()) == "'NaN'::real");
    REQUIRE(sql_literal(std::numeric_limits<float>::infinity()) == "'Infinity'::real");
    REQUIRE(sql_literal(-std::numeric_limits<float>::infinity()) == "'-Infinity'::real");
}

TEST_CASE("sql_literal: other types through type_traits<T>::to_literal") {
    REQUIRE(sql_literal(Money{"12.50"}) == "'12.50'::money");
    REQUIRE(sql_literal(Money{"it's"}) == "'it''s'::money");
    REQUIRE(sql_literal(std::optional<Money>(Money{"1"})) == "'1'::money");
}

TEST_CASE("sql_literal: numeric, uuid and bytea") {
    REQUIRE(sql_literal(psql_orm::numeric("12.50")) == "'12.50'::numeric");
    REQUIRE(sql_literal(psql_orm::numeric("-1e-3")) == "'-0.001'::numeric");
    REQUIRE(sql_literal(psql_orm::numeric("NaN")) == "'NaN'::numeric");
    REQUIRE(sql_literal(psql_orm::uuid("A0EEBC99-9C0B-4EF8-BB6D-6BB9BD380A11")) ==
            "'a0eebc99-9c0b-4ef8-bb6d-6bb9bd380a11'::uuid");
    REQUIRE(sql_literal(std::optional<psql_orm::uuid>()) == "NULL");
    //  the hex form of bytea; the backslash is an ordinary character of a standard string
    REQUIRE(sql_literal(std::vector<std::byte>{std::byte(0x00), std::byte(0x0a), std::byte(0xff)}) ==
            "'\\x000aff'::bytea");
    REQUIRE(sql_literal(std::vector<std::byte>()) == "'\\x'::bytea");
}

TEST_CASE("sql_literal: date, time, timestamp, timestamptz and interval") {
    using psql_orm::date;
    using psql_orm::interval;
    using psql_orm::timestamp;
    using psql_orm::timestamptz;
    REQUIRE(sql_literal(date(2026, 12, 19)) == "'2026-12-19'::date");
    REQUIRE(sql_literal(date(-43, 3, 15)) == "'0044-03-15 BC'::date");
    REQUIRE(sql_literal(date::infinity()) == "'infinity'::date");
    REQUIRE(sql_literal(psql_orm::time(10, 0, 0, 120000)) == "'10:00:00.12'::time without time zone");
    REQUIRE(sql_literal(timestamp(date(2026, 12, 19), psql_orm::time(10, 11, 12, 345678))) ==
            "'2026-12-19 10:11:12.345678'::timestamp without time zone");
    REQUIRE(sql_literal(timestamp::minus_infinity()) == "'-infinity'::timestamp without time zone");
    //  the offset is written, so the TimeZone of the session does not matter
    REQUIRE(sql_literal(timestamptz(std::chrono::microseconds(1797657072345678))) ==
            "'2026-12-19 05:11:12.345678+00'::timestamp with time zone");
    REQUIRE(sql_literal(timestamptz(std::chrono::microseconds(-63517780800000000))) ==
            "'0044-03-15 12:00:00+00 BC'::timestamp with time zone");
    REQUIRE(sql_literal(timestamptz::max()) == "'infinity'::timestamp with time zone");
    //  every field with its sign, read alike whatever IntervalStyle is
    REQUIRE(sql_literal(interval{1, 2, -91800000001}) == "'+1 mons +2 days -25:30:00.000001'::interval");
    REQUIRE(sql_literal(interval{-1, 2, 1000000}) == "'-1 mons +2 days +00:00:01'::interval");
    REQUIRE(sql_literal(interval{}) == "'+0 mons +0 days +00:00:00'::interval");
    REQUIRE(sql_literal(interval{std::numeric_limits<std::int32_t>::min(),
                                 0,
                                 std::numeric_limits<std::int64_t>::min() + 1}) ==
            "'-2147483648 mons +0 days -2562047788:00:54.775807'::interval");
    REQUIRE(sql_literal(interval::infinity()) == "'infinity'::interval");
    REQUIRE(sql_literal(std::optional<interval>()) == "NULL");
}
