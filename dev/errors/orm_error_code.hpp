#pragma once

#include <string>  //  std::string
#include <system_error>  //  std::error_code, std::error_category, std::is_error_code_enum
#include <type_traits>  //  std::true_type

namespace psql_orm {

    /**
     *  Errors of the library itself, as opposed to errors reported by the server (pg_error) and failures of the
     *  connection (connection_error). They come as std::system_error with a code of this enum, as in sqlite_orm.
     */
    enum class orm_error_code {
        not_found = 1,
        column_count_mismatch,
        type_mismatch,
        unsupported_server_setting,
        primary_key_out_of_range,
        nul_in_string_literal,
        column_not_found,
        join_without_from,
        transaction_aborted,
        transaction_finished,
        nested_transaction_options,
        statement_of_another_storage,
        invalid_numeric,
        invalid_uuid,
        connection_busy,
        trying_to_dereference_null_iterator,
        invalid_date,
        invalid_time,
        invalid_timestamp,
    };

    namespace internal {
        class orm_error_category : public std::error_category {
        public:
            const char *name() const noexcept override {
                return "psql_orm";
            }

            std::string message(int code) const override {
                switch (orm_error_code(code)) {
                    case orm_error_code::not_found:
                        return "Not found";
                    case orm_error_code::column_count_mismatch:
                        return "Number of result columns does not match the number of mapped columns";
                    case orm_error_code::type_mismatch:
                        return "Type of a result column does not match the C++ type";
                    case orm_error_code::unsupported_server_setting:
                        return "Server setting is not supported by psql_orm";
                    case orm_error_code::primary_key_out_of_range:
                        return "Primary key value does not fit the type of its column";
                    case orm_error_code::nul_in_string_literal:
                        return "String constant of the schema contains a NUL character";
                    case orm_error_code::column_not_found:
                        return "Member pointer is not mapped to a column of any table";
                    case orm_error_code::join_without_from:
                        return "Join without a table in FROM: name it with from<T>()";
                    case orm_error_code::transaction_aborted:
                        return "Transaction was aborted by an earlier error and is rolled back, not committed";
                    case orm_error_code::transaction_finished:
                        return "Transaction of the guard is already committed or rolled back";
                    case orm_error_code::nested_transaction_options:
                        return "Isolation level, access mode and deferrable apply to the outermost transaction only";
                    case orm_error_code::statement_of_another_storage:
                        return "Prepared statement belongs to the connection of another storage";
                    case orm_error_code::invalid_numeric:
                        return "Text is not a numeric value";
                    case orm_error_code::invalid_uuid:
                        return "Text is not a uuid";
                    case orm_error_code::connection_busy:
                        return "Connection is busy with an iteration: finish it before the next query";
                    case orm_error_code::trying_to_dereference_null_iterator:
                        return "Trying to dereference null iterator";
                    case orm_error_code::invalid_date:
                        return "Not a date PostgreSQL keeps";
                    case orm_error_code::invalid_time:
                        return "Not a time of day";
                    case orm_error_code::invalid_timestamp:
                        return "Not a timestamp PostgreSQL keeps";
                }
                return "Unknown error";
            }
        };
    }

    inline const std::error_category &get_orm_error_category() {
        static const internal::orm_error_category category;
        return category;
    }

    inline std::error_code make_error_code(orm_error_code code) {
        return {int(code), get_orm_error_category()};
    }
}

namespace std {
    template<>
    struct is_error_code_enum<psql_orm::orm_error_code> : std::true_type {};
}
