#pragma once

#include <cstddef>  //  std::size_t
#include <string>  //  std::string
#include <string_view>  //  std::string_view
#include <system_error>  //  std::error_code, std::error_category, std::is_error_code_enum
#include <type_traits>  //  std::true_type

namespace psql_orm {
    namespace internal {

        constexpr int sqlstate_digit_value(char c) {
            return c >= '0' && c <= '9' ? c - '0' : (c >= 'A' && c <= 'Z' ? c - 'A' + 10 : -1);
        }

        /**
         *  A SQLSTATE is five characters out of 0-9 and A-Z; read as a number in base 36 it is the value of a
         *  std::error_code (36^5 fits in int). -1 for anything that is not a SQLSTATE.
         */
        constexpr int sqlstate_value(const char *code, std::size_t size) {
            if (size != 5) {
                return -1;
            }
            int value = 0;
            for (std::size_t index = 0; index < size; ++index) {
                const int digit = sqlstate_digit_value(code[index]);
                if (digit < 0) {
                    return -1;
                }
                value = value * 36 + digit;
            }
            return value;
        }

        template<std::size_t N>
        constexpr int sqlstate_value(const char (&code)[N]) {
            return sqlstate_value(code, N - 1);
        }

        inline int sqlstate_value(std::string_view code) {
            return sqlstate_value(code.data(), code.size());
        }

        inline std::string sqlstate_string(int value) {
            if (value < 0 || value >= 36 * 36 * 36 * 36 * 36) {
                return {};
            }
            std::string code(5, '0');
            for (int index = 4; index >= 0; --index) {
                const int digit = value % 36;
                code[index] = char(digit < 10 ? '0' + digit : 'A' + digit - 10);
                value /= 36;
            }
            return code;
        }
    }

    /**
     *  SQLSTATE codes of the errors an application most often handles (PostgreSQL documentation, appendix A).
     *  Any other code reported by the server is compared the same way: pg_error::sqlstate() has the five characters.
     */
    enum class sqlstate {
        integrity_constraint_violation = internal::sqlstate_value("23000"),
        restrict_violation = internal::sqlstate_value("23001"),
        not_null_violation = internal::sqlstate_value("23502"),
        foreign_key_violation = internal::sqlstate_value("23503"),
        unique_violation = internal::sqlstate_value("23505"),
        check_violation = internal::sqlstate_value("23514"),
        exclusion_violation = internal::sqlstate_value("23P01"),
        string_data_right_truncation = internal::sqlstate_value("22001"),
        numeric_value_out_of_range = internal::sqlstate_value("22003"),
        division_by_zero = internal::sqlstate_value("22012"),
        invalid_text_representation = internal::sqlstate_value("22P02"),
        active_sql_transaction = internal::sqlstate_value("25001"),
        read_only_sql_transaction = internal::sqlstate_value("25006"),
        no_active_sql_transaction = internal::sqlstate_value("25P01"),
        in_failed_sql_transaction = internal::sqlstate_value("25P02"),
        invalid_authorization_specification = internal::sqlstate_value("28000"),
        invalid_password = internal::sqlstate_value("28P01"),
        invalid_catalog_name = internal::sqlstate_value("3D000"),
        serialization_failure = internal::sqlstate_value("40001"),
        deadlock_detected = internal::sqlstate_value("40P01"),
        syntax_error = internal::sqlstate_value("42601"),
        insufficient_privilege = internal::sqlstate_value("42501"),
        undefined_column = internal::sqlstate_value("42703"),
        datatype_mismatch = internal::sqlstate_value("42804"),
        undefined_function = internal::sqlstate_value("42883"),
        undefined_table = internal::sqlstate_value("42P01"),
        duplicate_table = internal::sqlstate_value("42P07"),
        too_many_connections = internal::sqlstate_value("53300"),
        lock_not_available = internal::sqlstate_value("55P03"),
        query_canceled = internal::sqlstate_value("57014"),
        admin_shutdown = internal::sqlstate_value("57P01"),
        internal_error = internal::sqlstate_value("XX000"),
    };

    namespace internal {
        class sqlstate_category : public std::error_category {
        public:
            const char *name() const noexcept override {
                return "sqlstate";
            }

            std::string message(int value) const override {
                const std::string code = sqlstate_string(value);
                return code.empty() ? "SQLSTATE unknown" : "SQLSTATE " + code;
            }
        };
    }

    inline const std::error_category &get_sqlstate_category() {
        static const internal::sqlstate_category category;
        return category;
    }

    inline std::error_code make_error_code(sqlstate code) {
        return {int(code), get_sqlstate_category()};
    }
}

namespace std {
    template<>
    struct is_error_code_enum<psql_orm::sqlstate> : std::true_type {};
}
