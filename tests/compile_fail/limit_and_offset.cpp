#include <string>

#include "psql_orm.hpp"

//  Must not compile: limit(count, offset(n)) and offset(n) again (tests/CMakeLists.txt checks the message).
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
    storage.get_all<User>(limit(1, offset(2)), offset(3));
}
