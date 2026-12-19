#include <string>

#include "psql_orm.hpp"

//  Must not compile: UPDATE of PostgreSQL takes no ORDER BY (tests/CMakeLists.txt checks the message).
struct User {
    int id = 0;
    std::string name;
};

int main() {
    using namespace psql_orm;
    auto storage = make_storage("",
                                make_table<User>("users",
                                                 make_column("id", &User::id, primary_key()),
                                                 make_column("name", &User::name)));
    storage.update_all(set(c(&User::name) = "x"), order_by(&User::id));
}
