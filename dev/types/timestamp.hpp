#pragma once

#include <chrono>  //  std::chrono::microseconds, std::chrono::local_time (C++20), __cpp_lib_chrono
#include <cstdint>  //  std::int64_t
#include <limits>  //  std::numeric_limits
#include <string>  //  std::string
#include <system_error>  //  std::system_error

#include "../errors/orm_error_code.hpp"
#include "calendar.hpp"
#include "date.hpp"
#include "time.hpp"

namespace psql_orm {

    /**
     *  A value of PostgreSQL timestamp (without time zone): a local date and time of day, microseconds since
     *  2000-01-01 00:00:00 as the server keeps them, or `infinity` / `-infinity`. It is not a moment in time: that
     *  is timestamptz, a distinct type on purpose. Made from a finite date and a time of day (24:00:00 is midnight
     *  of the next day); a value outside of what the server keeps (4714-11-24 BC to 294276-12-31) throws
     *  std::system_error with orm_error_code::invalid_timestamp. str() gives the form the server prints with
     *  DateStyle ISO: `2026-12-19 10:11:12.345678`, `0044-03-15 12:00:00 BC`. The default value is
     *  1970-01-01 00:00:00.
     *
     *  With the C++20 calendar of the standard library (`__cpp_lib_chrono` 201907) a timestamp is also made from
     *  std::chrono::local_time<std::chrono::microseconds> and converts to it explicitly.
     */
    class timestamp {
    public:
        timestamp() = default;

        timestamp(const date &day, const time &timeOfDay) {
            const std::int64_t days = day.days_since_2000();
            const std::int64_t lastDay = internal::timestamp_end_microseconds / internal::microseconds_per_day;
            if (!day.is_finite() || days >= lastDay ||
                days * internal::microseconds_per_day < internal::timestamp_min_microseconds) {
                throw std::system_error(make_error_code(orm_error_code::invalid_timestamp),
                                        day.str() + " " + timeOfDay.str());
            }
            this->value = days * internal::microseconds_per_day + timeOfDay.since_midnight().count();
            if (this->value >= internal::timestamp_end_microseconds) {
                throw std::system_error(make_error_code(orm_error_code::invalid_timestamp),
                                        day.str() + " " + timeOfDay.str());
            }
        }

#if defined(__cpp_lib_chrono) && __cpp_lib_chrono >= 201907L
        timestamp(const std::chrono::local_time<std::chrono::microseconds> &value) {
            const std::int64_t sinceUnixEpoch = value.time_since_epoch().count();
            //  the epoch of the server is later: the sum only goes down
            if (sinceUnixEpoch < std::numeric_limits<std::int64_t>::min() - internal::unix_epoch_microseconds ||
                sinceUnixEpoch + internal::unix_epoch_microseconds < internal::timestamp_min_microseconds ||
                sinceUnixEpoch + internal::unix_epoch_microseconds >= internal::timestamp_end_microseconds) {
                throw std::system_error(make_error_code(orm_error_code::invalid_timestamp),
                                        std::to_string(sinceUnixEpoch) + " microseconds since 1970-01-01");
            }
            this->value = sinceUnixEpoch + internal::unix_epoch_microseconds;
        }

        explicit operator std::chrono::local_time<std::chrono::microseconds>() const {
            if (!this->is_finite() ||
                this->value > std::numeric_limits<std::int64_t>::max() + internal::unix_epoch_microseconds) {
                throw std::system_error(make_error_code(orm_error_code::invalid_timestamp),
                                        this->str() + " is not a local_time of microseconds");
            }
            return std::chrono::local_time<std::chrono::microseconds>(
                std::chrono::microseconds(this->value - internal::unix_epoch_microseconds));
        }
#endif

        static timestamp infinity() noexcept {
            return from_microseconds_since_2000(std::numeric_limits<std::int64_t>::max());
        }

        static timestamp minus_infinity() noexcept {
            return from_microseconds_since_2000(std::numeric_limits<std::int64_t>::min());
        }

        /**
         *  A timestamp as the server sends it: microseconds since 2000-01-01 00:00:00, the largest and the smallest
         *  value of int64 being `infinity` and `-infinity`.
         */
        static timestamp from_microseconds_since_2000(std::int64_t microseconds) noexcept {
            timestamp result;
            result.value = microseconds;
            return result;
        }

        std::int64_t microseconds_since_2000() const noexcept {
            return this->value;
        }

        bool is_infinity() const noexcept {
            return this->value == std::numeric_limits<std::int64_t>::max();
        }

        bool is_minus_infinity() const noexcept {
            return this->value == std::numeric_limits<std::int64_t>::min();
        }

        bool is_finite() const noexcept {
            return !this->is_infinity() && !this->is_minus_infinity();
        }

        /**
         *  The year, month and day of a finite timestamp, as of date; of an infinite one they are not meaningful.
         */
        int year() const noexcept {
            return this->date_part().year();
        }

        unsigned month() const noexcept {
            return this->date_part().month();
        }

        unsigned day() const noexcept {
            return this->date_part().day();
        }

        /**
         *  The time of day; midnight for `infinity` and `-infinity`.
         */
        time time_of_day() const {
            if (!this->is_finite()) {
                return time();
            }
            const std::int64_t days = internal::floor_divide(this->value, internal::microseconds_per_day);
            return time(std::chrono::microseconds(this->value - days * internal::microseconds_per_day));
        }

        std::string str() const {
            if (this->is_infinity()) {
                return "infinity";
            }
            if (this->is_minus_infinity()) {
                return "-infinity";
            }
            return internal::timestamp_text(this->value, "");
        }

        friend bool operator==(const timestamp &lhs, const timestamp &rhs) noexcept {
            return lhs.value == rhs.value;
        }

        friend bool operator!=(const timestamp &lhs, const timestamp &rhs) noexcept {
            return lhs.value != rhs.value;
        }

        friend bool operator<(const timestamp &lhs, const timestamp &rhs) noexcept {
            return lhs.value < rhs.value;
        }

        friend bool operator<=(const timestamp &lhs, const timestamp &rhs) noexcept {
            return lhs.value <= rhs.value;
        }

        friend bool operator>(const timestamp &lhs, const timestamp &rhs) noexcept {
            return lhs.value > rhs.value;
        }

        friend bool operator>=(const timestamp &lhs, const timestamp &rhs) noexcept {
            return lhs.value >= rhs.value;
        }

    private:
        date date_part() const noexcept {
            return date::from_days_since_2000(
                std::int32_t(internal::floor_divide(this->value, internal::microseconds_per_day)));
        }

        std::int64_t value = internal::unix_epoch_microseconds;
    };
}
