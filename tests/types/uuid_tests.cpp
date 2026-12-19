#include <catch2/catch_all.hpp>

#include <functional>
#include <set>
#include <string>
#include <unordered_set>
#include <vector>

#include "psql_orm.hpp"

using psql_orm::uuid;
using psql_orm::orm_error_code;

TEST_CASE("uuid: every text form the server reads") {
    const std::string printed = "a0eebc99-9c0b-4ef8-bb6d-6bb9bd380a11";
    const std::vector<std::string> forms{
        "a0eebc99-9c0b-4ef8-bb6d-6bb9bd380a11",
        "A0EEBC99-9C0B-4EF8-BB6D-6BB9BD380A11",
        "{a0eebc99-9c0b-4ef8-bb6d-6bb9bd380a11}",
        "a0eebc999c0b4ef8bb6d6bb9bd380a11",
        "a0ee-bc99-9c0b-4ef8-bb6d-6bb9-bd38-0a11",
        "{a0eebc99-9c0b4ef8-bb6d6bb9bd380a11}",
    };
    for (const std::string &text: forms) {
        INFO(text);
        REQUIRE(uuid(text).str() == printed);
    }
    REQUIRE(uuid().str() == "00000000-0000-0000-0000-000000000000");
    const uuid::bytes_type bytes{0xa0, 0xee, 0xbc, 0x99, 0x9c, 0x0b, 0x4e, 0xf8,
                                 0xbb, 0x6d, 0x6b, 0xb9, 0xbd, 0x38, 0x0a, 0x11};
    REQUIRE(uuid(bytes) == uuid(printed));
    REQUIRE(uuid(printed).bytes() == bytes);
}

TEST_CASE("uuid: text that is not a uuid throws invalid_uuid") {
    const std::vector<std::string> invalid{
        "",
        "{}",
        "a0eebc99-9c0b-4ef8-bb6d-6bb9bd380a1",
        "a0eebc99-9c0b-4ef8-bb6d-6bb9bd380a111",
        "a0eebc99-9c0b-4ef8-bb6d-6bb9bd380a1g",
        "{a0eebc999c0b4ef8bb6d6bb9bd380a11",
        "a0eebc999c0b4ef8bb6d6bb9bd380a11}",
        "a0eebc9-99c0b-4ef8-bb6d-6bb9bd380a11",
        "a0eebc99--9c0b-4ef8-bb6d-6bb9bd380a11",
        "-a0eebc99-9c0b-4ef8-bb6d-6bb9bd380a11",
        "a0eebc99-9c0b-4ef8-bb6d-6bb9bd380a11-",
        " a0eebc99-9c0b-4ef8-bb6d-6bb9bd380a11",
    };
    for (const std::string &text: invalid) {
        INFO(text);
        REQUIRE_THROWS_MATCHES(uuid(text),
                               std::system_error,
                               Catch::Matchers::Predicate<std::system_error>([&text](const std::system_error &error) {
                                   return error.code() == orm_error_code::invalid_uuid &&
                                       std::string(error.what()) == "\"" + text + "\": Text is not a uuid";
                               }));
    }
}

TEST_CASE("uuid: compared, ordered and hashed by the bytes") {
    const uuid low("00000000-0000-0000-0000-0000000000ff");
    const uuid high("ff000000-0000-0000-0000-000000000000");
    REQUIRE(low == uuid("000000000000000000000000000000FF"));
    REQUIRE(low != high);
    REQUIRE(low < high);
    REQUIRE_FALSE(high < low);
    REQUIRE(uuid() < low);
    REQUIRE(std::set<uuid>{high, low, uuid()} == std::set<uuid>{uuid(), low, high});
    REQUIRE(std::hash<uuid>()(low) == std::hash<uuid>()(uuid("000000000000000000000000000000FF")));
    REQUIRE(std::hash<uuid>()(low) != std::hash<uuid>()(high));
    REQUIRE(std::unordered_set<uuid>{low, high, low}.size() == 2);
}
