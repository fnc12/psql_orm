#include <string>

#include "psql_orm.hpp"

//  Must not compile: an index of a table the storage does not have (tests/CMakeLists.txt checks the message).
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
    auto storage = make_storage("",
                                make_table<User>("users",
                                                 make_column("id", &User::id, primary_key()),
                                                 make_column("name", &User::name)),
                                make_index("notes_text", &Note::text));
    storage.sync_schema();
}
