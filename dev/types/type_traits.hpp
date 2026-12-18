#pragma once

#include <cstddef>  //  std::size_t
#include <cstdint>  //  std::uint8_t, std::uint16_t, std::uint32_t, std::uint64_t
#include <cstring>  //  std::memcpy
#include <limits>  //  std::numeric_limits
#include <string>  //  std::string, std::to_string
#include <string_view>  //  std::string_view
#include <system_error>  //  std::system_error
#include <type_traits>  //  std::enable_if_t, std::is_integral, std::is_signed, std::is_unsigned, std::is_same

#include "../libpq_api.hpp"
#include "../errors/orm_error_code.hpp"
#include "big_endian.hpp"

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
}
