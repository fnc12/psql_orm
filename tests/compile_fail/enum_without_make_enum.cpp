#include <cstdint>

#include "psql_orm.hpp"

//  Must not compile: a column of an enum that the storage does not declare with make_enum (tests/CMakeLists.txt
//  checks the message).
enum class Color { red, green };

struct Pen {
    std::int32_t id = 0;
    Color color = Color::red;
};

int main() {
    using namespace psql_orm;
    auto storage = make_storage("",
                                make_table<Pen>("pens",
                                                make_column("id", &Pen::id, primary_key()),
                                                make_column("color", &Pen::color)));
    storage.sync_schema();
}
