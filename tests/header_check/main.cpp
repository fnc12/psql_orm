//  Compiles the amalgamated header alone, without Catch2, so that it is checked on every compiler of the CI matrix,
//  including those Catch2 does not support. Needs no server: the storage is never connected.
#include <psql_orm/psql_orm.h>

#include <cstdio>  //  std::printf
#include <stdexcept>  //  std::runtime_error
#include <string>  //  std::string
#include <string_view>  //  std::string_view

namespace {
    struct User {
        int id = 0;
        std::string name;
    };

    int failures = 0;

    template<class F>
    void expectNotConnected(std::string_view what, F operation) {
        try {
            operation();
            std::printf("%.*s: no exception\n", int(what.size()), what.data());
            ++failures;
        } catch (const std::runtime_error &error) {
            if (std::string_view(error.what()) != "connection is not opened") {
                std::printf("%.*s: unexpected error '%s'\n", int(what.size()), what.data(), error.what());
                ++failures;
            }
        }
    }
}

int main() {
    using namespace psql_orm;

    auto storage = make_storage("",
                                make_table<User>("users",
                                                 make_column("id", &User::id, primary_key()),
                                                 make_column("name", &User::name)));
    using Table = std::tuple_element_t<0, decltype(storage)::tables_type>;
    static_assert(Table::columns_count == 2, "two columns");
    static_assert(Table::primary_key_columns_count == 1, "one primary key column");

    expectNotConnected("insert", [&storage] { storage.insert(User{1, "Ann"}); });
    expectNotConnected("update", [&storage] { storage.update(User{1, "Ann"}); });
    expectNotConnected("get", [&storage] { storage.get<User>(1); });
    expectNotConnected("get_all", [&storage] { storage.get_all<User>(); });
    expectNotConnected("remove", [&storage] { storage.remove<User>(1); });
    expectNotConnected("remove_all", [&storage] { storage.remove_all<User>(); });
    return failures == 0 ? 0 : 1;
}
