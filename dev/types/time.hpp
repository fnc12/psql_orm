#pragma once

#include <chrono>  //  std::chrono::microseconds
#include <cstdint>  //  std::int64_t
#include <string>  //  std::string, std::to_string
#include <system_error>  //  std::system_error

#include "../errors/orm_error_code.hpp"
#include "calendar.hpp"

namespace psql_orm {

    /**
     *  A value of PostgreSQL time (without time zone): microseconds since midnight, from 00:00:00 to 24:00:00
     *  inclusive, as the server keeps it. Made from the microseconds (any std::chrono duration that converts to
     *  them) or from the hour, minute, second and microsecond; a value outside of the day throws std::system_error
     *  with orm_error_code::invalid_time. str() gives the form the server prints: `12:34:56.5`. The default value is
     *  midnight.
     *
     *  Under `using namespace psql_orm` the name clashes with `::time` of <ctime>: write `psql_orm::time`.
     */
    class time {
    public:
        time() = default;

        explicit time(std::chrono::microseconds sinceMidnight) : value(sinceMidnight.count()) {
            if (this->value < 0 || this->value > internal::microseconds_per_day) {
                throw std::system_error(make_error_code(orm_error_code::invalid_time),
                                        std::to_string(this->value) + " microseconds since midnight");
            }
        }

        /**
         *  `hour` from 0 to 23, `minute` and `second` from 0 to 59, `microsecond` from 0 to 999999; or 24:00:00.
         */
        time(int hour, int minute, int second, int microsecond = 0) {
            const bool endOfDay = hour == 24 && minute == 0 && second == 0 && microsecond == 0;
            if (!endOfDay && (hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 59 ||
                              microsecond < 0 || microsecond > 999999)) {
                throw std::system_error(make_error_code(orm_error_code::invalid_time),
                                        "hour " + std::to_string(hour) + ", minute " + std::to_string(minute) +
                                            ", second " + std::to_string(second) + ", microsecond " +
                                            std::to_string(microsecond));
            }
            this->value = hour * internal::microseconds_per_hour + minute * internal::microseconds_per_minute +
                          second * internal::microseconds_per_second + microsecond;
        }

        std::chrono::microseconds since_midnight() const noexcept {
            return std::chrono::microseconds(this->value);
        }

        int hour() const noexcept {
            return int(this->value / internal::microseconds_per_hour);
        }

        int minute() const noexcept {
            return int(this->value % internal::microseconds_per_hour / internal::microseconds_per_minute);
        }

        int second() const noexcept {
            return int(this->value % internal::microseconds_per_minute / internal::microseconds_per_second);
        }

        int microsecond() const noexcept {
            return int(this->value % internal::microseconds_per_second);
        }

        std::string str() const {
            std::string result;
            internal::append_time_text(this->value, result);
            return result;
        }

        friend bool operator==(const time &lhs, const time &rhs) noexcept {
            return lhs.value == rhs.value;
        }

        friend bool operator!=(const time &lhs, const time &rhs) noexcept {
            return lhs.value != rhs.value;
        }

        friend bool operator<(const time &lhs, const time &rhs) noexcept {
            return lhs.value < rhs.value;
        }

        friend bool operator<=(const time &lhs, const time &rhs) noexcept {
            return lhs.value <= rhs.value;
        }

        friend bool operator>(const time &lhs, const time &rhs) noexcept {
            return lhs.value > rhs.value;
        }

        friend bool operator>=(const time &lhs, const time &rhs) noexcept {
            return lhs.value >= rhs.value;
        }

    private:
        std::int64_t value = 0;
    };
}
