#include <catch2/catch_all.hpp>

#include <chrono>
#include <cstdint>
#include <limits>
#include <string>
#include <system_error>
#include <vector>

#include "psql_orm.hpp"

using psql_orm::date;
using psql_orm::interval;
using psql_orm::orm_error_code;
using psql_orm::timestamp;

namespace {
    auto isError(orm_error_code code, std::string message) {
        return Catch::Matchers::Predicate<std::system_error>([code, message](const std::system_error &error) {
            return error.code() == code && std::string(error.what()) == message;
        });
    }
}

TEST_CASE("date: days since 2000-01-01 and the text the server prints") {
    struct Case {
        int year;
        unsigned month;
        unsigned day;
        std::int32_t days;
        std::string text;
    };
    //  date_send and ::text of PostgreSQL 17 for each date
    const std::vector<Case> cases{
        {2000, 1, 1, 0, "2000-01-01"},
        {1970, 1, 1, -10957, "1970-01-01"},
        {2026, 12, 19, 0x2679, "2026-12-19"},
        {1999, 12, 31, -1, "1999-12-31"},
        {2024, 2, 29, 0x2279, "2024-02-29"},
        {1, 1, 1, -730119, "0001-01-01"},
        {0, 12, 31, -730120, "0001-12-31 BC"},
        {-43, 3, 15, -746117, "0044-03-15 BC"},
        {-4712, 1, 1, -2451507, "4713-01-01 BC"},
        {-4713, 11, 24, -2451545, "4714-11-24 BC"},
        {10000, 1, 1, 0x2c95d4, "10000-01-01"},
        {5874897, 12, 31, 0x7fda970c, "5874897-12-31"},
    };
    for (const Case &value: cases) {
        INFO(value.text);
        const date day(value.year, value.month, value.day);
        REQUIRE(day.days_since_2000() == value.days);
        REQUIRE(day.str() == value.text);
        REQUIRE(day.year() == value.year);
        REQUIRE(day.month() == value.month);
        REQUIRE(day.day() == value.day);
        REQUIRE(day.is_finite());
        REQUIRE(date::from_days_since_2000(value.days) == day);
    }
    REQUIRE(date().str() == "1970-01-01");
    REQUIRE(date::infinity().str() == "infinity");
    REQUIRE(date::minus_infinity().str() == "-infinity");
    REQUIRE(date::infinity().days_since_2000() == std::numeric_limits<std::int32_t>::max());
    REQUIRE(date::minus_infinity().days_since_2000() == std::numeric_limits<std::int32_t>::min());
    REQUIRE(date::infinity().is_infinity());
    REQUIRE_FALSE(date::infinity().is_finite());
    REQUIRE(date::minus_infinity().is_minus_infinity());
    REQUIRE(date::from_days_since_2000(std::numeric_limits<std::int32_t>::max()) == date::infinity());
}

TEST_CASE("date: every day of four centuries goes to its days and back") {
    std::int32_t expected = date(1900, 1, 1).days_since_2000();
    for (int year = 1900; year < 2300; ++year) {
        for (unsigned month = 1; month <= 12; ++month) {
            const unsigned last = month == 2 ? ((year % 4 == 0 && (year % 100 != 0 || year % 400 == 0)) ? 29 : 28)
                                  : (month == 4 || month == 6 || month == 9 || month == 11) ? 30
                                                                                            : 31;
            for (unsigned day = 1; day <= last; ++day) {
                const date value(year, month, day);
                if (value.days_since_2000() != expected || value.year() != year || value.month() != month ||
                    value.day() != day) {
                    FAIL(value.str() + " is not " + std::to_string(year) + "-" + std::to_string(month) + "-" +
                         std::to_string(day));
                }
                ++expected;
            }
        }
    }
    REQUIRE(expected == date(2300, 1, 1).days_since_2000());
}

