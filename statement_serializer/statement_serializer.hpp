#pragma once

#include <string>   //  std::string
#include <sstream>  //  std::stringstream

namespace psql_orm {
    namespace internal {
        template<class T, class SFINAE = void>
        struct statement_serializer;
    
        template<class T>
        std::string serialize(const T &statement) {
            statement_serializer<T> serializer;
            return serializer(statement);
        }
    
        template<>
        struct statement_serializer<int, void> {
            using statement_type = int;
            
            std::string operator()(const statement_type &statement) const {
                std::stringstream ss;
                ss << +statement;
                return ss.str();
            }
        };
    
        template<>
        struct statement_serializer<std::string, void> {
            using statement_type = std::string;
            
            std::string operator()(const statement_type &statement) const {
                std::stringstream ss;
                ss << "'" << statement << "'";
                return ss.str();
            }
        };
    }
}
