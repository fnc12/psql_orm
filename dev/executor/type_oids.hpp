#pragma once

#include <functional>  //  std::less
#include <map>  //  std::map
#include <string>  //  std::string

#include "../libpq_api.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  The OIDs that types without a fixed one (type_traits with oid 0: enums of make_enum, extension types,
         *  arrays of them) have on one connection, by their sql_type_name. Filled when the storage connects.
         */
        using type_oids = std::map<std::string, Oid, std::less<>>;
    }
}
