#include <cstdint>

#include "psql_orm.hpp"

//  Must not compile: a fractional id for an integral primary key column (tests/CMakeLists.txt checks the message).
struct User {
    std::int32_t id = 0;
};

int main() {
    auto storage = psql_orm::make_storage("",
                                          psql_orm::make_table<User>("users",
                                                                     psql_orm::make_column("id",
                                                                                           &User::id,
                                                                                           psql_orm::primary_key())));
    storage.remove<User>(1.9);
}
