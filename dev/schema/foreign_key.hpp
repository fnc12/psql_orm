#pragma once

#include <string_view>  //  std::string_view
#include <tuple>  //  std::tuple, std::make_tuple, std::tuple_element_t
#include <utility>  //  std::move
#include <type_traits>  //  std::false_type, std::true_type, std::is_same, std::is_member_object_pointer,
                        //  std::conjunction

#include "../column_traits.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  `ON DELETE` / `ON UPDATE` actions; without one PostgreSQL takes NO ACTION and nothing is written.
         */
        enum class referential_action {
            none,
            no_action,
            restrict_,
            cascade,
            set_null,
            set_default,
        };

        inline std::string_view referential_action_sql(referential_action action) {
            switch (action) {
                case referential_action::none:
                    break;
                case referential_action::no_action:
                    return "NO ACTION";
                case referential_action::restrict_:
                    return "RESTRICT";
                case referential_action::cascade:
                    return "CASCADE";
                case referential_action::set_null:
                    return "SET NULL";
                case referential_action::set_default:
                    return "SET DEFAULT";
            }
            return {};
        }

        /**
         *  The `on_delete` and `on_update` members of a reference, as in sqlite_orm:
         *  `references(&Department::id).on_delete.cascade()` gives a copy of the reference with the action set.
         */
        template<class F>
        class referential_actions {
        public:
            referential_actions(const F &key, bool onDelete) : key(key), onDelete(onDelete) {}

            F no_action() const {
                return this->with(referential_action::no_action);
            }

            F restrict_() const {
                return this->with(referential_action::restrict_);
            }

            F cascade() const {
                return this->with(referential_action::cascade);
            }

            F set_null() const {
                return this->with(referential_action::set_null);
            }

            F set_default() const {
                return this->with(referential_action::set_default);
            }

        private:
            F with(referential_action action) const {
                F result = this->key;
                (this->onDelete ? result.delete_action : result.update_action) = action;
                return result;
            }

            const F &key;
            bool onDelete;
        };

        /**
         *  `REFERENCES "table" ("column", ...)` with its actions: the column option `references(...)` (one
         *  column) and the target of the table constraint `foreign_key(...).references(...)`. `Ss` are the
         *  referencing columns, empty for the column option; `Rs` the referenced ones.
         */
        template<class S, class R>
        struct foreign_key_t;

        template<class ...Ss, class ...Rs>
        struct foreign_key_t<std::tuple<Ss...>, std::tuple<Rs...>> {
            using source_type = std::tuple<Ss...>;
            using target_type = std::tuple<Rs...>;
            using target_object_type = member_object_type_t<std::tuple_element_t<0, target_type>>;

            static_assert(std::conjunction<std::is_same<member_object_type_t<Rs>, target_object_type>...>::value,
                          "the referenced columns are in one table");

            foreign_key_t(source_type source, target_type target) :
            source(std::move(source)), target(std::move(target)) {}

            foreign_key_t(const foreign_key_t &other) :
            source(other.source), target(other.target), delete_action(other.delete_action),
            update_action(other.update_action) {}

            source_type source;
            target_type target;
            referential_action delete_action = referential_action::none;
            referential_action update_action = referential_action::none;

            referential_actions<foreign_key_t> on_update{*this, false};
            referential_actions<foreign_key_t> on_delete{*this, true};
        };

        /**
         *  What `foreign_key(...)` gives before `.references(...)`.
         */
        template<class ...Ss>
        struct foreign_key_columns_t {
            std::tuple<Ss...> source;

            template<class ...Rs>
            foreign_key_t<std::tuple<Ss...>, std::tuple<Rs...>> references(Rs ...targets) const {
                static_assert(sizeof...(Rs) == sizeof...(Ss), "one referenced column for every column of the key");
                static_assert(std::conjunction<std::is_member_object_pointer<Rs>...>::value,
                              "references(...) takes member pointers of the referenced columns");
                return {this->source, std::make_tuple(targets...)};
            }
        };

        template<class T>
        struct is_foreign_key : std::false_type {};

        template<class S, class R>
        struct is_foreign_key<foreign_key_t<S, R>> : std::true_type {};

        template<class T>
        struct is_references : std::false_type {};

        template<class R>
        struct is_references<foreign_key_t<std::tuple<>, std::tuple<R>>> : std::true_type {};
    }

    /**
     *  As a column option, `REFERENCES "table" ("column")`: `references(&Department::id).on_delete.cascade()`.
     */
    template<class R>
    internal::foreign_key_t<std::tuple<>, std::tuple<R>> references(R target) {
        static_assert(std::is_member_object_pointer<R>::value,
                      "references(...) takes a member pointer of the referenced column");
        return {std::tuple<>(), std::make_tuple(target)};
    }

    /**
     *  As a table element, `FOREIGN KEY (...) REFERENCES ...`:
     *  `foreign_key(&Order::shopId, &Order::itemId).references(&Item::shopId, &Item::id).on_delete.cascade()`.
     */
    template<class S, class ...Ss>
    internal::foreign_key_columns_t<S, Ss...> foreign_key(S source, Ss ...sources) {
        static_assert(std::is_member_object_pointer<S>::value &&
                          std::conjunction<std::is_member_object_pointer<Ss>...>::value,
                      "foreign_key(...) takes member pointers of the columns");
        return {std::make_tuple(source, sources...)};
    }
}
