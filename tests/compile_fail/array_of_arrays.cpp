#include <cstdint>
#include <vector>

#include "psql_orm.hpp"

//  Must not compile: a std::vector of std::vector is no PostgreSQL type (tests/CMakeLists.txt checks the message).
struct Matrix {
    std::int32_t id = 0;
    std::vector<std::vector<std::int32_t>> cells;
};

int main() {
    using namespace psql_orm;
    auto storage = make_storage("",
                                make_table<Matrix>("matrices",
                                                   make_column("id", &Matrix::id, primary_key()),
                                                   make_column("cells", &Matrix::cells)));
    storage.sync_schema();
}
