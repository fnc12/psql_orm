#include <string>

#include "psql_orm.hpp"

//  Must not compile: on_conflict(...) without do_nothing() or do_update(...) (tests/CMakeLists.txt checks the
//  message).
struct Tag {
    std::string name;
    int uses = 0;
};

int main() {
    using namespace psql_orm;
    auto storage = make_storage("",
                                make_table<Tag>("tags",
                                                make_column("name", &Tag::name, primary_key()),
                                                make_column("uses", &Tag::uses)));
    storage.upsert(Tag{}, on_conflict(&Tag::name));
}
