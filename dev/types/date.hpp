#pragma once

#include <chrono>  //  std::chrono::year_month_day, std::chrono::sys_days (C++20), __cpp_lib_chrono
#include <cstdint>  //  std::int32_t, std::int64_t
#include <limits>  //  std::numeric_limits
#include <string>  //  std::string, std::to_string
#include <system_error>  //  std::system_error

#include "../errors/orm_error_code.hpp"
#include "calendar.hpp"

namespace psql_orm {

    /**
     *  A value of PostgreSQL date: a day of the proleptic Gregorian calendar, as the server keeps it (days since
     *  2000-01-01), or `infinity` / `-infinity`. Made from the year, month and day; year 0 is 1 BC, -43 is 44 BC.
     *  A day that does not exist, or one outside of what the server keeps (4714-11-24 BC to 5874897-12-31), throws
     *  std::system_error with orm_error_code::invalid_date. str() gives the form the server prints with DateStyle
     *  ISO: `2026-12-19`, `0044-03-15 BC`, `infinity`. The default value is 1970-01-01.
     *
     *  With the C++20 calendar of the standard library (`__cpp_lib_chrono` 201907) a date is also made from
     *  std::chrono::year_month_day and std::chrono::sys_days and converts to them explicitly.
     */
    class date {
    public:
        date() = default;

        date(int year, unsigned month, unsigned day) {
            if (month < 1 || month > 12 || day < 1 || day > internal::days_in_month(year, month)) {
                throw invalid(year, month, day);
            }
            const std::int64_t days = internal::days_from_civil(year, month, day);
            if (days < internal::date_min_days || days > internal::date_max_days) {
                throw invalid(year, month, day);
            }
            this->days = std::int32_t(days);
        }

#if defined(__cpp_lib_chrono) && __cpp_lib_chrono >= 201907L
        date(const std::chrono::year_month_day &value) :
            date(int(value.year()), unsigned(value.month()), unsigned(value.day())) {}

        date(const std::chrono::sys_days &value) :
            date(std::chrono::year_month_day(value)) {}

        explicit operator std::chrono::year_month_day() const {
            this->throw_if_infinite();
            const int year = this->year();
            //  std::chrono::year keeps [-32767, 32767]; the server keeps 4714 BC (-4713) to 5874897, so only the end
            //  can be out of it
            if (year > int(std::chrono::year::max())) {
                throw std::system_error(make_error_code(orm_error_code::invalid_date),
                                        this->str() + " is out of the range of std::chrono::year");
            }
            return std::chrono::year_month_day(std::chrono::year(year),
                                               std::chrono::month(this->month()),
                                               std::chrono::day(this->day()));
        }

        explicit operator std::chrono::sys_days() const {
            this->throw_if_infinite();
            return std::chrono::sys_days(std::chrono::days(std::int64_t(this->days) - internal::unix_epoch_days));
        }
#endif

        static date infinity() noexcept {
            return date(std::numeric_limits<std::int32_t>::max());
        }

        static date minus_infinity() noexcept {
            return date(std::numeric_limits<std::int32_t>::min());
        }

        /**
         *  A date as the server sends it: days since 2000-01-01, the largest and the smallest value of int32 being
         *  `infinity` and `-infinity`.
         */
        static date from_days_since_2000(std::int32_t days) noexcept {
            return date(days);
        }

        std::int32_t days_since_2000() const noexcept {
            return this->days;
        }

        bool is_infinity() const noexcept {
            return this->days == std::numeric_limits<std::int32_t>::max();
        }

        bool is_minus_infinity() const noexcept {
            return this->days == std::numeric_limits<std::int32_t>::min();
        }

        bool is_finite() const noexcept {
            return !this->is_infinity() && !this->is_minus_infinity();
        }

        /**
         *  The year, month and day of a finite date; of an infinite one they are not meaningful.
         */
        int year() const noexcept {
            return int(internal::civil_from_days(this->days).year);
        }

        unsigned month() const noexcept {
            return internal::civil_from_days(this->days).month;
        }

        unsigned day() const noexcept {
            return internal::civil_from_days(this->days).day;
        }

        std::string str() const {
            if (this->is_infinity()) {
                return "infinity";
            }
            if (this->is_minus_infinity()) {
                return "-infinity";
            }
            std::string result;
            if (internal::append_date_text(this->days, result)) {
                result += " BC";
            }
            return result;
        }

        friend bool operator==(const date &lhs, const date &rhs) noexcept {
            return lhs.days == rhs.days;
        }

        friend bool operator!=(const date &lhs, const date &rhs) noexcept {
            return lhs.days != rhs.days;
        }

        friend bool operator<(const date &lhs, const date &rhs) noexcept {
            return lhs.days < rhs.days;
        }

        friend bool operator<=(const date &lhs, const date &rhs) noexcept {
            return lhs.days <= rhs.days;
        }

        friend bool operator>(const date &lhs, const date &rhs) noexcept {
            return lhs.days > rhs.days;
        }

        friend bool operator>=(const date &lhs, const date &rhs) noexcept {
            return lhs.days >= rhs.days;
        }

    private:
        explicit date(std::int32_t daysSince2000) noexcept : days(daysSince2000) {}

        static std::system_error invalid(std::int64_t year, unsigned month, unsigned day) {
            return std::system_error(make_error_code(orm_error_code::invalid_date),
                                     "year " + std::to_string(year) + ", month " + std::to_string(month) +
                                         ", day " + std::to_string(day));
        }

        void throw_if_infinite() const {
            if (!this->is_finite()) {
                throw std::system_error(make_error_code(orm_error_code::invalid_date),
                                        this->str() + " has no calendar date");
            }
        }

        std::int32_t days = internal::unix_epoch_days;
    };
}
