#pragma once

#include <cstddef>  //  std::ptrdiff_t
#include <iterator>  //  std::input_iterator_tag
#include <memory>  //  std::shared_ptr, std::make_shared
#include <system_error>  //  std::system_error
#include <utility>  //  std::move

#include "../errors/orm_error_code.hpp"
#include "../executor/row_stream.hpp"
#include "../types/object_reader.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  Input iterator over the objects of a query read row by row (D14), as mapped_iterator of sqlite_orm. The
         *  copies of an iterator share its stream; the default constructed iterator is the end. A failure of the
         *  query on the server throws pg_error from operator++ (from begin() for the first row), and the iterator
         *  is the end after it.
         */
        template<class O, class Table>
        class mapped_iterator {
        public:
            using iterator_category = std::input_iterator_tag;
            using difference_type = std::ptrdiff_t;
            using value_type = O;
            using reference = O &;
            using pointer = O *;

            mapped_iterator() = default;

            mapped_iterator(const Table &table, std::shared_ptr<row_stream> stream) :
                table(&table), stream(std::move(stream)) {
                this->step();
            }

            value_type &operator*() const {
                if (!this->current) {
                    throw std::system_error(make_error_code(orm_error_code::trying_to_dereference_null_iterator));
                }
                return *this->current;
            }

            mapped_iterator &operator++() {
                this->step();
                return *this;
            }

            mapped_iterator operator++(int) {
                auto copy = *this;
                ++*this;
                return copy;
            }

            friend bool operator==(const mapped_iterator &lhs, const mapped_iterator &rhs) {
                return lhs.current == rhs.current;
            }

            friend bool operator!=(const mapped_iterator &lhs, const mapped_iterator &rhs) {
                return !(lhs == rhs);
            }

        private:
            void step() {
                this->current.reset();
                if (!this->stream) {
                    return;
                }
                try {
                    if (this->stream->next()) {
                        const result &rows = this->stream->rows();
                        if (this->stream->row_index() == 0) {
                            check_columns(*this->table, rows);
                        }
                        const int row = this->stream->row_index();
                        this->current = std::make_shared<O>(read_object<O>(*this->table, rows, row));
                        return;
                    }
                } catch (...) {
                    this->stream.reset();
                    throw;
                }
                this->stream.reset();
            }

            const Table *table = nullptr;
            std::shared_ptr<row_stream> stream;
            std::shared_ptr<O> current;
        };
    }
}
