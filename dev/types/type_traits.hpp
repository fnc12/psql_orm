#pragma once

#include <chrono>  //  std::chrono::microseconds
#include <cstddef>  //  std::size_t
#include <cstdint>  //  std::uint8_t, std::uint16_t, std::uint32_t, std::uint64_t
#include <cstring>  //  std::memcpy
#include <limits>  //  std::numeric_limits
#include <string>  //  std::string, std::to_string
#include <string_view>  //  std::string_view
#include <system_error>  //  std::system_error
#include <type_traits>  //  std::enable_if_t, std::is_integral, std::is_signed, std::is_unsigned, std::is_same
#include <vector>  //  std::vector

#include "../libpq_api.hpp"
#include "../errors/orm_error_code.hpp"
#include "big_endian.hpp"
#include "numeric.hpp"
#include "uuid.hpp"
#include "calendar.hpp"
#include "date.hpp"
#include "time.hpp"
#include "timestamp.hpp"
#include "timestamptz.hpp"
#include "interval.hpp"

namespace psql_orm {
    namespace internal {
        template<class T>
        struct always_false : std::false_type {};

        /**
         *  A binary value of `sqlType` must have exactly `expected` bytes; anything else is not that type.
         */
        inline void check_binary_length(std::string_view data, std::size_t expected, std::string_view sqlType) {
            if (data.size() != expected) {
                throw std::system_error(make_error_code(orm_error_code::type_mismatch),
                                        std::string(sqlType) + ": " + std::to_string(data.size()) +
                                            " bytes received, " + std::to_string(expected) + " expected");
            }
        }

        template<class T, std::size_t Size>
        struct signed_integer_type_traits;

        template<class T>
        struct signed_integer_type_traits<T, 2> {
            static constexpr std::string_view sql_type_name = "smallint";
            static constexpr Oid oid = 21;
        };

        template<class T>
        struct signed_integer_type_traits<T, 4> {
            static constexpr std::string_view sql_type_name = "integer";
            static constexpr Oid oid = 23;
        };

        template<class T>
        struct signed_integer_type_traits<T, 8> {
            static constexpr std::string_view sql_type_name = "bigint";
            static constexpr Oid oid = 20;
        };

        template<std::size_t Size>
        struct unsigned_of_size;

        template<>
        struct unsigned_of_size<2> {
            using type = std::uint16_t;
        };

        template<>
        struct unsigned_of_size<4> {
            using type = std::uint32_t;
        };

        template<>
        struct unsigned_of_size<8> {
            using type = std::uint64_t;
        };

        /**
         *  `float` and `double` go as their IEEE 754 bits in network byte order, which is exact.
         */
        template<class T, class Bits>
        struct floating_point_type_traits {
            static_assert(std::numeric_limits<T>::is_iec559 && sizeof(T) == sizeof(Bits),
                          "PostgreSQL floating point types are IEEE 754");

            static std::string to_binary(T value) {
                Bits bits = 0;
                std::memcpy(&bits, &value, sizeof(bits));
                std::string out;
                append_big_endian(bits, out);
                return out;
            }
        };

        //  the sign word of the binary numeric (numeric_send)
        constexpr std::uint16_t numeric_positive = 0x0000;
        constexpr std::uint16_t numeric_negative = 0x4000;
        constexpr std::uint16_t numeric_nan = 0xC000;
        constexpr std::uint16_t numeric_infinity = 0xD000;
        constexpr std::uint16_t numeric_negative_infinity = 0xF000;

        inline void append_numeric_header(std::size_t digitCount,
                                          int weight,
                                          std::uint16_t sign,
                                          std::size_t scale,
                                          std::string &out) {
            append_big_endian(std::uint16_t(digitCount), out);
            append_big_endian(std::uint16_t(std::int16_t(weight)), out);
            append_big_endian(sign, out);
            append_big_endian(std::uint16_t(scale), out);
        }

