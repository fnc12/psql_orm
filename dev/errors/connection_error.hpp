#pragma once

#include <stdexcept>  //  std::runtime_error
#include <string>  //  std::string

namespace psql_orm {

    /**
     *  A failure to connect or a lost connection (PQstatus() == CONNECTION_BAD); what() is the message of libpq.
     *  After a lost connection the storage reconnects with reset().
     */
    class connection_error : public std::runtime_error {
    public:
        explicit connection_error(const std::string &message) : std::runtime_error(message) {}
    };
}
