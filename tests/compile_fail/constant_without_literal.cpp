#include <cstdint>
#include <string_view>

#include "psql_orm.hpp"

//  Must not compile: a constant of the schema whose type has no type_traits<T>::to_literal (tests/CMakeLists.txt
//  checks the message).
struct Point {
    std::int32_t x = 0;
};

struct Shape {
    Point origin;
};

namespace psql_orm {
    template<>
    struct type_traits<Point, void> {
        static constexpr std::string_view sql_type_name = "point";
    };
}

int main() {
    using namespace psql_orm;
    auto storage = make_storage("",
                                make_table<Shape>("shapes",
                                                  make_column("origin", &Shape::origin, default_value(Point{}))));
    storage.create_table<Shape>();
}