        /**
         *  The binary numeric: the count of base-10000 digits, the weight of the first one (its power of 10000),
         *  the sign and the scale (digits after the point), then the digits without leading and trailing zero ones.
         *  The text is canonical (numeric), so it is never more than the server takes.
         */
        inline std::string numeric_to_binary(const std::string &text) {
            std::string out;
            if (text == "NaN" || text == "Infinity" || text == "-Infinity") {
                const std::uint16_t sign = text == "NaN"        ? numeric_nan
                                           : text == "Infinity" ? numeric_infinity
                                                                : numeric_negative_infinity;
                append_numeric_header(0, 0, sign, 0, out);
                return out;
            }
            const bool negative = text.front() == '-';
            const std::string_view value = std::string_view(text).substr(negative ? 1 : 0);
            const std::size_t point = value.find('.');
            std::string integerPart(value.substr(0, point));
            std::string fractionPart(point == std::string_view::npos ? std::string_view() : value.substr(point + 1));
            const std::size_t scale = fractionPart.size();
            integerPart.insert(0, (4 - integerPart.size() % 4) % 4, '0');
            fractionPart.append((4 - fractionPart.size() % 4) % 4, '0');
            const std::string digits = integerPart + fractionPart;
            std::vector<std::uint16_t> groups;
            for (std::size_t index = 0; index < digits.size(); index += 4) {
                std::uint16_t group = 0;
                for (std::size_t offset = index; offset < index + 4; ++offset) {
                    group = std::uint16_t(group * 10 + (digits[offset] - '0'));
                }
                groups.push_back(group);
            }
            int weight = int(integerPart.size() / 4) - 1;
            std::size_t first = 0;
            while (first < groups.size() && groups[first] == 0) {
                ++first;
                --weight;
            }
            std::size_t last = groups.size();
            while (last > first && groups[last - 1] == 0) {
                --last;
            }
            if (first == last) {
                append_numeric_header(0, 0, numeric_positive, scale, out);
                return out;
            }
            append_numeric_header(last - first, weight, negative ? numeric_negative : numeric_positive, scale, out);
            for (std::size_t index = first; index < last; ++index) {
                append_big_endian(groups[index], out);
            }
            return out;
        }

        inline std::string numeric_from_binary(std::string_view data) {
            const auto mismatch = [](std::string detail) {
                return std::system_error(make_error_code(orm_error_code::type_mismatch), "numeric: " + detail);
            };
            if (data.size() < 8) {
                throw mismatch(std::to_string(data.size()) + " bytes received, at least 8 expected");
            }
            const std::size_t digitCount = read_big_endian<std::uint16_t>(data.substr(0, 2));
            const int weight = std::int16_t(read_big_endian<std::uint16_t>(data.substr(2, 2)));
            const std::uint16_t sign = read_big_endian<std::uint16_t>(data.substr(4, 2));
            const std::size_t scale = read_big_endian<std::uint16_t>(data.substr(6, 2));
            if (data.size() != 8 + 2 * digitCount) {
                throw mismatch(std::to_string(data.size()) + " bytes received, " +
                               std::to_string(8 + 2 * digitCount) + " expected");
            }
            switch (sign) {
                case numeric_nan:
                    return "NaN";
                case numeric_infinity:
                    return "Infinity";
                case numeric_negative_infinity:
                    return "-Infinity";
                case numeric_positive:
                case numeric_negative:
                    break;
                default:
                    throw mismatch("sign " + std::to_string(sign) + " is not known");
            }
            std::vector<std::uint16_t> groups(digitCount);
            for (std::size_t index = 0; index < digitCount; ++index) {
                groups[index] = read_big_endian<std::uint16_t>(data.substr(8 + 2 * index, 2));
                if (groups[index] > 9999) {
                    throw mismatch("digit " + std::to_string(groups[index]) + " is not below 10000");
                }
            }
            //  the base-10000 digit of the power `power`, zero outside of those sent
            const auto group = [&groups, weight](int power) -> std::uint16_t {
                const int index = weight - power;
                return index >= 0 && std::size_t(index) < groups.size() ? groups[std::size_t(index)] : 0;
            };
            const auto fourDigits = [](std::uint16_t value) {
                std::string result = std::to_string(value);
                return std::string(4 - result.size(), '0') + result;
            };
            std::string integerPart;
            for (int power = weight; power >= 0; --power) {
                integerPart += fourDigits(group(power));
            }
            const std::size_t firstSignificant = integerPart.find_first_not_of('0');
            integerPart = firstSignificant == std::string::npos ? "0" : integerPart.substr(firstSignificant);
            std::string fractionPart;
            for (int power = -1; fractionPart.size() < scale; --power) {
                fractionPart += fourDigits(group(power));
            }
            fractionPart.resize(scale);
            const bool zero = integerPart == "0" && fractionPart.find_first_not_of('0') == std::string::npos;
            std::string result = sign == numeric_negative && !zero ? "-" : "";
            result += integerPart;
            if (!fractionPart.empty()) {
                result += "." + fractionPart;
            }
            return result;
        }

