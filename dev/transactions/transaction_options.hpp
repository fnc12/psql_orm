#pragma once

#include <optional>  //  std::optional
#include <string>  //  std::string
#include <type_traits>  //  std::false_type, std::true_type, std::is_same, std::decay_t

namespace psql_orm {

    /**
     *  `ISOLATION LEVEL` of a transaction. PostgreSQL accepts read_uncommitted and runs it as read_committed.
     */
    enum class isolation {
        read_uncommitted,
        read_committed,
        repeatable_read,
        serializable,
    };

    /**
     *  `READ WRITE` or `READ ONLY`.
     */
    enum class access {
        read_write,
        read_only,
    };

    namespace internal {
        struct deferrable_t {
            bool value = true;
        };
    }

    /**
     *  `DEFERRABLE`, or `NOT DEFERRABLE` with false: a serializable read only deferrable transaction waits for a
     *  snapshot that cannot fail with a serialization failure.
     */
    inline internal::deferrable_t deferrable(bool value = true) {
        return {value};
    }

    namespace internal {
        template<class T>
        struct is_transaction_option : std::false_type {};

        template<>
        struct is_transaction_option<isolation> : std::true_type {};

        template<>
        struct is_transaction_option<access> : std::true_type {};

        template<>
        struct is_transaction_option<deferrable_t> : std::true_type {};

        /**
         *  What the arguments before the function of transaction(...) are: how many of each option there are.
         */
        template<class ...Os>
        struct transaction_options_check {
            static constexpr bool all_options = true;
            static constexpr int isolations = 0;
            static constexpr int accesses = 0;
            static constexpr int deferrables = 0;
        };

        template<class O, class ...Os>
        struct transaction_options_check<O, Os...> {
            using rest = transaction_options_check<Os...>;

            static constexpr bool all_options = is_transaction_option<O>::value && rest::all_options;
            static constexpr int isolations = int(std::is_same<O, isolation>::value) + rest::isolations;
            static constexpr int accesses = int(std::is_same<O, access>::value) + rest::accesses;
            static constexpr int deferrables = int(std::is_same<O, deferrable_t>::value) + rest::deferrables;
        };

        /**
         *  The modes of `BEGIN`; an empty one is the default of the server (default_transaction_isolation and the
         *  other settings of the session).
         */
        struct transaction_options {
            std::optional<isolation> isolationLevel;
            std::optional<access> accessMode;
            std::optional<bool> deferrable;

            bool empty() const {
                return !this->isolationLevel && !this->accessMode && !this->deferrable;
            }

            void set(isolation value) {
                this->isolationLevel = value;
            }

            void set(access value) {
                this->accessMode = value;
            }

            void set(deferrable_t value) {
                this->deferrable = value.value;
            }
        };

        template<class ...Os>
        transaction_options make_transaction_options(const Os &...options) {
            using check = transaction_options_check<std::decay_t<Os>...>;
            static_assert(check::all_options,
                          "a transaction takes isolation::..., access::... and deferrable(), then the function");
            static_assert(check::isolations <= 1 && check::accesses <= 1 && check::deferrables <= 1,
                          "one isolation::..., one access::... and one deferrable() at most");
            transaction_options result;
            (result.set(options), ...);
            return result;
        }

        inline const char *isolation_sql(isolation value) {
            switch (value) {
                case isolation::read_uncommitted:
                    return "READ UNCOMMITTED";
                case isolation::read_committed:
                    return "READ COMMITTED";
                case isolation::repeatable_read:
                    return "REPEATABLE READ";
                case isolation::serializable:
                    return "SERIALIZABLE";
            }
            return "";
        }

        /**
         *  `BEGIN`, or `BEGIN ISOLATION LEVEL SERIALIZABLE, READ ONLY, DEFERRABLE` with the modes given, always in
         *  this order.
         */
        inline std::string begin_sql(const transaction_options &options) {
            std::string result = "BEGIN";
            const char *separator = " ";
            if (options.isolationLevel) {
                result += separator;
                result += "ISOLATION LEVEL ";
                result += isolation_sql(*options.isolationLevel);
                separator = ", ";
            }
            if (options.accessMode) {
                result += separator;
                result += *options.accessMode == access::read_only ? "READ ONLY" : "READ WRITE";
                separator = ", ";
            }
            if (options.deferrable) {
                result += separator;
                result += *options.deferrable ? "DEFERRABLE" : "NOT DEFERRABLE";
            }
            return result;
        }
    }
}
