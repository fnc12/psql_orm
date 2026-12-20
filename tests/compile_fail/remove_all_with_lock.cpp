#include <string>

#include "psql_orm.hpp"

//  Must not compile: a row lock in remove_all (tests/CMakeLists.txt checks the message).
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
    storage.remove_all<User>(where(c(&User::id) > 1), for_update());
}
