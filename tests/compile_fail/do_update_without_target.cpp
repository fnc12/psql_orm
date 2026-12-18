#include <string>

#include "psql_orm.hpp"

//  Must not compile: ON CONFLICT DO UPDATE without a target (tests/CMakeLists.txt checks the message).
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
    storage.upsert(Tag{}, on_conflict().do_update(set(c(&Tag::uses) = 1)));
}
