#include <string>

#include "psql_orm.hpp"

//  Must not compile: an index over columns of two tables (tests/CMakeLists.txt checks the message).
struct User {
    int id = 0;
    std::string name;
};

struct Note {
    int id = 0;
    std::string text;
};

int main() {
    using namespace psql_orm;
    auto index = make_index("mixed", &User::name, &Note::text);
    (void)index;
}
