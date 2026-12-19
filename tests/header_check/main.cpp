//  Compiles the amalgamated header alone, without Catch2, so that it is checked on every compiler of the CI matrix.
//  Needs no server: the connection string has an option libpq does not know, so every connect fails in libpq itself.
#include <psql_orm/psql_orm.h>

#include <cstdio>  //  std::printf
#include <string>  //  std::string
#include <string_view>  //  std::string_view
#include <system_error>  //  std::error_code

namespace {
    struct User {
        int id = 0;
        std::string name;
    };

    int failures = 0;

    template<class F>
    void expectConnectionError(std::string_view what, F operation) {
        try {
            operation();
            std::printf("%.*s: no exception\n", int(what.size()), what.data());
            ++failures;
        } catch (const psql_orm::connection_error &error) {
            if (std::string_view(error.what()) != "invalid connection option \"psql_orm_header_check\"") {
                std::printf("%.*s: unexpected error '%s'\n", int(what.size()), what.data(), error.what());
                ++failures;
            }
        }
    }

    template<class S>
    void checkStorage(std::string_view what, S &storage) {
        if (storage.is_open() || storage.transaction_status() != PQTRANS_UNKNOWN) {
            std::printf("%.*s: opened before use\n", int(what.size()), what.data());
            ++failures;
        }
        expectConnectionError("open", [&storage] { storage.open(); });
        expectConnectionError("insert", [&storage] { storage.insert(User{1, "Ann"}); });
        expectConnectionError("update", [&storage] { storage.update(User{1, "Ann"}); });
        expectConnectionError("get", [&storage] { storage.template get<User>(1); });
        expectConnectionError("get_all", [&storage] { storage.template get_all<User>(); });
        expectConnectionError("select", [&storage] {
            storage.select(psql_orm::columns(&User::name, psql_orm::count()), psql_orm::group_by(&User::name));
        });
        expectConnectionError("count", [&storage] { storage.template count<User>(); });
        expectConnectionError("remove", [&storage] { storage.template remove<User>(1); });
        expectConnectionError("remove_all", [&storage] { storage.template remove_all<User>(); });
        expectConnectionError("sync_schema", [&storage] { storage.sync_schema(); });
        expectConnectionError("drop_table", [&storage] { storage.template drop_table<User>(); });
        expectConnectionError("drop_table by name", [&storage] { storage.drop_table("users"); });
        expectConnectionError("drop_table_if_exists", [&storage] { storage.drop_table_if_exists("users"); });
        expectConnectionError("table_exists by name", [&storage] { storage.table_exists("users"); });
        expectConnectionError("set_config", [&storage] { storage.set_config("search_path", "app"); });
        expectConnectionError("server_version", [&storage] { storage.server_version(); });
        expectConnectionError("reset", [&storage] { storage.reset(); });
    }
}

int main() {
    using namespace psql_orm;

    auto storage = make_storage("psql_orm_header_check=1",
                                make_table<User>("users",
                                                 make_column("id", &User::id, primary_key(), identity()),
                                                 make_column("name", &User::name, default_value("it's")),
                                                 check(length(&User::name) > 0)));
    using Table = std::tuple_element_t<0, decltype(storage)::tables_type>;
    static_assert(Table::columns_count == 2, "two columns");
    static_assert(Table::primary_key_columns_count == 1, "one primary key column");
    int opened = 0;
    storage.on_open = [&opened](PGconn *) {
        ++opened;
    };
    checkStorage("connection string", storage);

    auto paramsStorage = make_storage(connection_params{{"psql_orm_header_check", "1"}},
                                      make_table<User>("users",
                                                       make_column("id", &User::id, primary_key()),
                                                       make_column("name", &User::name)));
    checkStorage("connection_params", paramsStorage);
    if (opened != 0) {
        std::printf("on_open called without a connection\n");
        ++failures;
    }

    const std::error_code code = sqlstate::unique_violation;
    if (code.message() != "SQLSTATE 23505" || std::error_code(orm_error_code::not_found).message() != "Not found") {
        std::printf("unexpected error messages\n");
        ++failures;
    }
    return failures == 0 ? 0 : 1;
}
