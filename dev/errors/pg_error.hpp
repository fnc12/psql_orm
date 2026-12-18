#pragma once

#include <string>  //  std::string
#include <system_error>  //  std::system_error, std::error_code
#include <utility>  //  std::move

#include "sqlstate.hpp"

namespace psql_orm {

    /**
     *  The fields of an error reported by the server, as PQresultErrorField gives them; absent fields are empty.
     */
    struct pg_error_fields {
        std::string sqlstate;
        std::string severity;
        std::string message;
        std::string detail;
        std::string hint;
        std::string schema_name;
        std::string table_name;
        std::string column_name;
        std::string constraint_name;
    };

    /**
     *  An error reported by the server. code() is in the SQLSTATE category, so
     *  `error.code() == psql_orm::sqlstate::unique_violation` works; what() is the primary message.
     */
    class pg_error : public std::system_error {
    public:
        explicit pg_error(pg_error_fields fields) :
            std::system_error(std::error_code(internal::sqlstate_value(fields.sqlstate), get_sqlstate_category()),
                              fields.message),
            fields(std::move(fields)) {}

        const char *what() const noexcept override {
            return this->fields.message.c_str();
        }

        /**
         *  The five characters of the SQLSTATE, for example "23505".
         */
        const std::string &sqlstate() const noexcept {
            return this->fields.sqlstate;
        }

        /**
         *  ERROR, FATAL or PANIC, never localized.
         */
        const std::string &severity() const noexcept {
            return this->fields.severity;
        }

        const std::string &message() const noexcept {
            return this->fields.message;
        }

        const std::string &detail() const noexcept {
            return this->fields.detail;
        }

        const std::string &hint() const noexcept {
            return this->fields.hint;
        }

        const std::string &schema_name() const noexcept {
            return this->fields.schema_name;
        }

        const std::string &table_name() const noexcept {
            return this->fields.table_name;
        }

        const std::string &column_name() const noexcept {
            return this->fields.column_name;
        }

        const std::string &constraint_name() const noexcept {
            return this->fields.constraint_name;
        }

        /**
         *  Class 23: not null, foreign key, unique, check and exclusion violations.
         */
        bool is_integrity_constraint_violation() const noexcept {
            return this->fields.sqlstate.compare(0, 2, "23") == 0;
        }

        /**
         *  40001 or 40P01: the transaction can be retried as a whole.
         */
        bool is_serialization_failure() const noexcept {
            return this->fields.sqlstate == "40001" || this->fields.sqlstate == "40P01";
        }

    private:
        pg_error_fields fields;
    };
}
