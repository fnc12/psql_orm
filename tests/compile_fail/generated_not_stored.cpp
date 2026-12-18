#include <cstdint>

#include "psql_orm.hpp"

//  Must not compile: generated_always_as(...) without .stored(), which PostgreSQL before 18 needs
//  (tests/CMakeLists.txt checks the message).
struct Item {
    std::int32_t price = 0;
    std::int32_t twice = 0;
};

int main() {
    using namespace psql_orm;
    auto storage = make_storage("",
                                make_table<Item>("items",
                                                 make_column("price", &Item::price),
                                                 make_column("twice",
                                                             &Item::twice,
                                                             generated_always_as(c(&Item::price) * 2))));
    storage.create_table<Item>();
}