TEST_CASE("date: a day that does not exist or that the server does not keep throws invalid_date") {
    REQUIRE_THROWS_MATCHES(date(2026, 2, 29),
                           std::system_error,
                           isError(orm_error_code::invalid_date,
                                   "year 2026, month 2, day 29: Not a date PostgreSQL keeps"));
    REQUIRE_THROWS_MATCHES(date(1900, 2, 29), std::system_error, isError(orm_error_code::invalid_date,
                                                                         "year 1900, month 2, day 29: Not a date "
                                                                         "PostgreSQL keeps"));
    REQUIRE_THROWS_MATCHES(date(2026, 13, 1),
                           std::system_error,
                           isError(orm_error_code::invalid_date,
                                   "year 2026, month 13, day 1: Not a date PostgreSQL keeps"));
    REQUIRE_THROWS_MATCHES(date(2026, 0, 1),
                           std::system_error,
                           isError(orm_error_code::invalid_date,
                                   "year 2026, month 0, day 1: Not a date PostgreSQL keeps"));
    REQUIRE_THROWS_MATCHES(date(2026, 4, 31),
                           std::system_error,
                           isError(orm_error_code::invalid_date,
                                   "year 2026, month 4, day 31: Not a date PostgreSQL keeps"));
    REQUIRE_THROWS_MATCHES(date(2026, 1, 0),
                           std::system_error,
                           isError(orm_error_code::invalid_date,
                                   "year 2026, month 1, day 0: Not a date PostgreSQL keeps"));
    REQUIRE_THROWS_MATCHES(date(-4713, 11, 23),
                           std::system_error,
                           isError(orm_error_code::invalid_date,
                                   "year -4713, month 11, day 23: Not a date PostgreSQL keeps"));
    REQUIRE_THROWS_MATCHES(date(5874898, 1, 1),
                           std::system_error,
                           isError(orm_error_code::invalid_date,
                                   "year 5874898, month 1, day 1: Not a date PostgreSQL keeps"));
    REQUIRE(date(2000, 2, 29).str() == "2000-02-29");
}

TEST_CASE("date: compared as days, the infinities at the ends") {
    REQUIRE(date(2026, 12, 19) == date(2026, 12, 19));
    REQUIRE(date(2026, 12, 19) != date(2026, 12, 20));
    REQUIRE(date(2026, 12, 19) < date(2026, 12, 20));
    REQUIRE(date(2026, 12, 19) <= date(2026, 12, 19));
    REQUIRE(date(2027, 1, 1) > date(2026, 12, 31));
    REQUIRE(date(2027, 1, 1) >= date(2027, 1, 1));
    REQUIRE(date(-43, 3, 15) < date(1, 1, 1));
    REQUIRE(date::minus_infinity() < date(-4713, 11, 24));
    REQUIRE(date::infinity() > date(5874897, 12, 31));
}

#if defined(__cpp_lib_chrono) && __cpp_lib_chrono >= 201907L
TEST_CASE("date: std::chrono::year_month_day and sys_days of C++20") {
    using namespace std::chrono;
    const date fromCalendar = year_month_day(year(2026), month(12), day(19));
    REQUIRE(fromCalendar == date(2026, 12, 19));
    REQUIRE(year_month_day(fromCalendar) == year_month_day(year(2026), month(12), day(19)));
    const date fromDays = sys_days(days(0));
    REQUIRE(fromDays == date(1970, 1, 1));
    REQUIRE(sys_days(date(2000, 1, 1)).time_since_epoch().count() == 10957);
    REQUIRE(year_month_day(date(-43, 3, 15)) == year_month_day(year(-43), month(3), day(15)));
    REQUIRE_THROWS_MATCHES(date(year_month_day(year(2026), month(2), day(30))),
                           std::system_error,
                           isError(orm_error_code::invalid_date,
                                   "year 2026, month 2, day 30: Not a date PostgreSQL keeps"));
    REQUIRE_THROWS_MATCHES(sys_days(date::infinity()),
                           std::system_error,
                           isError(orm_error_code::invalid_date,
                                   "infinity has no calendar date: Not a date PostgreSQL keeps"));
    REQUIRE_THROWS_MATCHES(year_month_day(date::minus_infinity()),
                           std::system_error,
                           isError(orm_error_code::invalid_date,
                                   "-infinity has no calendar date: Not a date PostgreSQL keeps"));
    REQUIRE(year_month_day(date(32767, 12, 31)) == year_month_day(year(32767), month(12), day(31)));
    REQUIRE(year_month_day(date(-4713, 11, 24)) == year_month_day(year(-4713), month(11), day(24)));
    REQUIRE_THROWS_MATCHES(year_month_day(date(32768, 1, 1)),
                           std::system_error,
                           isError(orm_error_code::invalid_date,
                                   "32768-01-01 is out of the range of std::chrono::year: Not a date PostgreSQL keeps"));
    REQUIRE_THROWS_MATCHES(year_month_day(date(5874897, 12, 31)),
                           std::system_error,
                           isError(orm_error_code::invalid_date,
                                   "5874897-12-31 is out of the range of std::chrono::year: Not a date PostgreSQL keeps"));
    REQUIRE(sys_days(date(32768, 1, 1)) == sys_days(year_month_day(year(32767), month(12), day(31))) + days(1));
}
#endif

