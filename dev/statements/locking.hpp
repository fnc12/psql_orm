#pragma once

#include <string_view>  //  std::string_view
#include <tuple>  //  std::tuple
#include <type_traits>  //  std::false_type, std::true_type

#include "conditions.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  `FOR UPDATE [OF "a", "b"] [NOWAIT | SKIP LOCKED]` and the other strengths of a row lock, a condition of
         *  get_all, iterate and select: the rows read are locked until the end of the transaction. `Os`: the
         *  tables of OF, all those of FROM without it.
         */
        template<class ...Os>
        struct locking_t {
            using objects_type = std::tuple<Os...>;

            /**
             *  `FOR UPDATE OF "jobs"`: only the rows of these tables are locked.
             */
            template<class O, class ...Rest>
            locking_t<O, Rest...> of() const {
                static_assert(sizeof...(Os) == 0, "one of<...>(): it takes several tables");
                return {this->strength, this->wait};
            }

            /**
             *  `NOWAIT`: a row locked by another transaction throws pg_error with sqlstate::lock_not_available
             *  instead of waiting for it.
             */
            locking_t nowait() const {
                locking_t result = *this;
                result.wait = "NOWAIT";
                return result;
            }

            /**
             *  `SKIP LOCKED`: the rows locked by another transaction are left out, as a queue of jobs takes them.
             */
            locking_t skip_locked() const {
                locking_t result = *this;
                result.wait = "SKIP LOCKED";
                return result;
            }

            std::string_view strength;
            std::string_view wait;
        };

        template<class ...Os>
        struct condition_traits<locking_t<Os...>> : condition_traits_base {
            static constexpr int locks = 1;
        };

        template<class T>
        struct is_locking : std::false_type {};

        template<class ...Os>
        struct is_locking<locking_t<Os...>> : std::true_type {};
    }

    /**
     *  `FOR UPDATE`: `storage.get_all<Job>(where(c(&Job::done) == false), limit(10), for_update().skip_locked())`
     *  inside a transaction, the rows to be changed locked against other writers until it ends. Several of them
     *  lock the tables of their of<...>() differently.
     */
    inline internal::locking_t<> for_update() {
        return {"UPDATE", {}};
    }

    /**
     *  `FOR NO KEY UPDATE`: as FOR UPDATE, but a row can still be referenced by a foreign key meanwhile.
     */
    inline internal::locking_t<> for_no_key_update() {
        return {"NO KEY UPDATE", {}};
    }

    /**
     *  `FOR SHARE`: other transactions can read and share-lock the rows, not change them.
     */
    inline internal::locking_t<> for_share() {
        return {"SHARE", {}};
    }

    /**
     *  `FOR KEY SHARE`: as FOR SHARE, but other transactions can change the rows except their keys.
     */
    inline internal::locking_t<> for_key_share() {
        return {"KEY SHARE", {}};
    }
}
