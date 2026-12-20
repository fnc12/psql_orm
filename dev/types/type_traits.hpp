#pragma once

#include <cstddef>  //  std::size_t
#include <cstdint>  //  std::uint8_t, std::uint16_t, std::uint32_t, std::uint64_t
#include <cmath>  //  std::isnan, std::isinf
#include <cstring>  //  std::memcpy
#include <limits>  //  std::numeric_limits
#include <optional>  //  std::optional, std::nullopt
#include <string>  //  std::string, std::to_string
#include <string_view>  //  std::string_view
#include <system_error>  //  std::system_error
#include <type_traits>  //  std::enable_if_t, std::is_integral, std::is_signed, std::is_unsigned, std::is_same,
                        //  std::is_enum, std::is_base_of, std::conjunction, std::void_t, std::false_type
#include <utility>  //  std::declval
#include <vector>  //  std::vector

#include "../libpq_api.hpp"
#include "../errors/orm_error_code.hpp"
#include "array_binary.hpp"
#include "big_endian.hpp"
#include "enum_declaration.hpp"
#include "floating_point_text.hpp"
#include "json.hpp"
#include "nullable.hpp"
#include "numeric.hpp"
#include "uuid.hpp"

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

        template<class Traits, class SFINAE = void>
        struct has_accepts : std::false_type {};

        template<class Traits>
        struct has_accepts<Traits, std::void_t<decltype(Traits::accepts(std::declval<Oid>()))>> : std::true_type {};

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
    }

    /**
     *  How a C++ type travels to and from PostgreSQL, in the binary format (D8). The one extension point of psql_orm
     *  for types: it does what type_printer, statement_binder and row_extractor do in sqlite_orm, since in PostgreSQL
     *  the three always change together. A specialization has
     *
     *  - `sql_type_name`: the type of columns (CREATE TABLE) and casts, as format_type prints it (`text`,
     *    `double precision`), a constexpr std::string_view;
     *  - `oid`: the OID of the type in pg_type, sent with every parameter and checked against every result column;
     *    0 for a type whose OID differs between databases (an extension type such as citext, an enum of make_enum):
     *    its OID is looked up by `sql_type_name` when the storage connects;
     *  - `static std::string to_binary(const T &)`: the binary form of a parameter, as the send function of the
     *    type makes it;
     *  - `static T from_binary(std::string_view)`: the value of a binary result, as the receive function of the type
     *    reads it; bytes that are not that form throw std::system_error with orm_error_code::type_mismatch;
     *  - optionally `static bool accepts(Oid)`, when T is also read from result columns of other types (std::string
     *    from varchar, char and name); without it only `oid` is accepted;
     *  - optionally `static std::string to_literal(const T &)`, the text form for constants of the schema
     *    (default_value, check), written as `'<text>'::<sql_type_name>` (D7); without it T is not a constant of the
     *    schema.
     *
     *  A NULL is never passed to these functions: std::optional<T> handles it around them. std::vector<T> of a type
     *  with traits is an array of it with nothing more to declare.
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
     *  json: the text as it is, in both directions. Constants of the schema are `'<text>'::json`.
     */
    template<>
    struct type_traits<json<std::string>, void> {
        static constexpr std::string_view sql_type_name = "json";
        static constexpr Oid oid = 114;

        static std::string to_binary(const json<std::string> &value) {
            return value.value();
        }

        static json<std::string> from_binary(std::string_view data) {
            return json<std::string>(std::string(data));
        }

        static std::string to_literal(const json<std::string> &value) {
            return value.value();
        }
    };

    /**
     *  jsonb: the version of the format, 1, then the text (jsonb_send). The server parses the text and sends back
     *  its own form of it.
     */
    template<>
    struct type_traits<jsonb<std::string>, void> {
        static constexpr std::string_view sql_type_name = "jsonb";
        static constexpr Oid oid = 3802;

        static std::string to_binary(const jsonb<std::string> &value) {
            return '\1' + value.value();
        }

        static jsonb<std::string> from_binary(std::string_view data) {
            if (data.empty() || data[0] != '\1') {
                throw std::system_error(make_error_code(orm_error_code::type_mismatch),
                                        data.empty() ? std::string("jsonb: 0 bytes received, at least 1 expected")
                                                     : "jsonb: version " +
                                                           std::to_string(static_cast<unsigned char>(data[0])) +
                                                           " received, 1 expected");
            }
            return jsonb<std::string>(std::string(data.substr(1)));
        }

        static std::string to_literal(const jsonb<std::string> &value) {
            return value.value();
        }
    };

    namespace internal {
        struct enum_type_traits_tag {};

        /**
         *  E is an enum whose traits are those of make_enum (not a specialization of the user's own).
         */
        template<class T>
        struct is_declared_enum
            : std::conjunction<std::is_enum<T>, std::is_base_of<enum_type_traits_tag, type_traits<T>>> {};
    }

    /**
     *  An enum declared with make_enum<E>(name, labels): the PostgreSQL enum type `name`, its value the label,
     *  in both directions (enum_send is the label as text). Its OID is looked up when the storage connects. A value
     *  without a label, or a label the declaration does not have, throws type_mismatch. Specialize
     *  type_traits<E> to store an enum differently, for example as an integer. std::byte, an enum too, is no enum
     *  of PostgreSQL.
     */
    template<class E>
    struct type_traits<E, std::enable_if_t<std::is_enum<E>::value && !std::is_same<E, std::byte>::value>>
        : internal::enum_type_traits_tag {
        static constexpr internal::enum_type_name<E> sql_type_name{};
        static constexpr Oid oid = 0;

        static std::string to_binary(E value) {
            return internal::enum_label(value);
        }

        static E from_binary(std::string_view data) {
            return internal::enum_value<E>(data);
        }

        static std::string to_literal(E value) {
            return internal::enum_label(value);
        }
    };

    namespace internal {
        /**
         *  A result value of type `oid` can be read as T: `oid` is the OID of T, or one its traits accept.
         */
        template<class T>
        bool accepts_oid(Oid oid) {
            using traits = type_traits<T>;
            if constexpr (has_accepts<traits>::value) {
                return traits::accepts(oid);
            } else {
                return oid == traits::oid;
            }
        }

        template<class T>
        struct is_std_vector : std::false_type {};

        template<class T, class A>
        struct is_std_vector<std::vector<T, A>> : std::true_type {};

        /**
         *  The name of the array type of T: `integer[]` made at compile time, `"role"[]` from the declaration of an
         *  enum.
         */
        template<class T, class SFINAE = void>
        struct array_type_name_of {
            static constexpr std::string_view value = array_type_name<type_traits<T>>::value;
        };

        template<class E>
        struct array_type_name_of<E, std::enable_if_t<is_declared_enum<E>::value>> {
            static constexpr enum_array_type_name<E> value{};
        };

        template<class T, class SFINAE = void>
        struct has_type_literal : std::false_type {};

        template<class T>
        struct has_type_literal<T, std::void_t<decltype(type_traits<T>::to_literal(std::declval<const T &>()))>>
            : std::true_type {};

        /**
         *  T has a text form for an element of an array constant: bool, integers, floating point, text, and every
         *  type with to_literal.
         */
        template<class T>
        struct has_array_text_form
            : std::integral_constant<bool,
                                     std::is_same<T, bool>::value || std::is_integral<T>::value ||
                                         std::is_floating_point<T>::value || std::is_same<T, std::string>::value ||
                                         has_type_literal<T>::value> {};

        template<class T>
        std::string array_element_text(const T &value) {
            if constexpr (std::is_same<T, bool>::value) {
                return value ? "t" : "f";
            } else if constexpr (std::is_integral<T>::value) {
                return std::to_string(value);
            } else if constexpr (std::is_floating_point<T>::value) {
                if (std::isnan(value)) {
                    return "NaN";
                }
                if (std::isinf(value)) {
                    return value > 0 ? "Infinity" : "-Infinity";
                }
                return round_trip_digits(value);
            } else if constexpr (std::is_same<T, std::string>::value) {
                return value;
            } else {
                return type_traits<T>::to_literal(value);
            }
        }
    }

    /**
     *  std::vector<T> is the one-dimensional array of T, `T[]`, for every T with traits but std::byte
     *  (std::vector<std::byte> is bytea); std::vector<std::optional<T>> has NULL elements. A result array of more
     *  than one dimension throws type_mismatch, its lower bound is not kept. Constants of the schema are
     *  `'{"1","2"}'::integer[]`.
     */
    template<class T>
    struct type_traits<std::vector<T>, std::enable_if_t<!std::is_same<T, std::byte>::value>> {
        using element_nullable = internal::nullable_traits<T>;
        using element_type = typename element_nullable::value_type;
        using element_traits = type_traits<element_type>;

        static_assert(!internal::is_std_vector<element_type>::value || std::is_same<element_type,
                                                                                     std::vector<std::byte>>::value,
                      "arrays of arrays are not supported: a std::vector of std::vector is no PostgreSQL type");

        static constexpr auto sql_type_name = internal::array_type_name_of<element_type>::value;
        static constexpr Oid oid = internal::array_oid_of(element_traits::oid);

        /**
         *  The arrays of the types the element is read from: text[] also from varchar[], char[] and name[].
         */
        static bool accepts(Oid resultOid) {
            const Oid elementOid = internal::element_oid_of(resultOid);
            return elementOid != 0 && internal::accepts_oid<element_type>(elementOid);
        }

        static std::string to_binary(const std::vector<T> &value) {
            std::vector<std::optional<std::string>> elements;
            elements.reserve(value.size());
            for (const auto &element: value) {
                //  a reference to a bool, as std::vector<bool> has only proxies
                const T &field = element;
                if (const auto *nonNull = element_nullable::value(field)) {
                    elements.emplace_back(element_traits::to_binary(*nonNull));
                } else {
                    elements.emplace_back(std::nullopt);
                }
            }
            return internal::array_to_binary(elements, element_traits::oid);
        }

        static std::vector<T> from_binary(std::string_view data) {
            const internal::array_view array = internal::array_from_binary(data, sql_type_name);
            if constexpr (element_traits::oid != 0) {
                if (!internal::accepts_oid<element_type>(array.element_oid)) {
                    throw std::system_error(make_error_code(orm_error_code::type_mismatch),
                                            std::string(std::string_view(sql_type_name)) + ": element type OID " +
                                                std::to_string(array.element_oid) + " received, " +
                                                std::to_string(element_traits::oid) + " expected");
                }
            }
            std::vector<T> value;
            value.reserve(array.elements.size());
            for (const std::optional<std::string_view> &element: array.elements) {
                if (element) {
                    value.push_back(element_nullable::make(element_traits::from_binary(*element)));
                } else if constexpr (element_nullable::is_nullable) {
                    value.push_back(element_nullable::make_null());
                } else {
                    throw std::system_error(make_error_code(orm_error_code::type_mismatch),
                                            std::string(std::string_view(sql_type_name)) +
                                                ": NULL element received, the C++ element type is not nullable "
                                                "(use std::optional)");
                }
            }
            return value;
        }

        template<class U = element_type, std::enable_if_t<internal::has_array_text_form<U>::value, int> = 0>
        static std::string to_literal(const std::vector<T> &value) {
            std::string result = "{";
            for (const auto &element: value) {
                const T &field = element;
                if (result.size() > 1) {
                    result += ",";
                }
                const auto *nonNull = element_nullable::value(field);
                result += internal::array_text_element(
                    nonNull ? std::optional<std::string>(internal::array_element_text(*nonNull)) : std::nullopt);
            }
            return result + "}";
        }
    };
}
