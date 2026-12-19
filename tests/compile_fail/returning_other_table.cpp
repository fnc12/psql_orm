#include <string>

#include "psql_orm.hpp"

//  Must not compile: returning(...) a column of another table (tests/CMakeLists.txt checks the message).
struct Tag {
    std::string name;
};

struct User {
    int id = 0;
};

int main() {
    using namespace psql_orm;
    auto storage = make_storage("",
                                make_table<Tag>("tags", make_column("name", &Tag::name, primary_key())),
                                make_table<User>("users", make_column("id", &User::id, primary_key())));
    storage.insert(Tag{}, returning(&User::id));
}
