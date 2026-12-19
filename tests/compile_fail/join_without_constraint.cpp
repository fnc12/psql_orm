#include <cstdint>
#include <string>

#include "psql_orm.hpp"

//  Must not compile: a join without on(...) or using_(...) (tests/CMakeLists.txt checks the message).
struct User {
    int64_t id = 0;
    std::string name;
    int32_t visits = 0;
};

struct Department {
    int64_t id = 0;
};

int main() {
    using namespace psql_orm;
    auto storage = make_storage("",
                                make_table<User>("users",
                                                 make_column("id", &User::id, primary_key()),
                                                 make_column("name", &User::name),
                                                 make_column("visits", &User::visits)),
                                make_table<Department>("departments", make_column("id", &Department::id)));
    storage.select(&User::id, inner_join<Department>(where(c(&Department::id) == 1)));
}
