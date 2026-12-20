#pragma once

#include <string>  //  std::string
#include <string_view>  //  std::string_view

#include "../schema/table.hpp"
#include "quote_identifier.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  `"app"."users"` for a table of `.schema("app")`, `"users"` for one without a schema, which the server
         *  finds by its search_path (D5).
         */
        inline std::string quote_table_name(std::string_view schemaName, std::string_view name) {
            if (schemaName.empty()) {
                return quote_identifier(name);
            }
            return quote_identifier(schemaName) + "." + quote_identifier(name);
        }
        
        inline std::string quote_table_name(const table_base &table) {
            return quote_table_name(table.schema_name, table.name);
        }
    }
}