        /**
         *  The text of an interval for a constant of the schema: every field with its sign, `+1 mons -2 days
         *  +03:00:00`, which the server reads alike whatever IntervalStyle is (with sql_standard a leading sign
         *  applies to every field only when no other field has one).
         */
        inline std::string interval_literal(const interval &value) {
            if (value.is_infinity()) {
                return "infinity";
            }
            if (value.is_minus_infinity()) {
                return "-infinity";
            }
            const auto sign = [](std::int64_t field) {
                return std::string(field < 0 ? "-" : "+");
            };
            std::string result = sign(value.months) + std::to_string(magnitude(value.months)) + " mons " +
                                 sign(value.days) + std::to_string(magnitude(value.days)) + " days " +
                                 sign(value.microseconds);
            append_interval_time_text(value.microseconds, result);
            return result;
        }
    }

    /**
     *  How a C++ type travels to and from PostgreSQL, in the binary format (D8): the SQL type name, its OID,
     *  `to_binary` for parameters and `from_binary` for result values. Optionally `accepts(Oid)`, when the C++ type
     *  is also read from result columns of other types (std::string from varchar, char and name); without it only
     *  `oid` is accepted. A NULL is never passed to these functions: std::optional<T> handles it around them.
     *
     *  Specialize it for your own types.
     */
    template<class T, class SFINAE = void>
    struct type_traits {
        static_assert(internal::always_false<T>::value, "psql_orm has no PostgreSQL type for this C++ type: "
                                                        "specialize psql_orm::type_traits for it");
    };

    template<>
    struct type_traits<bool, void> {
        static constexpr std::string_view sql_type_name = "boolean";
        static constexpr Oid oid = 16;

        static std::string to_binary(bool value) {
            return std::string(1, value ? '\1' : '\0');
        }

        static bool from_binary(std::string_view data) {
            internal::check_binary_length(data, 1, sql_type_name);
            return data[0] != '\0';
        }
    };

    /**
     *  `int16_t`, `int32_t`, `int64_t`, and every other signed integer type of these sizes (`long` and `long long`
     *  alike), as smallint, integer and bigint.
     */
    template<class T>
    struct type_traits<T,
                       std::enable_if_t<std::is_integral<T>::value && std::is_signed<T>::value &&
                                        (sizeof(T) == 2 || sizeof(T) == 4 || sizeof(T) == 8)>>
        : internal::signed_integer_type_traits<T, sizeof(T)> {
        using unsigned_type = typename internal::unsigned_of_size<sizeof(T)>::type;

        static std::string to_binary(T value) {
            std::string out;
            internal::append_big_endian(unsigned_type(value), out);
            return out;
        }

        static T from_binary(std::string_view data) {
            internal::check_binary_length(data,
                                          sizeof(T),
                                          internal::signed_integer_type_traits<T, sizeof(T)>::sql_type_name);
            return T(internal::read_big_endian<unsigned_type>(data));
        }
    };

    /**
     *  PostgreSQL has no unsigned types, and an unsigned value silently becoming a wider signed type would hide an
     *  overflow on the way back (D8).
     */
    template<class T>
    struct type_traits<T, std::enable_if_t<std::is_unsigned<T>::value && !std::is_same<T, bool>::value>> {
        static_assert(internal::always_false<T>::value, "unsigned integers have no PostgreSQL type: use a signed "
                                                        "type or declare the column type with type(...)");
    };

    template<>
    struct type_traits<float, void> : internal::floating_point_type_traits<float, std::uint32_t> {
        static constexpr std::string_view sql_type_name = "real";
        static constexpr Oid oid = 700;

