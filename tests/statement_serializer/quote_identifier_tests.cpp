#include <catch2/catch_all.hpp>

#include "psql_orm.hpp"

using psql_orm::internal::quote_identifier;

TEST_CASE("quote_identifier") {
    REQUIRE(quote_identifier("users") == "\"users\"");
    REQUIRE(quote_identifier("Users") == "\"Users\"");
    REQUIRE(quote_identifier("select") == "\"select\"");
    REQUIRE(quote_identifier("first name") == "\"first name\"");
    REQUIRE(quote_identifier("a\"b") == "\"a\"\"b\"");
    REQUIRE(quote_identifier("\"") == "\"\"\"\"");
    REQUIRE(quote_identifier("it's") == "\"it's\"");
    REQUIRE(quote_identifier("back\\slash") == "\"back\\slash\"");
    REQUIRE(quote_identifier("") == "\"\"");
}
