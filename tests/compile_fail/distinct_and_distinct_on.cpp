#include <cstdint>
#include <string>

#include "psql_orm.hpp"

//  Must not compile: distinct(...) and distinct_on(...) in one select (tests/CMakeLists.txt checks the message).
struct User {
    int64_t id = 0;
    std::string name;
};

int main() {
    using namespace psql_orm;
    auto storage = make_storage("",
                                make_table<User>("users",
                                                 make_column("id", &User::id, primary_key()),
                                                 make_column("name", &User::name)));
    storage.select(distinct(&User::name), distinct_on(&User::id));
}
