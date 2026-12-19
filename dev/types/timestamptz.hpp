#pragma once

#include <chrono>  //  std::chrono::time_point, std::chrono::system_clock, std::chrono::microseconds
#include <cstdint>  //  std::int64_t
#include <limits>  //  std::numeric_limits
#include <string>  //  std::string, std::to_string
#include <system_error>  //  std::system_error

#include "../errors/orm_error_code.hpp"
#include "calendar.hpp"

namespace psql_orm {

    /**
     *  A value of PostgreSQL timestamptz (timestamp with time zone): a moment in time, which the server keeps in
     *  UTC whatever its TimeZone. It is std::chrono::sys_time<std::chrono::microseconds> of C++20, spelled so that
     *  C++17 has it too: a time_point of system_clock, whose epoch is 1970-01-01 00:00:00 UTC. `infinity` and
     *  `-infinity` of the server are its max() and min().
     */
    using timestamptz = std::chrono::time_point<std::chrono::system_clock, std::chrono::microseconds>;

    namespace internal {

        /**
         *  Microseconds since 2000-01-01 00:00:00 UTC, as the server keeps a timestamptz. A value outside of what
         *  the server keeps (4714-11-24 BC to 294276-12-31) throws orm_error_code::invalid_timestamp.
         */
        inline std::int64_t timestamptz_to_server(const timestamptz &value) {
            if (value == timestamptz::max()) {
                return std::numeric_limits<std::int64_t>::max();
            }
            if (value == timestamptz::min()) {
                return std::numeric_limits<std::int64_t>::min();
            }
            const std::int64_t sinceUnixEpoch = value.time_since_epoch().count();
            //  the epoch of the server is later: the difference only goes down
            if (sinceUnixEpoch < std::numeric_limits<std::int64_t>::min() - unix_epoch_microseconds ||
                sinceUnixEpoch + unix_epoch_microseconds < timestamp_min_microseconds ||
                sinceUnixEpoch + unix_epoch_microseconds >= timestamp_end_microseconds) {
                throw std::system_error(make_error_code(orm_error_code::invalid_timestamp),
                                        std::to_string(sinceUnixEpoch) + " microseconds since 1970-01-01 UTC");
            }
            return sinceUnixEpoch + unix_epoch_microseconds;
        }

        /**
         *  The last 29 years the server keeps (after 294247-01-10 04:00:54.775807 UTC) do not fit the microseconds
         *  since 1970 in int64; they throw orm_error_code::invalid_timestamp.
         */
        inline timestamptz timestamptz_from_server(std::int64_t microseconds) {
            if (microseconds == std::numeric_limits<std::int64_t>::max()) {
                return timestamptz::max();
            }
            if (microseconds == std::numeric_limits<std::int64_t>::min()) {
                return timestamptz::min();
            }
            if (microseconds > std::numeric_limits<std::int64_t>::max() + unix_epoch_microseconds) {
                throw std::system_error(make_error_code(orm_error_code::invalid_timestamp),
                                        timestamp_text(microseconds, "+00") + " does not fit timestamptz");
            }
            return timestamptz(std::chrono::microseconds(microseconds - unix_epoch_microseconds));
        }
    }
}
