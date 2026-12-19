#include <cstdint>
#include <string>

#include "psql_orm.hpp"

//  Must not compile: avg of a uuid column (tests/CMakeLists.txt checks the message).
struct User {
    int64_t id = 0;
    std::string name;
    int32_t visits = 0;
    psql_orm::uuid token;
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
                                                 make_column("visits", &User::visits),
                                                 make_column("token", &User::token)),
                                make_table<Department>("departments", make_column("id", &Department::id)));
    storage.select(avg(&User::token));
}
