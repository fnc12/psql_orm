#pragma once

#include <cstddef>  //  std::size_t
#include <cstdint>  //  std::int64_t
#include <string>  //  std::string, std::to_string
#include <string_view>  //  std::string_view
#include <system_error>  //  std::system_error
#include <type_traits>  //  std::enable_if_t, std::is_integral, std::is_same

#include "../errors/orm_error_code.hpp"

namespace psql_orm {
    namespace internal {
        inline bool is_decimal_digit(char character) {
            return character >= '0' && character <= '9';
        }

        inline bool equals_ignoring_case(std::string_view text, std::string_view lowercase) {
            if (text.size() != lowercase.size()) {
                return false;
            }
            for (std::size_t index = 0; index < text.size(); ++index) {
                char character = text[index];
                if (character >= 'A' && character <= 'Z') {
                    character = char(character - 'A' + 'a');
                }
                if (character != lowercase[index]) {
                    return false;
                }
            }
            return true;
        }

        [[noreturn]] inline void throw_invalid_numeric(std::string_view text) {
            throw std::system_error(make_error_code(orm_error_code::invalid_numeric),
                                    "\"" + std::string(text) + "\"");
        }

        /**
         *  The text of a numeric as the server prints it (numeric_out) for the same input (numeric_in): NaN,
         *  Infinity, -Infinity (also inf, any case); otherwise an optional minus, the integer digits without
         *  leading zeros and as many fraction digits as the scale of the input, with the exponent applied. The
         *  input is decimal digits with an optional sign, point and exponent; the limits are those of the numeric
         *  type, at most 131072 digits before the point and 16383 after it.
         */
        inline std::string canonical_numeric(std::string_view text) {
            std::string_view unsignedText = text;
            const bool negative = !text.empty() && text.front() == '-';
            if (!text.empty() && (text.front() == '-' || text.front() == '+')) {
                unsignedText.remove_prefix(1);
            }
            if (equals_ignoring_case(text, "nan")) {
                return "NaN";
            }
            if (equals_ignoring_case(unsignedText, "infinity") || equals_ignoring_case(unsignedText, "inf")) {
                return negative ? "-Infinity" : "Infinity";
            }
            std::string digits;
            std::size_t fractionDigits = 0;
            std::size_t position = 0;
            bool point = false;
            for (; position < unsignedText.size(); ++position) {
                const char character = unsignedText[position];
                if (is_decimal_digit(character)) {
                    digits.push_back(character);
                    if (point) {
                        ++fractionDigits;
                    }
                } else if (character == '.' && !point) {
                    point = true;
                } else {
                    break;
                }
            }
            if (digits.empty()) {
                throw_invalid_numeric(text);
            }
            std::int64_t exponent = 0;
            if (position < unsignedText.size()) {
                if (unsignedText[position] != 'e' && unsignedText[position] != 'E') {
                    throw_invalid_numeric(text);
                }
                ++position;
                bool negativeExponent = false;
                if (position < unsignedText.size() &&
                    (unsignedText[position] == '-' || unsignedText[position] == '+')) {
                    negativeExponent = unsignedText[position] == '-';
                    ++position;
                }
                if (position == unsignedText.size()) {
                    throw_invalid_numeric(text);
                }
                for (; position < unsignedText.size(); ++position) {
                    if (!is_decimal_digit(unsignedText[position])) {
                        throw_invalid_numeric(text);
                    }
                    exponent = exponent * 10 + (unsignedText[position] - '0');
                    //  far beyond the digits numeric holds either way
                    if (exponent > 1000000) {
                        throw_invalid_numeric(text);
                    }
                }
                if (negativeExponent) {
                    exponent = -exponent;
                }
            }
            //  the point moves by the exponent; the scale never goes below zero
            const std::int64_t integerDigits = std::int64_t(digits.size() - fractionDigits) + exponent;
            const std::int64_t fractionScale = std::int64_t(fractionDigits) - exponent;
            const std::int64_t scale = fractionScale > 0 ? fractionScale : 0;
            std::string integerPart;
            std::string fractionPart;
            if (integerDigits <= 0) {
                fractionPart = std::string(std::size_t(-integerDigits), '0') + digits;
            } else if (std::size_t(integerDigits) >= digits.size()) {
                integerPart = digits + std::string(std::size_t(integerDigits) - digits.size(), '0');
            } else {
                integerPart = digits.substr(0, std::size_t(integerDigits));
                fractionPart = digits.substr(std::size_t(integerDigits));
            }
            const std::size_t firstSignificant = integerPart.find_first_not_of('0');
            integerPart = firstSignificant == std::string::npos ? "0" : integerPart.substr(firstSignificant);
            if (integerPart.size() > 131072 || scale > 16383) {
                throw_invalid_numeric(text);
            }
            fractionPart.resize(std::size_t(scale), '0');
            const bool zero = integerPart == "0" && fractionPart.find_first_not_of('0') == std::string::npos;
            std::string result = negative && !zero ? "-" : "";
            result += integerPart;
            if (!fractionPart.empty()) {
                result += "." + fractionPart;
            }
            return result;
        }
    }

    /**
     *  A value of PostgreSQL numeric as its decimal text, never rounded through a binary floating point type (D8).
     *  The text is kept as the server prints it: numeric("12.50") stays "12.50" on the way there and back, an
     *  exponent is written out (numeric("1.5e3") is "1500"), leading zeros and a plus go, NaN, Infinity and
     *  -Infinity are spelled so. Text that is not a number throws std::system_error with
     *  orm_error_code::invalid_numeric. Two values are equal when their texts are: 1.5 and 1.50 differ, as their
     *  scales do.
     */
    class numeric {
    public:
        numeric() = default;

        explicit numeric(std::string_view text) : text(internal::canonical_numeric(text)) {}

        template<class I, std::enable_if_t<std::is_integral<I>::value && !std::is_same<I, bool>::value, bool> = true>
        explicit numeric(I value) : text(std::to_string(value)) {}

        const std::string &str() const noexcept {
            return this->text;
        }

        bool is_nan() const noexcept {
            return this->text == "NaN";
        }

        bool is_infinite() const noexcept {
            return this->text == "Infinity" || this->text == "-Infinity";
        }

        friend bool operator==(const numeric &lhs, const numeric &rhs) noexcept {
            return lhs.text == rhs.text;
        }

        friend bool operator!=(const numeric &lhs, const numeric &rhs) noexcept {
            return !(lhs == rhs);
        }

    private:
        std::string text = "0";
    };
}
