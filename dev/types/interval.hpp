#pragma once

#include <cstdint>  //  std::int32_t, std::int64_t, std::uint64_t
#include <limits>  //  std::numeric_limits
#include <string>  //  std::string, std::to_string
#include <string_view>  //  std::string_view

#include "calendar.hpp"

namespace psql_orm {
    namespace internal {
        inline std::uint64_t magnitude(std::int64_t value) {
            return value < 0 ? 0 - std::uint64_t(value) : std::uint64_t(value);
        }

        /**
         *  `-25:30:00.000001` for the time of an interval: hours without a limit, then minutes, seconds and the
         *  fraction of the absolute value.
         */
        inline void append_interval_time_text(std::int64_t microseconds, std::string &out) {
            const std::uint64_t value = magnitude(microseconds);
            const std::uint64_t perHour = std::uint64_t(microseconds_per_hour);
            const std::uint64_t perMinute = std::uint64_t(microseconds_per_minute);
            const std::uint64_t perSecond = std::uint64_t(microseconds_per_second);
            append_padded(value / perHour, 2, out);
            out += ":";
            append_padded(value % perHour / perMinute, 2, out);
            out += ":";
            append_padded(value % perMinute / perSecond, 2, out);
            append_fraction(value % perSecond, out);
        }

        /**
         *  `1 year`, `-2 mons`, `+3 days` as the server prints a field of an interval with IntervalStyle postgres:
         *  `+` before a positive field that follows a negative one, the plural for any value but 1.
         */
        inline void append_interval_field(std::int64_t value,
                                           std::string_view unit,
                                           bool &first,
                                           bool &afterNegative,
                                           std::string &out) {
            if (value == 0) {
                return;
            }
            if (!first) {
                out += " ";
            }
            if (afterNegative && value > 0) {
                out += "+";
            }
            out += std::to_string(value) + " " + std::string(unit) + (value != 1 ? "s" : "");
            afterNegative = value < 0;
            first = false;
        }
    }

    /**
     *  A value of PostgreSQL interval as the server keeps it: months, days and microseconds, each with its own
     *  sign, never converted into one another (a month is not 30 days and a day is not 24 hours across a change of
     *  daylight saving time). Two intervals are equal here when the three fields are, while the server compares
     *  them normalized (`'1 day' = '24:00:00'` is true there). `infinity` and `-infinity` (PostgreSQL 17) are all
     *  three fields at the largest and the smallest value. str() gives the form the server prints with
     *  IntervalStyle postgres: `1 year 2 mons 3 days 04:05:06.5`, `-1 days +01:00:00`, `00:00:00`.
     */
    struct interval {
        std::int32_t months = 0;
        std::int32_t days = 0;
        std::int64_t microseconds = 0;

        static interval infinity() noexcept {
            return {std::numeric_limits<std::int32_t>::max(),
                    std::numeric_limits<std::int32_t>::max(),
                    std::numeric_limits<std::int64_t>::max()};
        }

        static interval minus_infinity() noexcept {
            return {std::numeric_limits<std::int32_t>::min(),
                    std::numeric_limits<std::int32_t>::min(),
                    std::numeric_limits<std::int64_t>::min()};
        }

        bool is_infinity() const noexcept {
            return *this == infinity();
        }

        bool is_minus_infinity() const noexcept {
            return *this == minus_infinity();
        }

        std::string str() const {
            if (this->is_infinity()) {
                return "infinity";
            }
            if (this->is_minus_infinity()) {
                return "-infinity";
            }
            std::string result;
            bool first = true;
            bool afterNegative = false;
            internal::append_interval_field(this->months / 12, "year", first, afterNegative, result);
            internal::append_interval_field(this->months % 12, "mon", first, afterNegative, result);
            internal::append_interval_field(this->days, "day", first, afterNegative, result);
            if (first || this->microseconds != 0) {
                if (!first) {
                    result += " ";
                }
                if (this->microseconds < 0) {
                    result += "-";
                } else if (afterNegative) {
                    result += "+";
                }
                internal::append_interval_time_text(this->microseconds, result);
            }
            return result;
        }

        friend bool operator==(const interval &lhs, const interval &rhs) noexcept {
            return lhs.months == rhs.months && lhs.days == rhs.days && lhs.microseconds == rhs.microseconds;
        }

        friend bool operator!=(const interval &lhs, const interval &rhs) noexcept {
            return !(lhs == rhs);
        }
    };
}
