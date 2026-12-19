#pragma once

#include <array>  //  std::array
#include <cstddef>  //  std::size_t
#include <cstdint>  //  std::int32_t, std::uint32_t
#include <optional>  //  std::optional, std::nullopt
#include <string>  //  std::string, std::to_string
#include <string_view>  //  std::string_view
#include <system_error>  //  std::system_error
#include <utility>  //  std::index_sequence, std::make_index_sequence
#include <vector>  //  std::vector

#include "../libpq_api.hpp"
#include "../errors/orm_error_code.hpp"
#include "big_endian.hpp"

namespace psql_orm {
    namespace internal {

        struct array_type_oids {
            Oid element;
            Oid array;
        };

        /**
         *  `typarray` of pg_type for the built-in element types; an array of any other type is resolved by name when
         *  the storage connects, as the type itself is.
         */
        constexpr array_type_oids built_in_array_types[] = {
            {16, 1000},  //  boolean
            {17, 1001},  //  bytea
            {19, 1003},  //  name
            {20, 1016},  //  bigint
            {21, 1005},  //  smallint
            {23, 1007},  //  integer
            {25, 1009},  //  text
            {114, 199},  //  json
            {700, 1021},  //  real
            {701, 1022},  //  double precision
            {1042, 1014},  //  character
            {1043, 1015},  //  character varying
            {1082, 1182},  //  date
            {1083, 1183},  //  time without time zone
            {1114, 1115},  //  timestamp without time zone
            {1184, 1185},  //  timestamp with time zone
            {1186, 1187},  //  interval
            {1700, 1231},  //  numeric
            {2950, 2951},  //  uuid
            {3802, 3807},  //  jsonb
        };

        /**
         *  The array type of a built-in element type, 0 for any other.
         */
        constexpr Oid array_oid_of(Oid elementOid) {
            for (const array_type_oids &types: built_in_array_types) {
                if (types.element == elementOid) {
                    return types.array;
                }
            }
            return 0;
        }

        /**
         *  The element type of a built-in array type, 0 for any other.
         */
        constexpr Oid element_oid_of(Oid arrayOid) {
            for (const array_type_oids &types: built_in_array_types) {
                if (types.array == arrayOid) {
                    return types.element;
                }
            }
            return 0;
        }

        template<std::size_t ...Is>
        constexpr std::array<char, sizeof...(Is) + 2> with_brackets(std::string_view name, std::index_sequence<Is...>) {
            return {{name[Is]..., '[', ']'}};
        }

        /**
         *  `name[]`, the name of the array type as format_type prints it, made at compile time from the
         *  `sql_type_name` of the traits of the element type.
         */
        template<class Traits>
        struct array_type_name {
            static constexpr std::string_view element = Traits::sql_type_name;
            static constexpr std::array<char, element.size() + 2> chars =
                with_brackets(element, std::make_index_sequence<element.size()>{});
            static constexpr std::string_view value{chars.data(), chars.size()};
        };

        /**
         *  The byte offset of the element type in the binary form of an array: after the number of dimensions and
         *  the flags.
         */
        constexpr std::size_t array_element_oid_offset = 8;

        /**
         *  The binary form of a one-dimensional array (array_send): the number of dimensions (0 for an empty
         *  array, which has no dimension), the flag of NULL elements, the element type, then the length and the
         *  lower bound (1) of the dimension, and every element as its length and its bytes, -1 and no bytes for a
         *  NULL. `elements` are the binary forms of the elements, std::nullopt for NULL.
         */
        inline std::string array_to_binary(const std::vector<std::optional<std::string>> &elements, Oid elementOid) {
            bool hasNull = false;
            for (const std::optional<std::string> &element: elements) {
                hasNull = hasNull || !element;
            }
            std::string out;
            append_big_endian(std::uint32_t(elements.empty() ? 0 : 1), out);
            append_big_endian(std::uint32_t(hasNull ? 1 : 0), out);
            append_big_endian(std::uint32_t(elementOid), out);
            if (elements.empty()) {
                return out;
            }
            append_big_endian(std::uint32_t(elements.size()), out);
            append_big_endian(std::uint32_t(1), out);
            for (const std::optional<std::string> &element: elements) {
                if (element) {
                    append_big_endian(std::uint32_t(element->size()), out);
                    out += *element;
                } else {
                    append_big_endian(std::uint32_t(std::int32_t(-1)), out);
                }
            }
            return out;
        }

        /**
         *  An array as array_send gives it: its element type and its elements, std::nullopt for NULL, as views
         *  into `data`. An array of more than one dimension and anything that is not the binary form of an array
         *  throw type_mismatch; the lower bound is not kept.
         */
        struct array_view {
            Oid element_oid = 0;
            std::vector<std::optional<std::string_view>> elements;
        };

        inline array_view array_from_binary(std::string_view data, std::string_view sqlType) {
            const auto mismatch = [sqlType](std::string detail) {
                return std::system_error(make_error_code(orm_error_code::type_mismatch),
                                         std::string(sqlType) + ": " + detail);
            };
            const auto readInt = [&data, &mismatch](std::size_t offset) {
                if (offset + 4 > data.size()) {
                    throw mismatch(std::to_string(data.size()) + " bytes received, more expected");
                }
                return std::int32_t(read_big_endian<std::uint32_t>(data.substr(offset, 4)));
            };
            array_view result;
            const std::int32_t dimensions = readInt(0);
            const std::int32_t flags = readInt(4);
            result.element_oid = Oid(std::uint32_t(readInt(array_element_oid_offset)));
            if (flags != 0 && flags != 1) {
                throw mismatch("flags " + std::to_string(flags) + " are not known");
            }
            if (dimensions == 0) {
                if (data.size() != 12) {
                    throw mismatch(std::to_string(data.size()) + " bytes received, 12 expected");
                }
                return result;
            }
            if (dimensions != 1) {
                throw mismatch(std::to_string(dimensions) + " dimensions received, one expected");
            }
            const std::int32_t length = readInt(12);
            readInt(16);  //  the lower bound
            if (length < 0) {
                throw mismatch("length " + std::to_string(length) + " received");
            }
            std::size_t offset = 20;
            result.elements.reserve(std::size_t(length));
            for (std::int32_t index = 0; index < length; ++index) {
                const std::int32_t size = readInt(offset);
                offset += 4;
                if (size == -1) {
                    result.elements.emplace_back(std::nullopt);
                    continue;
                }
                if (size < 0 || offset + std::size_t(size) > data.size()) {
                    throw mismatch("element " + std::to_string(index + 1) + " of " + std::to_string(size) +
                                   " bytes does not fit in " + std::to_string(data.size()) + " bytes");
                }
                result.elements.emplace_back(data.substr(offset, std::size_t(size)));
                offset += std::size_t(size);
            }
            if (offset != data.size()) {
                throw mismatch(std::to_string(data.size()) + " bytes received, " + std::to_string(offset) +
                               " expected");
            }
            return result;
        }

        /**
         *  An element in the text form of an array (array_in), always in double quotes, `"` and `\` escaped with a
         *  backslash; NULL unquoted.
         */
        inline std::string array_text_element(const std::optional<std::string> &text) {
            if (!text) {
                return "NULL";
            }
            std::string result = "\"";
            for (const char character: *text) {
                if (character == '"' || character == '\\') {
                    result.push_back('\\');
                }
                result.push_back(character);
            }
            result.push_back('"');
            return result;
        }
    }
}