TEST_CASE("time: microseconds since midnight and the text the server prints") {
    using std::chrono::microseconds;
    REQUIRE(psql_orm::time().str() == "00:00:00");
    REQUIRE(psql_orm::time(12, 34, 56, 500000).str() == "12:34:56.5");
    REQUIRE(psql_orm::time(12, 34, 56, 500000).since_midnight() == microseconds(0x0a8be1bd20));
    REQUIRE(psql_orm::time(23, 59, 59, 999999).since_midnight() == microseconds(0x141dd75fff));
    REQUIRE(psql_orm::time(23, 59, 59, 999999).str() == "23:59:59.999999");
    REQUIRE(psql_orm::time(24, 0, 0).str() == "24:00:00");
    REQUIRE(psql_orm::time(24, 0, 0).since_midnight() == microseconds(0x141dd76000));
    REQUIRE(psql_orm::time(1, 2, 3, 1).str() == "01:02:03.000001");
    REQUIRE(psql_orm::time(10, 0, 0, 120000).str() == "10:00:00.12");
    REQUIRE(psql_orm::time(std::chrono::hours(10) + std::chrono::milliseconds(120)) ==
            psql_orm::time(10, 0, 0, 120000));
    const psql_orm::time value(microseconds(0x00dde878c1));
    REQUIRE(value.hour() == 1);
    REQUIRE(value.minute() == 2);
    REQUIRE(value.second() == 3);
    REQUIRE(value.microsecond() == 1);
    REQUIRE(psql_orm::time(1, 0, 0) < psql_orm::time(1, 0, 0, 1));
    REQUIRE(psql_orm::time(1, 0, 0) <= psql_orm::time(1, 0, 0));
    REQUIRE(psql_orm::time(2, 0, 0) > psql_orm::time(1, 59, 59));
    REQUIRE(psql_orm::time(2, 0, 0) >= psql_orm::time(2, 0, 0));
    REQUIRE(psql_orm::time(2, 0, 0) != psql_orm::time(2, 0, 1));
}

TEST_CASE("time: a value outside of the day throws invalid_time") {
    using std::chrono::microseconds;
    REQUIRE_THROWS_MATCHES(psql_orm::time(24, 0, 0, 1),
                           std::system_error,
                           isError(orm_error_code::invalid_time,
                                   "hour 24, minute 0, second 0, microsecond 1: Not a time of day"));
    REQUIRE_THROWS_MATCHES(psql_orm::time(12, 60, 0),
                           std::system_error,
                           isError(orm_error_code::invalid_time,
                                   "hour 12, minute 60, second 0, microsecond 0: Not a time of day"));
    REQUIRE_THROWS_MATCHES(psql_orm::time(-1, 0, 0),
                           std::system_error,
                           isError(orm_error_code::invalid_time,
                                   "hour -1, minute 0, second 0, microsecond 0: Not a time of day"));
    REQUIRE_THROWS_MATCHES(psql_orm::time(0, 0, 60),
                           std::system_error,
                           isError(orm_error_code::invalid_time,
                                   "hour 0, minute 0, second 60, microsecond 0: Not a time of day"));
    REQUIRE_THROWS_MATCHES(psql_orm::time(0, 0, 0, 1000000),
                           std::system_error,
                           isError(orm_error_code::invalid_time,
                                   "hour 0, minute 0, second 0, microsecond 1000000: Not a time of day"));
    REQUIRE_THROWS_MATCHES(psql_orm::time(microseconds(86400000001)),
                           std::system_error,
                           isError(orm_error_code::invalid_time,
                                   "86400000001 microseconds since midnight: Not a time of day"));
    REQUIRE_THROWS_MATCHES(psql_orm::time(microseconds(-1)),
                           std::system_error,
                           isError(orm_error_code::invalid_time,
                                   "-1 microseconds since midnight: Not a time of day"));
}

