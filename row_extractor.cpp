#include "row_extractor.hpp"

namespace psql_orm {
    namespace internal {
        int row_extractor<int>::extract(const char* columnText) const {
            if (!columnText) {
                return 0;
            }
            return std::stoi(columnText);
        }
    
        std::string row_extractor<std::string>::extract(const char* columnText) const {
            if (!columnText) {
                return {};
            }
            return columnText;
        }
    }
}