        static float from_binary(std::string_view data) {
            internal::check_binary_length(data, sizeof(float), sql_type_name);
            const auto bits = internal::read_big_endian<std::uint32_t>(data);
            float value = 0;
            std::memcpy(&value, &bits, sizeof(value));
            return value;
        }
    };

    template<>
    struct type_traits<double, void> : internal::floating_point_type_traits<double, std::uint64_t> {
        static constexpr std::string_view sql_type_name = "double precision";
        static constexpr Oid oid = 701;

        static double from_binary(std::string_view data) {
            internal::check_binary_length(data, sizeof(double), sql_type_name);
            const auto bits = internal::read_big_endian<std::uint64_t>(data);
            double value = 0;
            std::memcpy(&value, &bits, sizeof(value));
            return value;
        }
    };

    /**
     *  The binary form of text is its bytes in the client encoding. Read also from varchar, char (with the padding
     *  PostgreSQL keeps) and name.
     */
    template<>
    struct type_traits<std::string, void> {
        static constexpr std::string_view sql_type_name = "text";
        static constexpr Oid oid = 25;

        static bool accepts(Oid resultOid) {
            constexpr Oid nameOid = 19;
            constexpr Oid bpcharOid = 1042;
            constexpr Oid varcharOid = 1043;
            return resultOid == oid || resultOid == varcharOid || resultOid == bpcharOid || resultOid == nameOid;
        }

        static std::string to_binary(const std::string &value) {
            return value;
        }

        static std::string from_binary(std::string_view data) {
            return std::string(data);
        }
    };

    /**
     *  bytea: the bytes as they are. The literal for constants of the schema is the hex form, `'\x0aff'::bytea`.
     */
    template<>
    struct type_traits<std::vector<std::byte>, void> {
        static constexpr std::string_view sql_type_name = "bytea";
        static constexpr Oid oid = 17;

        static std::string to_binary(const std::vector<std::byte> &value) {
            std::string out(value.size(), '\0');
            if (!value.empty()) {
                std::memcpy(&out[0], value.data(), value.size());
            }
            return out;
        }

        static std::vector<std::byte> from_binary(std::string_view data) {
            std::vector<std::byte> value(data.size());
            if (!data.empty()) {
                std::memcpy(value.data(), data.data(), data.size());
            }
            return value;
        }

        static std::string to_literal(const std::vector<std::byte> &value) {
            constexpr std::string_view hex = "0123456789abcdef";
            std::string result = "\\x";
            for (const std::byte byte: value) {
                result.push_back(hex[std::to_integer<unsigned>(byte) >> 4]);
                result.push_back(hex[std::to_integer<unsigned>(byte) & 0x0F]);
            }
            return result;
        }
    };

    /**
     *  numeric in the binary form of the server, base-10000 digits, exact both ways (D8).
     */
    template<>
    struct type_traits<numeric, void> {
        static constexpr std::string_view sql_type_name = "numeric";
        static constexpr Oid oid = 1700;

        static std::string to_binary(const numeric &value) {
            return internal::numeric_to_binary(value.str());
        }

        static numeric from_binary(std::string_view data) {
            return numeric(internal::numeric_from_binary(data));
        }

        static std::string to_literal(const numeric &value) {
            return value.str();
        }
    };

    template<>
    struct type_traits<uuid, void> {
        static constexpr std::string_view sql_type_name = "uuid";
        static constexpr Oid oid = 2950;

        static std::string to_binary(const uuid &value) {
            std::string out(value.bytes().size(), '\0');
            std::memcpy(&out[0], value.bytes().data(), out.size());
            return out;
        }

        static uuid from_binary(std::string_view data) {
            internal::check_binary_length(data, 16, sql_type_name);
            uuid::bytes_type bytes{};
            std::memcpy(bytes.data(), data.data(), bytes.size());
            return uuid(bytes);
        }

        static std::string to_literal(const uuid &value) {
            return value.str();
        }
    };

    /**
     *  date: days since 2000-01-01 as int32 (D8); the literal is the ISO form, which the server reads alike whatever
     *  DateStyle is.
     */
    template<>
    struct type_traits<date, void> {
        static constexpr std::string_view sql_type_name = "date";
        static constexpr Oid oid = 1082;

