#pragma once

#include <cstddef>  //  std::size_t
#include <string>  //  std::string
#include <string_view>  //  std::string_view
#include <type_traits>  //  std::is_unsigned

namespace psql_orm {
    namespace internal {

        /**
         *  Appends an unsigned integer in network byte order, the order of every binary value of PostgreSQL.
         */
        template<class U>
        void append_big_endian(U value, std::string &out) {
            static_assert(std::is_unsigned<U>::value, "an unsigned integer is expected");
            for (std::size_t index = sizeof(U); index > 0; --index) {
                out.push_back(char((value >> ((index - 1) * 8)) & 0xFF));
            }
        }

        /**
         *  Reads an unsigned integer in network byte order; `data` has exactly sizeof(U) bytes.
         */
        template<class U>
        U read_big_endian(std::string_view data) {
            static_assert(std::is_unsigned<U>::value, "an unsigned integer is expected");
            U value = 0;
            for (std::size_t index = 0; index < sizeof(U); ++index) {
                value = U(value << 8) | U(static_cast<unsigned char>(data[index]));
            }
            return value;
        }
    }
}
