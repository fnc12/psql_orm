#pragma once

#include <cstddef>  //  std::size_t
#include <cstdint>  //  std::int32_t, std::int64_t, std::uint64_t
#include <string>  //  std::string, std::to_string
#include <string_view>  //  std::string_view

namespace psql_orm {
    namespace internal {
        //  PostgreSQL keeps dates as days and timestamps as microseconds since 2000-01-01 (POSTGRES_EPOCH_JDATE)
        constexpr std::int64_t microseconds_per_second = 1000000;
        constexpr std::int64_t microseconds_per_minute = 60 * microseconds_per_second;
        constexpr std::int64_t microseconds_per_hour = 60 * microseconds_per_minute;
        constexpr std::int64_t microseconds_per_day = 24 * microseconds_per_hour;

        //  1970-01-01, the epoch of std::chrono::system_clock, in days and in microseconds since 2000-01-01
        constexpr std::int32_t unix_epoch_days = -10957;
        constexpr std::int64_t unix_epoch_microseconds = unix_epoch_days * microseconds_per_day;

        //  the range of date and timestamp on the server: 4714-11-24 BC (Julian day 0) to 5874897-12-31 and to
        //  294276-12-31 23:59:59.999999
        constexpr std::int32_t date_min_days = -2451545;
        constexpr std::int32_t date_max_days = 2145031948;
        constexpr std::int64_t timestamp_min_microseconds = -211813488000000000;
        constexpr std::int64_t timestamp_end_microseconds = 9223371331200000000;

        /**
         *  Division rounded down, not to zero: the day of a negative count of microseconds is the one before.
         */
        constexpr std::int64_t floor_divide(std::int64_t value, std::int64_t divisor) {
            return value / divisor - (value % divisor < 0 ? 1 : 0);
        }

        constexpr bool is_leap_year(std::int64_t year) {
            return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
        }

        constexpr unsigned days_in_month(std::int64_t year, unsigned month) {
            if (month == 2) {
                return is_leap_year(year) ? 29 : 28;
            }
            return month == 4 || month == 6 || month == 9 || month == 11 ? 30 : 31;
        }

        /**
         *  Days since 2000-01-01 of a date of the proleptic Gregorian calendar, the calendar of the server; year 0 is
         *  1 BC. The algorithm is days_from_civil of Howard Hinnant.
         */
        constexpr std::int64_t days_from_civil(std::int64_t year, unsigned month, unsigned day) {
            const std::int64_t shiftedYear = month <= 2 ? year - 1 : year;
            const std::int64_t era = (shiftedYear >= 0 ? shiftedYear : shiftedYear - 399) / 400;
            const std::int64_t yearOfEra = shiftedYear - era * 400;
            const std::int64_t dayOfYear = (153 * (month > 2 ? month - 3 : month + 9) + 2) / 5 + day - 1;
            const std::int64_t dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
            return era * 146097 + dayOfEra - 719468 + unix_epoch_days;
        }

        struct civil_date {
            std::int64_t year = 2000;
            unsigned month = 1;
            unsigned day = 1;
        };

        /**
         *  The date of a count of days since 2000-01-01, civil_from_days of Howard Hinnant.
         */
        constexpr civil_date civil_from_days(std::int64_t days) {
            const std::int64_t shifted = days - unix_epoch_days + 719468;
            const std::int64_t era = (shifted >= 0 ? shifted : shifted - 146096) / 146097;
            const std::int64_t dayOfEra = shifted - era * 146097;
            const std::int64_t yearOfEra = (dayOfEra - dayOfEra / 1460 + dayOfEra / 36524 - dayOfEra / 146096) / 365;
            const std::int64_t dayOfYear = dayOfEra - (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100);
            const std::int64_t shiftedMonth = (5 * dayOfYear + 2) / 153;
            const unsigned day = unsigned(dayOfYear - (153 * shiftedMonth + 2) / 5 + 1);
            const unsigned month = unsigned(shiftedMonth < 10 ? shiftedMonth + 3 : shiftedMonth - 9);
            return {yearOfEra + era * 400 + (month <= 2 ? 1 : 0), month, day};
        }

        inline void append_padded(std::uint64_t value, std::size_t width, std::string &out) {
            const std::string digits = std::to_string(value);
            if (digits.size() < width) {
                out.append(width - digits.size(), '0');
            }
            out += digits;
        }

        /**
         *  `.123` for the microseconds of a second as the server prints them: without trailing zeros, nothing for 0.
         */
        inline void append_fraction(std::uint64_t microseconds, std::string &out) {
            if (microseconds == 0) {
                return;
            }
            std::string digits;
            append_padded(microseconds, 6, digits);
            digits.erase(digits.find_last_not_of('0') + 1);
            out += "." + digits;
        }

        /**
         *  `2026-12-19` as the server prints a date with DateStyle ISO; returns whether it is BC, which the server
         *  writes after the whole value (`0044-03-15 BC`, `0044-03-15 12:00:00 BC`). There is no year 0: year 0 is
         *  1 BC.
         */
        inline bool append_date_text(std::int64_t days, std::string &out) {
            const civil_date date = civil_from_days(days);
            const bool beforeChrist = date.year <= 0;
            append_padded(std::uint64_t(beforeChrist ? 1 - date.year : date.year), 4, out);
            out += "-";
            append_padded(date.month, 2, out);
            out += "-";
            append_padded(date.day, 2, out);
            return beforeChrist;
        }

        /**
         *  `12:34:56.5` for microseconds since midnight, up to 24:00:00.
         */
        inline void append_time_text(std::int64_t microseconds, std::string &out) {
            append_padded(std::uint64_t(microseconds / microseconds_per_hour), 2, out);
            out += ":";
            append_padded(std::uint64_t(microseconds % microseconds_per_hour / microseconds_per_minute), 2, out);
            out += ":";
            append_padded(std::uint64_t(microseconds % microseconds_per_minute / microseconds_per_second), 2, out);
            append_fraction(std::uint64_t(microseconds % microseconds_per_second), out);
        }

        /**
         *  `2026-12-19 10:11:12.345678` for microseconds since 2000-01-01, then `suffix` (a time zone), then ` BC`.
         */
        inline std::string timestamp_text(std::int64_t microseconds, std::string_view suffix) {
            const std::int64_t days = floor_divide(microseconds, microseconds_per_day);
            std::string result;
            const bool beforeChrist = append_date_text(days, result);
            result += " ";
            append_time_text(microseconds - days * microseconds_per_day, result);
            result += suffix;
            if (beforeChrist) {
                result += " BC";
            }
            return result;
        }
    }
}
