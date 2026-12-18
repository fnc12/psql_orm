#include <cstdint>

#include "psql_orm.hpp"

//  Must not compile: primary_key() on a column and primary_key(...) on the table (tests/CMakeLists.txt checks the
//  message).
struct Membership {
    std::int32_t teamId = 0;
    std::int32_t userId = 0;
};

int main() {
    using namespace psql_orm;
    auto storage = make_storage("",
                                make_table<Membership>("memberships",
                                                       make_column("team_id", &Membership::teamId, primary_key()),
                                                       make_column("user_id", &Membership::userId),
                                                       primary_key(&Membership::teamId, &Membership::userId)));
    storage.create_table<Membership>();
}
