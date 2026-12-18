#pragma once

#include <initializer_list>  //  std::initializer_list
#include <string>  //  std::string
#include <utility>  //  std::pair
#include <vector>  //  std::vector

namespace psql_orm {

    /**
     *  Connection parameters as keyword/value pairs, passed to PQconnectdbParams as they are, so values need no
     *  escaping: `connection_params{{"host", "localhost"}, {"dbname", "app"}}`. A "dbname" value that is itself a
     *  connection string or URI is not expanded.
     */
    struct connection_params {
        std::vector<std::pair<std::string, std::string>> entries;

        connection_params() = default;

        connection_params(std::initializer_list<std::pair<std::string, std::string>> entries) : entries(entries) {}
    };
}
