#pragma once

#include <charconv>  //  std::to_chars, __cpp_lib_to_chars
#include <cmath>  //  std::isnan, std::isinf, std::signbit
#include <cstddef>  //  std::nullptr_t
#include <iomanip>  //  std::setprecision
#include <limits>  //  std::numeric_limits
#include <locale>  //  std::locale
#include <optional>  //  std::optional, std::nullopt_t
#include <sstream>  //  std::ostringstream
#include <string>  //  std::string, std::to_string
#include <string_view>  //  std::string_view
#include <system_error>  //  std::system_error
#include <type_traits>  //  std::is_integral, std::is_floating_point, std::is_same, std::is_convertible,
                        //  std::is_signed, std::void_t

#include "../errors/orm_error_code.hpp"
#include "../types/nullable.hpp"
#include "../types/type_traits.hpp"

namespace psql_orm {
    namespace internal {

        template<class T, class SFINAE = void>
        struct has_to_literal : std::false_type {};

        template<class T>
        struct has_to_literal<T, std::void_t<decltype(type_traits<T>::to_literal(std::declval<const T &>()))>>
            : std::true_type {};

        template<class T>
        struct is_character : std::false_type {};

        template<>
        struct is_character<char> : std::true_type {};

        template<>
        struct is_character<signed char> : std::true_type {};

        template<>
        struct is_character<unsigned char> : std::true_type {};

        template<>
        struct is_character<wchar_t> : std::true_type {};

        template<>
        struct is_character<char16_t> : std::true_type {};

        template<>
        struct is_character<char32_t> : std::true_type {};

        /**
         *  `'text'` with every `'` doubled: the standard SQL string literal. Backslashes are ordinary characters, as
         *  standard_conforming_strings is on (D7); the `E'...'` form is never produced. PostgreSQL cannot store a NUL
         *  character, so a text with one throws orm_error_code::nul_in_string_literal.
         */
        inline std::string string_literal(std::string_view text) {
            std::string result;
            result.reserve(text.size() + 2);
            result.push_back('\'');
            for (const char character : text) {
                if (character == '\0') {
                    throw std::system_error(make_error_code(orm_error_code::nul_in_string_literal));
                }
                if (character == '\'') {
                    result.push_back('\'');
                }
                result.push_back(character);
            }
            result.push_back('\'');
            return result;
        }

        /**
         *  A negative number in parentheses, `(-1)`, so that it never merges with a preceding operator.
         */
        inline std::string signed_literal(std::string digits, bool negative) {
            return negative ? "(" + digits + ")" : digits;
        }

        /**
         *  A round-trip form: the shortest one through std::to_chars where the standard library has it for floating
         *  point, otherwise max_digits10 significant digits (17 for double, 9 for float) in the classic locale. A
         *  number without a point or an exponent gets `.0`, so that the server reads it as numeric and not as an
         *  integer (`100.0 / 3` must not become the integer division `100 / 3`). NaN and the infinities have no
         *  numeric form and are written as typed strings.
         */
        template<class F>
        std::string floating_point_literal(F value) {
            const std::string_view sqlType = type_traits<F>::sql_type_name;
            if (std::isnan(value)) {
                return "'NaN'::" + std::string(sqlType);
            }
            if (std::isinf(value)) {
                return (value > 0 ? "'Infinity'::" : "'-Infinity'::") + std::string(sqlType);
            }
            std::string digits;
#if defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 201611L
            char buffer[64];
            const auto converted = std::to_chars(buffer, buffer + sizeof(buffer), value);
            digits.assign(buffer, converted.ptr);
#else
            std::ostringstream stream;
            stream.imbue(std::locale::classic());
            stream << std::setprecision(std::numeric_limits<F>::max_digits10) << value;
            digits = stream.str();
#endif
            if (digits.find_first_of(".e") == std::string::npos) {
                digits += ".0";
            }
            return signed_literal(std::move(digits), std::signbit(value));
        }

        /**
         *  A constant of the schema declared in code, written into the text of a utility statement (CREATE TABLE and
         *  the like), which takes no parameters (D7). Strings as standard string literals, integers as decimal
         *  digits, `double` and `float` in a round-trip form, `bool` as TRUE / FALSE, an empty std::optional,
         *  std::nullopt and nullptr as NULL; any other type as `'<text form>'::<sql type>`, with the text form from
         *  `type_traits<T>::to_literal`. A type without it cannot be a constant of the schema.
         */
        template<class T>
        std::string sql_literal(const T &value) {
            if constexpr (std::is_same<T, bool>::value) {
                return value ? "TRUE" : "FALSE";
            } else if constexpr (std::is_same<T, std::nullptr_t>::value || std::is_same<T, std::nullopt_t>::value) {
                return "NULL";
            } else if constexpr (std::is_convertible<const T &, std::string_view>::value) {
                return string_literal(value);
            } else if constexpr (std::is_integral<T>::value && std::is_signed<T>::value && !is_character<T>::value) {
                return signed_literal(std::to_string(value), value < 0);
            } else if constexpr (std::is_integral<T>::value && !is_character<T>::value) {
                return std::to_string(value);
            } else if constexpr (std::is_same<T, float>::value || std::is_same<T, double>::value) {
                return floating_point_literal(value);
            } else if constexpr (nullable_traits<T>::is_nullable) {
                return value ? sql_literal(*value) : "NULL";
            } else {
                static_assert(has_to_literal<T>::value,
                              "this type cannot be a constant of the schema: type_traits<T>::to_literal is needed");
                return string_literal(type_traits<T>::to_literal(value)) + "::" +
                       std::string(type_traits<T>::sql_type_name);
            }
        }
    }
}
