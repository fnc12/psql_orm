#pragma once

#include <charconv>  //  std::to_chars, __cpp_lib_to_chars
#include <iomanip>  //  std::setprecision
#include <limits>  //  std::numeric_limits
#include <locale>  //  std::locale
#include <sstream>  //  std::ostringstream
#include <string>  //  std::string

namespace psql_orm {
    namespace internal {

        /**
         *  A round-trip form of a finite `float` or `double`: the shortest one through std::to_chars where the
         *  standard library has it for floating point, otherwise max_digits10 significant digits (17 for double, 9
         *  for float) in the classic locale, so the user's locale never puts a comma in.
         */
        template<class F>
        std::string round_trip_digits(F value) {
#if defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 201611L
            char buffer[64];
            const auto converted = std::to_chars(buffer, buffer + sizeof(buffer), value);
            return std::string(buffer, converted.ptr);
#else
            std::ostringstream stream;
            stream.imbue(std::locale::classic());
            stream << std::setprecision(std::numeric_limits<F>::max_digits10) << value;
            return stream.str();
#endif
        }
    }
}
