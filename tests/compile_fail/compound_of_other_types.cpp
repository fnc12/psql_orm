#include <cstdint>
#include <string>

#include "psql_orm.hpp"

//  Must not compile: the queries of a union select other C++ types (tests/CMakeLists.txt checks the message).
struct User {
    int64_t id = 0;
    std::string name;
    int32_t visits = 0;
};

int main() {
    using namespace psql_orm;
    auto storage = make_storage("",
                                make_table<User>("users",
                                                 make_column("id", &User::id, primary_key()),
                                                 make_column("name", &User::name),
                                                 make_column("visits", &User::visits)));
    storage.select(union_(select(&User::id), select(&User::visits)));
}
