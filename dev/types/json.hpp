#pragma once

#include <string>  //  std::string
#include <utility>  //  std::move

namespace psql_orm {

    /**
     *  A value of PostgreSQL json: the JSON text as the server keeps it, spaces, key order and duplicate keys
     *  included. With the default `T`, std::string, the text travels as it is; for another `T` (a JSON library's
     *  document type) specialize `psql_orm::type_traits<psql_orm::json<T>>` with the conversion to and from text.
     *  Two values are equal when their `T` are.
     */
    template<class T = std::string>
    class json {
    public:
        using value_type = T;

        json() = default;

        explicit json(T value) : content(std::move(value)) {}

        const T &value() const noexcept {
            return this->content;
        }

        T &value() noexcept {
            return this->content;
        }

        friend bool operator==(const json &lhs, const json &rhs) {
            return lhs.content == rhs.content;
        }

        friend bool operator!=(const json &lhs, const json &rhs) {
            return !(lhs == rhs);
        }

    private:
        T content{};
    };

    /**
     *  A value of PostgreSQL jsonb: the server parses it, so what comes back is its normalized text (no duplicate
     *  keys, keys ordered by length and then bytes, one space after `:` and `,`). `T` as in json.
     */
    template<class T = std::string>
    class jsonb {
    public:
        using value_type = T;

        jsonb() = default;

        explicit jsonb(T value) : content(std::move(value)) {}

        const T &value() const noexcept {
            return this->content;
        }

        T &value() noexcept {
            return this->content;
        }

        friend bool operator==(const jsonb &lhs, const jsonb &rhs) {
            return lhs.content == rhs.content;
        }

        friend bool operator!=(const jsonb &lhs, const jsonb &rhs) {
            return !(lhs == rhs);
        }

    private:
        T content{};
    };
}
