#pragma once

#include <optional>  //  std::optional, std::nullopt
#include <utility>  //  std::move

namespace psql_orm {
    namespace internal {

        /**
         *  A NULL travels around type_traits: std::optional<T> is T or NULL; every other type is never NULL.
         */
        template<class T>
        struct nullable_traits {
            using value_type = T;
            static constexpr bool is_nullable = false;

            static const value_type *value(const T &field) {
                return &field;
            }

            static T make(value_type value) {
                return value;
            }
        };

        template<class T>
        struct nullable_traits<std::optional<T>> {
            using value_type = T;
            static constexpr bool is_nullable = true;

            static const value_type *value(const std::optional<T> &field) {
                return field ? &*field : nullptr;
            }

            static std::optional<T> make_null() {
                return std::nullopt;
            }

            static std::optional<T> make(value_type value) {
                return std::optional<T>(std::move(value));
            }
        };
    }
}
