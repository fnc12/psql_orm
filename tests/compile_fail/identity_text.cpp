#include <string>

#include "psql_orm.hpp"

//  Must not compile: identity() on a text column (tests/CMakeLists.txt checks the message).
struct User {
    std::string id;
};

int main() {
    auto storage = psql_orm::make_storage("",
                                          psql_orm::make_table<User>("users",
                                                                     psql_orm::make_column("id",
                                                                                           &User::id,
                                                                                           psql_orm::identity())));
    storage.create_table<User>();
}
