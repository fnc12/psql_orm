#include <string>
#include <vector>

#include "psql_orm.hpp"

//  Must not compile: where(...) of an index over a column of another table (tests/CMakeLists.txt checks the
//  message).
struct User {
    int id = 0;
    std::string name;
};

struct Order {
    int id = 0;
};

int main() {
    using namespace psql_orm;
    auto index = make_index("users_name", &User::name, where(in(&Order::id, std::vector<int>{1, 2})));
    (void)index;
}
