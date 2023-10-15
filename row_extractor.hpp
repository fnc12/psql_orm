#pragma once

#include <string>   //  std::stoi, std::string

namespace psql_orm {
    namespace internal {
    
        template<class V, typename Enable = void>
        struct row_extractor {
            /*
             *  Called during one-step query execution (one result row) for each column of a result row.
             */
            V extract(const char* columnText) const = delete;
        };
    
        template<>
        struct row_extractor<int, void> {
            int extract(const char* columnText) const;
        };
    
        template<>
        struct row_extractor<std::string, void> {
            std::string extract(const char* columnText) const;
        };
    }
}
