#pragma once

#include <string>  //  std::string
#include <utility>  //  std::move

#include "../executor/parameters.hpp"
#include "../storage_base.hpp"
#include "mapped_iterator.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  The objects of a table as storage.iterate<O>(...) gives them (D14), as mapped_view of sqlite_orm: an
         *  input range whose begin() sends the query and reads the rows one at a time (chunked rows mode with
         *  libpq 17, single-row mode with an older libpq), so the result is never held in memory as a whole.
         *
         *      for (const User &user : storage.iterate<User>(where(c(&User::visits) > 10))) { ... }
         *
         *  Until the last row is read or the last iterator is destroyed, the connection is busy: a query on the same
         *  storage, inside the loop for example, throws std::system_error(orm_error_code::connection_busy). Leaving
         *  the loop early reads and drops the rows left. Every begin() runs the query again.
         *
         *  The view and its iterators refer to the storage and must not outlive it; the iterators do not refer to
         *  the view.
         */
        template<class O, class Table>
        class mapped_view {
        public:
            mapped_view(storage_base &storage, const Table &table, std::string sql, parameters values) :
                storage(&storage), table(&table), sql(std::move(sql)), values(std::move(values)) {}

            /**
             *  Sends the query: connects first if needed, throws std::system_error(orm_error_code::connection_busy)
             *  during another iteration of the storage.
             */
            mapped_iterator<O, Table> begin() {
                return {*this->table, this->storage->begin_iteration(this->sql, this->values)};
            }

            mapped_iterator<O, Table> end() {
                return {};
            }

        private:
            storage_base *storage = nullptr;
            const Table *table = nullptr;
            std::string sql;
            parameters values;
        };
    }
}