        static std::string to_binary(const date &value) {
            std::string out;
            internal::append_big_endian(std::uint32_t(value.days_since_2000()), out);
            return out;
        }

        static date from_binary(std::string_view data) {
            internal::check_binary_length(data, 4, sql_type_name);
            return date::from_days_since_2000(std::int32_t(internal::read_big_endian<std::uint32_t>(data)));
        }

        static std::string to_literal(const date &value) {
            return value.str();
        }
    };

    /**
     *  time: microseconds since midnight as int64.
     */
    template<>
    struct type_traits<time, void> {
        static constexpr std::string_view sql_type_name = "time without time zone";
        static constexpr Oid oid = 1083;

        static std::string to_binary(const time &value) {
            std::string out;
            internal::append_big_endian(std::uint64_t(value.since_midnight().count()), out);
            return out;
        }

        static time from_binary(std::string_view data) {
            internal::check_binary_length(data, 8, sql_type_name);
            return time(std::chrono::microseconds(std::int64_t(internal::read_big_endian<std::uint64_t>(data))));
        }

        static std::string to_literal(const time &value) {
            return value.str();
        }
    };

    /**
     *  timestamp: microseconds since 2000-01-01 00:00:00 as int64.
     */
    template<>
    struct type_traits<timestamp, void> {
        static constexpr std::string_view sql_type_name = "timestamp without time zone";
        static constexpr Oid oid = 1114;

        static std::string to_binary(const timestamp &value) {
            std::string out;
            internal::append_big_endian(std::uint64_t(value.microseconds_since_2000()), out);
            return out;
        }

        static timestamp from_binary(std::string_view data) {
            internal::check_binary_length(data, 8, sql_type_name);
            return timestamp::from_microseconds_since_2000(
                std::int64_t(internal::read_big_endian<std::uint64_t>(data)));
        }

        static std::string to_literal(const timestamp &value) {
            return value.str();
        }
    };

    /**
     *  timestamptz: microseconds since 2000-01-01 00:00:00 UTC as int64. The literal names the offset, `+00`, so
     *  the server does not read it in its TimeZone.
     */
    template<>
    struct type_traits<timestamptz, void> {
        static constexpr std::string_view sql_type_name = "timestamp with time zone";
        static constexpr Oid oid = 1184;

        static std::string to_binary(const timestamptz &value) {
            std::string out;
            internal::append_big_endian(std::uint64_t(internal::timestamptz_to_server(value)), out);
            return out;
        }

        static timestamptz from_binary(std::string_view data) {
            internal::check_binary_length(data, 8, sql_type_name);
            return internal::timestamptz_from_server(std::int64_t(internal::read_big_endian<std::uint64_t>(data)));
        }

        static std::string to_literal(const timestamptz &value) {
            if (value == timestamptz::max()) {
                return "infinity";
            }
            if (value == timestamptz::min()) {
                return "-infinity";
            }
            return internal::timestamp_text(internal::timestamptz_to_server(value), "+00");
        }
    };

    /**
     *  interval: the microseconds as int64, then the days and the months as int32.
     */
    template<>
    struct type_traits<interval, void> {
        static constexpr std::string_view sql_type_name = "interval";
        static constexpr Oid oid = 1186;

        static std::string to_binary(const interval &value) {
            std::string out;
            internal::append_big_endian(std::uint64_t(value.microseconds), out);
            internal::append_big_endian(std::uint32_t(value.days), out);
            internal::append_big_endian(std::uint32_t(value.months), out);
            return out;
        }

        static interval from_binary(std::string_view data) {
            internal::check_binary_length(data, 16, sql_type_name);
            interval value;
            value.microseconds = std::int64_t(internal::read_big_endian<std::uint64_t>(data.substr(0, 8)));
            value.days = std::int32_t(internal::read_big_endian<std::uint32_t>(data.substr(8, 4)));
            value.months = std::int32_t(internal::read_big_endian<std::uint32_t>(data.substr(12, 4)));
            return value;
        }

        static std::string to_literal(const interval &value) {
            return internal::interval_literal(value);
        }
    };
}
