#include <cstdint>

#include "psql_orm.hpp"

//  Must not compile: two partition_by(...) in one window (tests/CMakeLists.txt checks the message).
struct User {
    int64_t id = 0;
    int64_t departmentId = 0;
};

int main() {
    using namespace psql_orm;
    auto storage = make_storage("",
                                make_table<User>("users",
                                                 make_column("id", &User::id, primary_key()),
                                                 make_column("department_id", &User::departmentId)));
    storage.select(row_number().over(partition_by(&User::departmentId), partition_by(&User::id)));
}
