#pragma once

#include <array>  //  std::array
#include <cstddef>  //  std::size_t
#include <cstdint>  //  std::uint8_t
#include <functional>  //  std::hash
#include <string>  //  std::string
#include <string_view>  //  std::string_view
#include <system_error>  //  std::system_error

#include "../errors/orm_error_code.hpp"

namespace psql_orm {
    namespace internal {
        inline int hex_digit_value(char character) {
            if (character >= '0' && character <= '9') {
                return character - '0';
            }
            if (character >= 'a' && character <= 'f') {
                return character - 'a' + 10;
            }
            if (character >= 'A' && character <= 'F') {
                return character - 'A' + 10;
            }
            return -1;
        }

        /**
         *  The 16 bytes of a uuid in any text form the server reads (uuid_in): 32 hexadecimal digits of either case,
         *  a hyphen allowed after any group of four of them, the whole optionally in braces.
         */
        inline std::array<std::uint8_t, 16> parse_uuid(std::string_view text) {
            const auto invalid = [text] {
                return std::system_error(make_error_code(orm_error_code::invalid_uuid),
                                         "\"" + std::string(text) + "\"");
            };
            std::string_view digits = text;
            if (!digits.empty() && digits.front() == '{') {
                if (digits.size() < 2 || digits.back() != '}') {
                    throw invalid();
                }
                digits = digits.substr(1, digits.size() - 2);
            }
            std::array<std::uint8_t, 16> bytes{};
            std::size_t position = 0;
            for (std::size_t index = 0; index < bytes.size(); ++index) {
                if (position + 2 > digits.size()) {
                    throw invalid();
                }
                const int high = hex_digit_value(digits[position]);
                const int low = hex_digit_value(digits[position + 1]);
                if (high < 0 || low < 0) {
                    throw invalid();
                }
                bytes[index] = std::uint8_t(high * 16 + low);
                position += 2;
                if (index % 2 == 1 && index < 15 && position < digits.size() && digits[position] == '-') {
                    ++position;
                }
            }
            if (position != digits.size()) {
                throw invalid();
            }
            return bytes;
        }
    }

    /**
     *  A value of PostgreSQL uuid: its 16 bytes. Made from the bytes or from text as the server reads it
     *  (`a0eebc99-9c0b-4ef8-bb6d-6bb9bd380a11`, upper case, without hyphens, in braces); text that is not a uuid
     *  throws std::system_error with orm_error_code::invalid_uuid. str() gives the form the server prints: lower
     *  case, hyphens 8-4-4-4-12. The default value is the nil uuid, all zeros.
     */
    class uuid {
    public:
        using bytes_type = std::array<std::uint8_t, 16>;

        uuid() = default;

        explicit uuid(const bytes_type &bytes) : value(bytes) {}

        explicit uuid(std::string_view text) : value(internal::parse_uuid(text)) {}

        const bytes_type &bytes() const noexcept {
            return this->value;
        }

        std::string str() const {
            constexpr std::string_view hex = "0123456789abcdef";
            std::string result;
            result.reserve(36);
            for (std::size_t index = 0; index < this->value.size(); ++index) {
                if (index == 4 || index == 6 || index == 8 || index == 10) {
                    result.push_back('-');
                }
                result.push_back(hex[this->value[index] >> 4]);
                result.push_back(hex[this->value[index] & 0x0F]);
            }
            return result;
        }

        friend bool operator==(const uuid &lhs, const uuid &rhs) noexcept {
            return lhs.value == rhs.value;
        }

        friend bool operator!=(const uuid &lhs, const uuid &rhs) noexcept {
            return !(lhs == rhs);
        }

        /**
         *  The order of the server: byte by byte, as unsigned.
         */
        friend bool operator<(const uuid &lhs, const uuid &rhs) noexcept {
            return lhs.value < rhs.value;
        }

    private:
        bytes_type value{};
    };
}

namespace std {
    template<>
    struct hash<psql_orm::uuid> {
        std::size_t operator()(const psql_orm::uuid &value) const noexcept {
            //  FNV-1a over the bytes
            std::size_t result = std::size_t(14695981039346656037ULL);
            for (const std::uint8_t byte: value.bytes()) {
                result = (result ^ byte) * std::size_t(1099511628211ULL);
            }
            return result;
        }
    };
}
