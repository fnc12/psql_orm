#include "psql_orm.hpp"

//  Must not compile: two isolation levels for one transaction (tests/CMakeLists.txt checks the message).
int main() {
    using namespace psql_orm;
    auto storage = make_storage("");
    storage.transaction(isolation::serializable, isolation::read_committed, [] {
        return true;
    });
}
