#include "psql_orm.hpp"

//  Must not compile: the function of a transaction returns nothing (tests/CMakeLists.txt checks the message).
int main() {
    using namespace psql_orm;
    auto storage = make_storage("");
    storage.transaction([] {});
}