TEST_CASE("timestamp: microseconds since 2000-01-01 and the text the server prints") {
    struct Case {
        timestamp value;
        std::int64_t microseconds;
        std::string text;
    };
    //  timestamp_send and ::text of PostgreSQL 17 for each timestamp
    const std::vector<Case> cases{
        {timestamp(date(2000, 1, 1), psql_orm::time()), 0, "2000-01-01 00:00:00"},
        {timestamp(), -946684800000000, "1970-01-01 00:00:00"},
        {timestamp(date(2026, 12, 19), psql_orm::time(10, 11, 12, 345678)),
         0x000305f89ce3f64e,
         "2026-12-19 10:11:12.345678"},
        {timestamp(date(-43, 3, 15), psql_orm::time(12, 0, 0)),
         std::int64_t(0xff1af9e8fb46d000),
         "0044-03-15 12:00:00 BC"},
        {timestamp(date(-4712, 1, 1), psql_orm::time()), std::int64_t(0xfd0f7fbdaf17e000), "4713-01-01 00:00:00 BC"},
        {timestamp(date(294276, 12, 31), psql_orm::time(23, 59, 59, 999999)),
         0x7fffff5bb3b29fff,
         "294276-12-31 23:59:59.999999"},
        {timestamp(date(1999, 12, 31), psql_orm::time(23, 59, 59, 999999)), -1, "1999-12-31 23:59:59.999999"},
        {timestamp(date(1999, 12, 31), psql_orm::time(24, 0, 0)), 0, "2000-01-01 00:00:00"},
        {timestamp::infinity(), std::numeric_limits<std::int64_t>::max(), "infinity"},
        {timestamp::minus_infinity(), std::numeric_limits<std::int64_t>::min(), "-infinity"},
    };
    for (const Case &value: cases) {
        INFO(value.text);
        REQUIRE(value.value.microseconds_since_2000() == value.microseconds);
        REQUIRE(value.value.str() == value.text);
        REQUIRE(timestamp::from_microseconds_since_2000(value.microseconds) == value.value);
    }
    const timestamp moment(date(-43, 3, 15), psql_orm::time(12, 0, 0, 1));
    REQUIRE(moment.day() == date(-43, 3, 15));
    REQUIRE(moment.time_of_day() == psql_orm::time(12, 0, 0, 1));
    REQUIRE(timestamp::infinity().day() == date::infinity());
    REQUIRE(timestamp::minus_infinity().day() == date::minus_infinity());
    REQUIRE(timestamp::infinity().time_of_day() == psql_orm::time());
    REQUIRE(timestamp::infinity().is_infinity());
    REQUIRE(timestamp::minus_infinity().is_minus_infinity());
    REQUIRE_FALSE(timestamp::minus_infinity().is_finite());
    REQUIRE(timestamp().is_finite());
    REQUIRE(timestamp::minus_infinity() < moment);
    REQUIRE(moment < timestamp());
    REQUIRE(moment <= moment);
    REQUIRE(timestamp::infinity() > timestamp());
    REQUIRE(timestamp() >= timestamp());
    REQUIRE(timestamp() != moment);
}

TEST_CASE("timestamp: a value the server does not keep throws invalid_timestamp") {
    REQUIRE_THROWS_MATCHES(timestamp(date(294277, 1, 1), psql_orm::time()),
                           std::system_error,
                           isError(orm_error_code::invalid_timestamp,
                                   "294277-01-01 00:00:00: Not a timestamp PostgreSQL keeps"));
    REQUIRE_THROWS_MATCHES(timestamp(date(294276, 12, 31), psql_orm::time(24, 0, 0)),
                           std::system_error,
                           isError(orm_error_code::invalid_timestamp,
                                   "294276-12-31 24:00:00: Not a timestamp PostgreSQL keeps"));
    REQUIRE_THROWS_MATCHES(timestamp(date(5874897, 12, 31), psql_orm::time()),
                           std::system_error,
                           isError(orm_error_code::invalid_timestamp,
                                   "5874897-12-31 00:00:00: Not a timestamp PostgreSQL keeps"));
    REQUIRE_THROWS_MATCHES(timestamp(date::infinity(), psql_orm::time()),
                           std::system_error,
                           isError(orm_error_code::invalid_timestamp,
                                   "infinity 00:00:00: Not a timestamp PostgreSQL keeps"));
    REQUIRE(timestamp(date(-4713, 11, 24), psql_orm::time()).str() == "4714-11-24 00:00:00 BC");
}

