#include <catch2/catch_all.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include "psql_orm.hpp"
#include "statement_serializer/conditions.hpp"
#include "../tests_common.hpp"

using namespace psql_orm;
using psql_orm::internal::parameters;
using psql_orm::internal::serialize_conditions;

namespace {
    struct User {
        int64_t id = 0;
        std::string name;
        std::optional<std::string> nick;
    };

    const auto tables = std::make_tuple(make_table<User>("users",
                                                         make_column("id", &User::id, primary_key()),
                                                         make_column("name", &User::name),
                                                         make_column("nick", &User::nick)));

    template<class ...Cs>
    std::string serialize(parameters &values, const Cs &...conditions) {
        return serialize_conditions(tables, std::forward_as_tuple(conditions...), values);
    }
}

TEST_CASE("conditions: none is no text") {
    parameters values;
    REQUIRE(serialize(values).empty());
    REQUIRE(values.size() == 0);
}

TEST_CASE("conditions: WHERE, ORDER BY, LIMIT, OFFSET in this order, the parameters numbered as written") {
    parameters values;
    values.add(std::string("taken before"));
    REQUIRE(serialize(values,
                      limit(20, offset(40)),
                      order_by(conc(&User::name, "?")).desc(),
                      where(c(&User::name).ilike("%a%") && c(&User::id) > 3)) ==
            " WHERE (\"users\".\"name\" ILIKE $2) AND (\"users\".\"id\" > $3) ORDER BY \"users\".\"name\" || $4 DESC "
            "LIMIT $5 OFFSET $6");
    REQUIRE(values.size() == 6);
    REQUIRE(values.oids() == std::vector<Oid>{25, 25, 23, 25, 20, 20});
    REQUIRE(values.value(4) == binary("\0\0\0\0\0\0\0\x14"));
    REQUIRE(values.value(5) == binary("\0\0\0\0\0\0\0\x28"));
}

TEST_CASE("conditions: limit(...) and offset(...) side by side, in either order") {
    parameters values;
    REQUIRE(serialize(values, limit(20), offset(40)) == " LIMIT $1 OFFSET $2");
    REQUIRE(serialize(values, offset(40), limit(20)) == " LIMIT $3 OFFSET $4");
    REQUIRE(values.size() == 4);
    REQUIRE(values.oids() == std::vector<Oid>{20, 20, 20, 20});
    REQUIRE(values.value(0) == binary("\0\0\0\0\0\0\0\x14"));
    REQUIRE(values.value(1) == binary("\0\0\0\0\0\0\0\x28"));
    REQUIRE(values.value(2) == binary("\0\0\0\0\0\0\0\x14"));
    REQUIRE(values.value(3) == binary("\0\0\0\0\0\0\0\x28"));
}

TEST_CASE("conditions: order_by with a direction and the place of NULL, several terms with multi_order_by") {
    parameters values;
    REQUIRE(serialize(values, order_by(&User::id)) == " ORDER BY \"users\".\"id\"");
    REQUIRE(serialize(values, order_by(&User::nick).asc().nulls_first()) ==
            " ORDER BY \"users\".\"nick\" ASC NULLS FIRST");
    REQUIRE(serialize(values, order_by(&User::nick).nulls_last()) == " ORDER BY \"users\".\"nick\" NULLS LAST");
    REQUIRE(serialize(values, multi_order_by(order_by(lower(c(&User::name))), order_by(&User::id).desc())) ==
            " ORDER BY lower(\"users\".\"name\"), \"users\".\"id\" DESC");
    REQUIRE(values.size() == 0);
}

TEST_CASE("conditions: limit alone, offset alone") {
    parameters values;
    REQUIRE(serialize(values, limit(1)) == " LIMIT $1");
    REQUIRE(serialize(values, offset(2), where(is_null(&User::nick))) ==
            " WHERE \"users\".\"nick\" IS NULL OFFSET $2");
    REQUIRE(values.oids() == std::vector<Oid>{20, 20});
    REQUIRE(values.value(1) == binary("\0\0\0\0\0\0\0\2"));
}
