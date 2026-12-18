#pragma once

#include <string>  //  std::string
#include <string_view>  //  std::string_view

namespace psql_orm {
    namespace internal {

        /**
         *  `"name"` with every `"` inside doubled: the rule of PQescapeIdentifier, without a connection (D7). Every
         *  identifier psql_orm writes goes through it.
         */
        inline std::string quote_identifier(std::string_view identifier) {
            std::string result;
            result.reserve(identifier.size() + 2);
            result.push_back('"');
            for (const char character : identifier) {
                if (character == '"') {
                    result.push_back('"');
                }
                result.push_back(character);
            }
            result.push_back('"');
            return result;
        }
    }
}