#if defined(__cpp_lib_chrono) && __cpp_lib_chrono >= 201907L
TEST_CASE("timestamp: std::chrono::local_time of C++20") {
    using namespace std::chrono;
    const timestamp fromLocal = local_time<microseconds>(local_days(year(2026) / 12 / 19) + 10h + 11min + 12s +
                                                         345678us);
    REQUIRE(fromLocal == timestamp(date(2026, 12, 19), psql_orm::time(10, 11, 12, 345678)));
    REQUIRE(local_time<microseconds>(timestamp()).time_since_epoch().count() == 0);
    REQUIRE(local_time<microseconds>(fromLocal) ==
            local_time<microseconds>(local_days(year(2026) / 12 / 19) + 10h + 11min + 12s + 345678us));
    REQUIRE_THROWS_MATCHES(local_time<microseconds>(timestamp::infinity()),
                           std::system_error,
                           isError(orm_error_code::invalid_timestamp,
                                   "infinity is not a local_time of microseconds: Not a timestamp PostgreSQL keeps"));
    REQUIRE_THROWS_MATCHES(timestamp(local_time<microseconds>::min()),
                           std::system_error,
                           isError(orm_error_code::invalid_timestamp,
                                   "-9223372036854775808 microseconds since 1970-01-01: Not a timestamp PostgreSQL "
                                   "keeps"));
    //  the last years the server keeps do not fit the microseconds since 1970 in int64
    REQUIRE_THROWS_MATCHES(
        local_time<microseconds>(timestamp(date(294276, 12, 31), psql_orm::time(23, 59, 59, 999999))),
        std::system_error,
        isError(orm_error_code::invalid_timestamp,
                "294276-12-31 23:59:59.999999 is not a local_time of microseconds: Not a timestamp PostgreSQL keeps"));
    REQUIRE(timestamp(local_time<microseconds>::max()).str() == "294247-01-10 04:00:54.775807");
}
#endif

TEST_CASE("interval: three fields and the text the server prints") {
    struct Case {
        interval value;
        std::string text;
    };
    //  ::text of PostgreSQL 17 with IntervalStyle postgres for the fields of interval_send
    const std::vector<Case> cases{
        {{}, "00:00:00"},
        {{14, 3, 14706500000}, "1 year 2 mons 3 days 04:05:06.5"},
        {{-14, 0, 0}, "-1 years -2 mons"},
        {{1, 0, 0}, "1 mon"},
        {{-1, 0, 0}, "-1 mons"},
        {{0, 1, 0}, "1 day"},
        {{0, -1, 3600000000}, "-1 days +01:00:00"},
        {{0, 0, -91800000001}, "-25:30:00.000001"},
        {{0, 1, -1000000}, "1 day -00:00:01"},
        {{14, 0, 0}, "1 year 2 mons"},
        {{-14, 3, 0}, "-1 years -2 mons +3 days"},
        {{0, 0, 1}, "00:00:00.000001"},
        {{0, 0, 360000000000000}, "100000:00:00"},
        {{-1, -2, 1000000}, "-1 mons -2 days +00:00:01"},
        {interval::infinity(), "infinity"},
        {interval::minus_infinity(), "-infinity"},
    };
    for (const Case &value: cases) {
        INFO(value.text);
        REQUIRE(value.value.str() == value.text);
    }
    REQUIRE(interval::infinity().is_infinity());
    REQUIRE(interval::minus_infinity().is_minus_infinity());
    REQUIRE_FALSE(interval{1, 2, 3}.is_infinity());
    REQUIRE(interval{1, 2, 3} == interval{1, 2, 3});
    //  unlike on the server, a day is not 24 hours here
    REQUIRE(interval{0, 1, 0} != interval{0, 0, 86400000000});
}
