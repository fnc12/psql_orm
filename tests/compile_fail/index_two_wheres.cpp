#include <string>

#include "psql_orm.hpp"

//  Must not compile: two where(...) of an index (tests/CMakeLists.txt checks the message).
struct User {
    int id = 0;
    std::string name;
    bool active = false;
};

int main() {
    using namespace psql_orm;
    auto index = make_index("users_name", &User::name, where(c(&User::active) == true), where(c(&User::id) > 0));
    (void)index;
}
