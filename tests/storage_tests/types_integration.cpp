#include <catch2/catch_all.hpp>

#include <cmath>  //  std::isnan, std::signbit
#include <cstddef>  //  std::byte
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "LibpqProxy.hpp"
#include "psql_orm.hpp"
#include "../framework/algorithm.hpp"
#include "../tests_common.hpp"

using namespace psql_orm;

namespace {
    struct Values {
        int64_t id = 0;
        bool flag = false;
        int16_t small = 0;
        int32_t regular = 0;
        int64_t big = 0;
        float single = 0;
        double twice = 0;
        std::string label;
        std::optional<std::string> maybeText;
        std::optional<int32_t> maybeInt;
    };
    
    auto makeValuesStorage(const std::string &connectionString) {
        return make_storage(connectionString,
                            make_table<Values>("psql_orm values",
                                               make_column("id", &Values::id, primary_key()),
                                               make_column("flag", &Values::flag),
                                               make_column("small", &Values::small),
                                               make_column("regular", &Values::regular),
                                               make_column("select", &Values::big),
                                               make_column("single", &Values::single),
                                               make_column("Twice", &Values::twice),
                                               make_column("label", &Values::label),
                                               make_column("maybe \"text\"", &Values::maybeText),
                                               make_column("maybe_int", &Values::maybeInt)));
    }
    
    void createValuesTable(const std::string &connectionString) {
        execTestSql(connectionString, "DROP TABLE IF EXISTS \"psql_orm values\"");
        execTestSql(connectionString,
                    "CREATE TABLE \"psql_orm values\" (id bigint PRIMARY KEY, flag boolean NOT NULL, "
                    "small smallint NOT NULL, regular integer NOT NULL, \"select\" bigint NOT NULL, "
                    "single real NOT NULL, \"Twice\" double precision NOT NULL, label text NOT NULL, "
                    "\"maybe \"\"text\"\"\" text, maybe_int integer)");
    }
    
    void requireSame(const Values &actual, const Values &expected) {
        REQUIRE(actual.id == expected.id);
        REQUIRE(actual.flag == expected.flag);
        REQUIRE(actual.small == expected.small);
        REQUIRE(actual.regular == expected.regular);
        REQUIRE(actual.big == expected.big);
        if (std::isnan(expected.single)) {
            REQUIRE(std::isnan(actual.single));
        } else {
            REQUIRE(actual.single == expected.single);
            REQUIRE(std::signbit(actual.single) == std::signbit(expected.single));
        }
        if (std::isnan(expected.twice)) {
            REQUIRE(std::isnan(actual.twice));
        } else {
            REQUIRE(actual.twice == expected.twice);
            REQUIRE(std::signbit(actual.twice) == std::signbit(expected.twice));
        }
        REQUIRE(actual.label == expected.label);
        REQUIRE(actual.maybeText == expected.maybeText);
        REQUIRE(actual.maybeInt == expected.maybeInt);
    }
}

TEST_CASE("types survive the round trip through a real server", "[integration]") {
    const std::string connectionString = testConnectionString();
    createValuesTable(connectionString);
    auto storage = makeValuesStorage(connectionString);
    
    const Values extremes{1,
                          true,
                          std::numeric_limits<int16_t>::min(),
                          std::numeric_limits<int32_t>::max(),
                          std::numeric_limits<int64_t>::min(),
                          std::numeric_limits<float>::denorm_min(),
                          0.1,
                          "it's a \\ \"quoted\" Привет",
                          std::string(""),
                          -7};
    const Values others{2,
                        false,
                        std::numeric_limits<int16_t>::max(),
                        std::numeric_limits<int32_t>::min(),
                        std::numeric_limits<int64_t>::max(),
                        -0.0f,
                        std::numeric_limits<double>::infinity(),
                        "",
                        std::nullopt,
                        std::nullopt};
    const Values nans{3,
                      true,
                      -1,
                      -1,
                      -1,
                      std::numeric_limits<float>::quiet_NaN(),
                      std::numeric_limits<double>::quiet_NaN(),
                      "NaN",
                      std::string("NULL"),
                      0};
    storage.insert(extremes);
    storage.insert(others);
    storage.insert(nans);
    requireSame(storage.get<Values>(1), extremes);
    requireSame(storage.get<Values>(2), others);
    requireSame(storage.get<Values>(3), nans);
    
    //  the server stored the values, not their text: compare with what it computes itself
    REQUIRE(execTestSql(connectionString,
                            "SELECT concat_ws(',', flag, small, regular, \"select\", \"Twice\" = 0.1::float8, "
                            "label, \"maybe \"\"text\"\"\" IS NULL, maybe_int) FROM \"psql_orm values\" "
                            "WHERE id = 1") ==
            "t,-32768,2147483647,-9223372036854775808,t,it's a \\ \"quoted\" Привет,f,-7");
    REQUIRE(execTestSql(connectionString,
                            "SELECT concat_ws(',', single::text, \"Twice\", \"maybe \"\"text\"\"\" IS NULL, "
                            "maybe_int IS NULL) FROM \"psql_orm values\" WHERE id = 2") == "-0,Infinity,t,t");
    
    Values changed = others;
    changed.maybeText = "now set";
    changed.maybeInt = 42;
    changed.twice = -1e300;
    storage.update(changed);
    requireSame(storage.get<Values>(2), changed);
    changed.maybeText = std::nullopt;
    storage.update(changed);
    requireSame(storage.get<Values>(2), changed);
    
    const auto all = storage.get_all<Values>();
    REQUIRE(all.size() == 3);
    
    storage.remove<Values>(2);
    REQUIRE(storage.get_all<Values>().size() == 2);
    storage.remove_all<Values>();
    REQUIRE(storage.get_all<Values>().empty());
    execTestSql(connectionString, "DROP TABLE \"psql_orm values\"");
}

TEST_CASE("std::string is read from varchar, char and name", "[integration]") {
    struct Texts {
        int32_t id = 0;
        std::string variable;
        std::string fixed;
        std::string identifier;
    };
    const std::string connectionString = testConnectionString();
    execTestSql(connectionString, "DROP TABLE IF EXISTS psql_orm_texts");
    execTestSql(connectionString,
                "CREATE TABLE psql_orm_texts (id integer PRIMARY KEY, variable varchar(10) NOT NULL, "
                "fixed char(4) NOT NULL, identifier name NOT NULL)");
    auto storage = make_storage(connectionString,
                                make_table<Texts>("psql_orm_texts",
                                                  make_column("id", &Texts::id, primary_key()),
                                                  make_column("variable", &Texts::variable),
                                                  make_column("fixed", &Texts::fixed),
                                                  make_column("identifier", &Texts::identifier)));
    storage.insert(Texts{1, "short", "ab", "pg_class"});
    const Texts texts = storage.get<Texts>(1);
    REQUIRE(texts.variable == "short");
    REQUIRE(texts.fixed == "ab  ");
    REQUIRE(texts.identifier == "pg_class");
    
    //  the server checks the length of varchar(10) against the text parameter
    bool caught = false;
    try {
        storage.insert(Texts{2, "far too long", "x", "y"});
    } catch (const pg_error &error) {
        caught = true;
        REQUIRE(error.code() == sqlstate::string_data_right_truncation);
    }
    REQUIRE(caught);
    execTestSql(connectionString, "DROP TABLE psql_orm_texts");
}

TEST_CASE("a column of another type on a real server is type_mismatch", "[integration]") {
    struct Narrow {
        int32_t id = 0;
        std::string name;
    };
    const std::string connectionString = testConnectionString();
    execTestSql(connectionString, "DROP TABLE IF EXISTS psql_orm_wide");
    execTestSql(connectionString, "CREATE TABLE psql_orm_wide (id bigint PRIMARY KEY, name text)");
    execTestSql(connectionString, "INSERT INTO psql_orm_wide VALUES (1, NULL)");
    auto storage = make_storage(connectionString,
                                make_table<Narrow>("psql_orm_wide",
                                                   make_column("id", &Narrow::id, primary_key()),
                                                   make_column("name", &Narrow::name)));
    REQUIRE_THROWS_MATCHES(storage.get_all<Narrow>(),
                           std::system_error,
                           Catch::Matchers::Predicate<std::system_error>([](const std::system_error &error) {
                               return error.code() == orm_error_code::type_mismatch &&
                                   std::string(error.what()) == "column \"id\": type OID 20 received, 23 (integer) "
                                                                "expected: Type of a result column does not match "
                                                                "the C++ type";
                           }));
    //  with the column narrowed to integer the type matches, and the NULL name is what does not fit
    execTestSql(connectionString, "ALTER TABLE psql_orm_wide ALTER COLUMN id TYPE integer");
    REQUIRE_THROWS_MATCHES(storage.get<Narrow>(1),
                           std::system_error,
                           Catch::Matchers::Predicate<std::system_error>([](const std::system_error &error) {
                               return error.code() == orm_error_code::type_mismatch &&
                                   std::string(error.what()) == "column \"name\": NULL received, the C++ type is "
                                                                "not nullable (use std::optional): Type of a result "
                                                                "column does not match the C++ type";
                           }));
    execTestSql(connectionString, "DROP TABLE psql_orm_wide");
}

TEST_CASE("bytea, numeric and uuid survive the round trip through a real server", "[integration]") {
    struct Payment {
        uuid id;
        numeric amount;
        std::optional<numeric> fee;
        std::vector<std::byte> receipt;
        std::optional<std::vector<std::byte>> signature;
    };
    const std::string connectionString = testConnectionString();
    execTestSql(connectionString, "DROP TABLE IF EXISTS psql_orm_payments");
    const std::vector<std::byte> oneOfEach = [] {
        std::vector<std::byte> bytes;
        for (int byte = 0; byte < 256; ++byte) {
            bytes.push_back(std::byte(byte));
        }
        return bytes;
    }();
    auto storage = make_storage(
        connectionString,
        make_table<Payment>("psql_orm_payments",
                            make_column("id", &Payment::id, primary_key()),
                            make_column("amount",
                                        &Payment::amount,
                                        default_value(numeric("0.00")),
                                        check(c(&Payment::amount) > numeric("-1e12"))),
                            make_column("fee", &Payment::fee),
                            make_column("receipt", &Payment::receipt, default_value(std::vector<std::byte>{})),
                            make_column("signature", &Payment::signature)));
    using results_t = std::map<std::string, sync_schema_result>;
    REQUIRE(storage.sync_schema() == results_t{{"psql_orm_payments", sync_schema_result::new_table_created}});
    REQUIRE(storage.sync_schema() == results_t{{"psql_orm_payments", sync_schema_result::already_in_sync}});
    REQUIRE(execTestSql(connectionString,
                        "SELECT string_agg(attname || ' ' || format_type(atttypid, atttypmod) || ' ' || "
                        "coalesce(pg_get_expr(adbin, adrelid), '-'), ', ' ORDER BY attnum) FROM pg_attribute "
                        "LEFT JOIN pg_attrdef ON adrelid = attrelid AND adnum = attnum "
                        "WHERE attrelid = 'psql_orm_payments'::regclass AND attnum > 0") ==
            "id uuid -, amount numeric 0.00, fee numeric -, receipt bytea '\\x'::bytea, signature bytea -");

    const std::string huge = "9" + std::string(131071, '0') + "." + std::string(16382, '0') + "1";
    const std::vector<Payment> payments{
        {uuid("a0eebc99-9c0b-4ef8-bb6d-6bb9bd380a11"),
         numeric("12.50"),
         numeric("0.0001"),
         {std::byte(0), std::byte('\\'), std::byte('\'')},
         oneOfEach},
        {uuid("ffffffff-ffff-ffff-ffff-ffffffffffff"), numeric("-123456789.000123"), std::nullopt, {}, std::nullopt},
        {uuid(), numeric("NaN"), numeric("Infinity"), {}, std::vector<std::byte>{}},
        {uuid("00000000-0000-0000-0000-000000000001"), numeric(huge), numeric("-Infinity"), {}, std::nullopt},
    };
    for (const Payment &payment: payments) {
        REQUIRE(storage.insert(payment) == payment.id);
    }
    for (const Payment &payment: payments) {
        INFO(payment.id.str());
        const Payment stored = storage.get<Payment>(payment.id);
        REQUIRE(stored.id == payment.id);
        REQUIRE(stored.amount == payment.amount);
        REQUIRE(stored.fee == payment.fee);
        REQUIRE(stored.receipt == payment.receipt);
        REQUIRE(stored.signature == payment.signature);
    }

    //  the server stored the values, not their text: compare with what it prints itself
    REQUIRE(execTestSql(connectionString,
                        "SELECT concat_ws(',', id, amount, fee, encode(receipt, 'hex'), length(signature), "
                        "md5(signature)) FROM psql_orm_payments WHERE amount = 12.5") ==
            "a0eebc99-9c0b-4ef8-bb6d-6bb9bd380a11,12.50,0.0001,005c27,256,e2c865db4162bed963bfaa9ef6ac18f0");
    REQUIRE(execTestSql(connectionString,
                        "SELECT concat_ws(',', id, amount, fee IS NULL, length(receipt), signature IS NULL) "
                        "FROM psql_orm_payments WHERE id = 'FFFFFFFF-FFFF-FFFF-FFFF-FFFFFFFFFFFF'") ==
            "ffffffff-ffff-ffff-ffff-ffffffffffff,-123456789.000123,t,0,t");
    REQUIRE(execTestSql(connectionString,
                        "SELECT amount = '" + huge + "'::numeric FROM psql_orm_payments WHERE fee = '-Infinity'") ==
            "t");

    //  values in conditions are parameters of their type
    REQUIRE(storage.get_all<Payment>(where(c(&Payment::amount) > numeric("12.4999")), order_by(&Payment::id))
                .size() == 3);
    REQUIRE(storage.count<Payment>(where(c(&Payment::receipt) == std::vector<std::byte>{})) == 3);
    REQUIRE(storage.sum(&Payment::fee, where(c(&Payment::amount) == numeric("12.5"))) == numeric("0.0001"));
    REQUIRE(storage.avg(&Payment::amount, where(c(&Payment::amount) < numeric("100"))) ==
            numeric("-61728388.250061500000"));

    Payment changed = payments[1];
    changed.amount = numeric("1e-3");
    changed.signature = std::vector<std::byte>{std::byte(0xff)};
    storage.update(changed);
    const Payment updated = storage.get<Payment>(changed.id);
    REQUIRE(updated.amount.str() == "0.001");
    REQUIRE(updated.signature == changed.signature);
    storage.remove<Payment>(uuid("ffffffffffffffffffffffffffffffff"));
    REQUIRE(storage.count<Payment>() == 3);

    //  the check of the schema compares a numeric parameter
    bool caught = false;
    try {
        storage.insert(Payment{uuid("00000000-0000-0000-0000-000000000002"), numeric("-1e13"), std::nullopt, {}, {}});
    } catch (const pg_error &error) {
        caught = true;
        REQUIRE(error.code() == sqlstate::check_violation);
    }
    REQUIRE(caught);
    execTestSql(connectionString, "DROP TABLE psql_orm_payments");
}

namespace {
    template<class T>
    std::string arrayTypeOfTraits() {
        return std::string(type_traits<std::vector<T>>::sql_type_name) + " " +
               std::to_string(type_traits<std::vector<T>>::oid);
    }
    
    auto isTypeMismatch(std::string message) {
        return Catch::Matchers::Predicate<std::system_error>([message](const std::system_error &error) {
            return error.code() == orm_error_code::type_mismatch && std::string(error.what()) == message;
        });
    }
}

TEST_CASE("the array types are those of the server", "[integration]") {
    const std::string connectionString = testConnectionString();
    const auto serverArrayOf = [&connectionString](const std::string &elementType) {
        return execTestSql(connectionString,
                           "SELECT format_type(typarray, NULL) || ' ' || typarray FROM pg_type WHERE oid = '" +
                               elementType + "'::regtype");
    };
    REQUIRE(arrayTypeOfTraits<bool>() == serverArrayOf("boolean"));
    REQUIRE(arrayTypeOfTraits<std::vector<std::byte>>() == serverArrayOf("bytea"));
    REQUIRE(arrayTypeOfTraits<int16_t>() == serverArrayOf("smallint"));
    REQUIRE(arrayTypeOfTraits<int32_t>() == serverArrayOf("integer"));
    REQUIRE(arrayTypeOfTraits<int64_t>() == serverArrayOf("bigint"));
    REQUIRE(arrayTypeOfTraits<float>() == serverArrayOf("real"));
    REQUIRE(arrayTypeOfTraits<double>() == serverArrayOf("double precision"));
    REQUIRE(arrayTypeOfTraits<std::string>() == serverArrayOf("text"));
    REQUIRE(arrayTypeOfTraits<numeric>() == serverArrayOf("numeric"));
    REQUIRE(arrayTypeOfTraits<uuid>() == serverArrayOf("uuid"));
    REQUIRE(arrayTypeOfTraits<json<>>() == serverArrayOf("json"));
    REQUIRE(arrayTypeOfTraits<jsonb<>>() == serverArrayOf("jsonb"));
}

TEST_CASE("json, jsonb and arrays survive the round trip through a real server", "[integration]") {
    struct Document {
        int64_t id = 0;
        json<> raw;
        jsonb<> parsed;
        std::optional<jsonb<>> extra;
        std::vector<int32_t> ints;
        std::vector<std::optional<std::string>> texts;
        std::vector<bool> flags;
        std::vector<double> reals;
        std::vector<numeric> amounts;
        std::vector<uuid> ids;
        std::vector<jsonb<>> documents;
        std::vector<std::vector<std::byte>> blobs;
        std::optional<std::vector<int64_t>> maybe;
    };
    const std::string connectionString = testConnectionString();
    execTestSql(connectionString, "DROP TABLE IF EXISTS psql_orm_documents");
    auto storage = make_storage(
        connectionString,
        make_table<Document>("psql_orm_documents",
                             make_column("id", &Document::id, primary_key()),
                             make_column("raw", &Document::raw),
                             make_column("parsed", &Document::parsed, default_value(jsonb<>(R"({"it's": 1})"))),
                             make_column("extra", &Document::extra),
                             make_column("ints", &Document::ints, default_value(std::vector<int32_t>{1, -2})),
                             make_column("texts", &Document::texts),
                             make_column("flags", &Document::flags),
                             make_column("reals", &Document::reals),
                             make_column("amounts", &Document::amounts),
                             make_column("ids", &Document::ids),
                             make_column("documents", &Document::documents),
                             make_column("blobs", &Document::blobs),
                             make_column("maybe", &Document::maybe)));
    using results_t = std::map<std::string, sync_schema_result>;
    REQUIRE(storage.sync_schema() == results_t{{"psql_orm_documents", sync_schema_result::new_table_created}});
    REQUIRE(storage.sync_schema() == results_t{{"psql_orm_documents", sync_schema_result::already_in_sync}});
    REQUIRE(execTestSql(connectionString,
                        "SELECT string_agg(attname || ' ' || format_type(atttypid, atttypmod) || ' ' || "
                        "coalesce(pg_get_expr(adbin, adrelid), '-'), ', ' ORDER BY attnum) FROM pg_attribute "
                        "LEFT JOIN pg_attrdef ON adrelid = attrelid AND adnum = attnum "
                        "WHERE attrelid = 'psql_orm_documents'::regclass AND attnum > 0") ==
            "id bigint -, raw json -, parsed jsonb '{\"it''s\": 1}'::jsonb, extra jsonb -, "
            "ints integer[] '{1,-2}'::integer[], texts text[] -, flags boolean[] -, reals double precision[] -, "
            "amounts numeric[] -, ids uuid[] -, documents jsonb[] -, blobs bytea[] -, maybe bigint[] -");

    Document first;
    first.id = 1;
    first.raw = json<>(R"({"b": 1, "a": [1,2], "b": 2})");
    first.parsed = jsonb<>(R"({"b": 1, "a": [1,2], "b": 2})");
    first.extra = jsonb<>("null");
    first.ints = {1, 2, 3};
    first.texts = {std::string("a\"b"), std::nullopt, std::string("c d"), std::string("")};
    first.flags = {true, false};
    first.reals = {0.1, -1e300, std::numeric_limits<double>::infinity()};
    first.amounts = {numeric("12.50"), numeric("NaN")};
    first.ids = {uuid("a0eebc99-9c0b-4ef8-bb6d-6bb9bd380a11")};
    first.documents = {jsonb<>("[]"), jsonb<>(R"({"x": "y"})")};
    first.blobs = {{std::byte(0), std::byte(0xff)}, {}};
    first.maybe = std::vector<int64_t>{};
    Document second;
    second.id = 2;
    second.raw = json<>("[]");
    second.parsed = jsonb<>("{}");
    storage.insert(first);
    storage.insert(second);

    const Document stored = storage.get<Document>(1);
    REQUIRE(stored.raw.value() == R"({"b": 1, "a": [1,2], "b": 2})");
    //  jsonb is parsed: the last of duplicate keys, keys by length, then bytes
    REQUIRE(stored.parsed.value() == R"({"a": [1, 2], "b": 2})");
    REQUIRE(stored.extra == jsonb<>("null"));
    REQUIRE(stored.ints == first.ints);
    REQUIRE(stored.texts == first.texts);
    REQUIRE(stored.flags == first.flags);
    REQUIRE(stored.reals == first.reals);
    REQUIRE(stored.amounts.size() == 2);
    REQUIRE(stored.amounts[0].str() == "12.50");
    REQUIRE(stored.amounts[1].is_nan());
    REQUIRE(stored.ids == first.ids);
    REQUIRE(stored.documents == std::vector<jsonb<>>{jsonb<>("[]"), jsonb<>(R"({"x": "y"})")});
    REQUIRE(stored.blobs == first.blobs);
    REQUIRE(stored.maybe == std::vector<int64_t>{});
    const Document empty = storage.get<Document>(2);
    REQUIRE(empty.raw.value() == "[]");
    REQUIRE(empty.parsed.value() == "{}");
    REQUIRE_FALSE(empty.extra.has_value());
    REQUIRE(empty.ints.empty());
    REQUIRE_FALSE(empty.maybe.has_value());

    //  the server has the values, not text: what it prints of them
    //  MSVC does not take a raw string with \" in the arguments of a macro
    const std::string printed =
        R"({"b": 1, "a": [1,2], "b": 2} | {"a": [1, 2], "b": 2} | null | {1,2,3} | {"a\"b",NULL,"c d",""} | )"
        R"({t,f} | {0.1,-1e+300,Infinity} | {12.50,NaN} | {a0eebc99-9c0b-4ef8-bb6d-6bb9bd380a11} | )"
        R"({[],"{\"x\": \"y\"}"} | {"\\x00ff","\\x"} | {} | 0)";
    REQUIRE(execTestSql(connectionString,
                        "SELECT concat_ws(' | ', raw, parsed, extra, ints, texts, flags, reals, amounts, ids, "
                        "documents, blobs, maybe, cardinality(maybe)) FROM psql_orm_documents WHERE id = 1") ==
            printed);
    REQUIRE(execTestSql(connectionString,
                        "SELECT concat_ws(' | ', parsed, ints, texts, maybe IS NULL) FROM psql_orm_documents "
                        "WHERE id = 2") == "{} | {} | {} | t");

    //  values in conditions are parameters of their array and json types
    REQUIRE(storage.count<Document>(where(c(&Document::ints) == std::vector<int32_t>{1, 2, 3})) == 1);
    REQUIRE(storage.count<Document>(where(c(&Document::ints) == std::vector<int32_t>{})) == 1);
    REQUIRE(storage.count<Document>(where(c(&Document::parsed) == jsonb<>(R"({"b": 2, "a": [1, 2]})"))) == 1);
    REQUIRE(storage.count<Document>(where(c(&Document::texts) == std::vector<std::optional<std::string>>{
                                                                    std::string("a\"b"),
                                                                    std::nullopt,
                                                                    std::string("c d"),
                                                                    std::string("")})) == 1);

    Document changed = stored;
    changed.ints = {};
    changed.texts = {std::nullopt};
    changed.maybe = std::nullopt;
    storage.update(changed);
    const Document updated = storage.get<Document>(1);
    REQUIRE(updated.ints.empty());
    REQUIRE(updated.texts == std::vector<std::optional<std::string>>{std::nullopt});
    REQUIRE_FALSE(updated.maybe.has_value());

    //  a NULL element into an element type that is not nullable, an array of two dimensions
    execTestSql(connectionString, "UPDATE psql_orm_documents SET reals = '{1,NULL}' WHERE id = 2");
    REQUIRE_THROWS_MATCHES(storage.get<Document>(2),
                           std::system_error,
                           isTypeMismatch("double precision[]: NULL element received, the C++ element type is not "
                                          "nullable (use std::optional): Type of a result column does not match the "
                                          "C++ type"));
    execTestSql(connectionString, "UPDATE psql_orm_documents SET reals = '{}', ints = '{{1,2},{3,4}}' WHERE id = 2");
    REQUIRE_THROWS_MATCHES(storage.get<Document>(2),
                           std::system_error,
                           isTypeMismatch("integer[]: 2 dimensions received, one expected: Type of a result column "
                                          "does not match the C++ type"));
    execTestSql(connectionString, "DROP TABLE psql_orm_documents");
}

TEST_CASE("text[] is read from varchar[], char[] and name[]", "[integration]") {
    struct Lists {
        int32_t id = 0;
        std::vector<std::string> variable;
        std::vector<std::string> fixed;
        std::vector<std::string> identifiers;
    };
    const std::string connectionString = testConnectionString();
    execTestSql(connectionString, "DROP TABLE IF EXISTS psql_orm_lists");
    execTestSql(connectionString,
                "CREATE TABLE psql_orm_lists (id integer PRIMARY KEY, variable varchar(5)[] NOT NULL, "
                "fixed char(2)[] NOT NULL, identifiers name[] NOT NULL)");
    execTestSql(connectionString, "INSERT INTO psql_orm_lists VALUES (1, '{ab,c}', '{x}', '{pg_class}')");
    auto storage = make_storage(connectionString,
                                make_table<Lists>("psql_orm_lists",
                                                  make_column("id", &Lists::id, primary_key()),
                                                  make_column("variable", &Lists::variable),
                                                  make_column("fixed", &Lists::fixed),
                                                  make_column("identifiers", &Lists::identifiers)));
    const Lists lists = storage.get<Lists>(1);
    REQUIRE(lists.variable == std::vector<std::string>{"ab", "c"});
    REQUIRE(lists.fixed == std::vector<std::string>{"x "});
    REQUIRE(lists.identifiers == std::vector<std::string>{"pg_class"});
    //  a text[] parameter into varchar(5)[]: the server casts it and checks the length
    storage.update(Lists{1, {"de"}, {"yz"}, {"pg_type"}});
    REQUIRE(execTestSql(connectionString, "SELECT concat_ws(' ', variable, fixed, identifiers) FROM psql_orm_lists") ==
            "{de} {yz} {pg_type}");
    execTestSql(connectionString, "DROP TABLE psql_orm_lists");
}

namespace {
    enum class Status { open, closed };
    enum class StatusWithReview { open, review, closed };
    enum class NotAnEnum { value };

    struct Ticket {
        int64_t id = 0;
        Status status = Status::open;
        std::optional<Status> previous;
        std::vector<Status> history;
    };

    struct ReviewedTicket {
        int64_t id = 0;
        StatusWithReview status = StatusWithReview::open;
        std::optional<StatusWithReview> previous;
        std::vector<StatusWithReview> history;
    };

    auto makeTicketsStorage(const std::string &connectionString) {
        return make_storage(connectionString,
                            make_enum<Status>("psql_orm_status", {{Status::open, "open"}, {Status::closed, "closed"}}),
                            make_table<Ticket>("psql_orm_tickets",
                                               make_column("id", &Ticket::id, primary_key()),
                                               make_column("status", &Ticket::status, default_value(Status::open)),
                                               make_column("previous", &Ticket::previous),
                                               make_column("history", &Ticket::history)));
    }

    std::string labelsOf(const std::string &connectionString, const std::string &type) {
        return execTestSql(connectionString,
                           "SELECT coalesce(string_agg(enumlabel, ',' ORDER BY enumsortorder), '-') FROM pg_enum "
                           "WHERE enumtypid = to_regtype('" + type + "')");
    }
}

TEST_CASE("enums: sync_schema creates the type, values travel as their labels", "[integration]") {
    const std::string connectionString = testConnectionString();
    execTestSql(connectionString, "DROP TABLE IF EXISTS psql_orm_tickets");
    execTestSql(connectionString, "DROP TYPE IF EXISTS psql_orm_status");
    auto storage = makeTicketsStorage(connectionString);
    using results_t = std::map<std::string, sync_schema_result>;

    //  the storage connects before the type exists; the simulation creates nothing
    REQUIRE(storage.sync_schema_simulate() == results_t{{"psql_orm_tickets", sync_schema_result::new_table_created}});
    REQUIRE(execTestSql(connectionString, "SELECT to_regtype('psql_orm_status') IS NULL") == "t");
    REQUIRE(storage.sync_schema() == results_t{{"psql_orm_tickets", sync_schema_result::new_table_created}});
    REQUIRE(labelsOf(connectionString, "psql_orm_status") == "open,closed");
    REQUIRE(storage.sync_schema() == results_t{{"psql_orm_tickets", sync_schema_result::already_in_sync}});
    REQUIRE(execTestSql(connectionString,
                        "SELECT string_agg(attname || ' ' || format_type(atttypid, atttypmod) || ' ' || "
                        "coalesce(pg_get_expr(adbin, adrelid), '-'), ', ' ORDER BY attnum) FROM pg_attribute "
                        "LEFT JOIN pg_attrdef ON adrelid = attrelid AND adnum = attnum "
                        "WHERE attrelid = 'psql_orm_tickets'::regclass AND attnum > 0") ==
            "id bigint -, status psql_orm_status 'open'::psql_orm_status, previous psql_orm_status -, "
            "history psql_orm_status[] -");

    storage.insert(Ticket{1, Status::closed, Status::open, {Status::open, Status::closed}});
    storage.insert(Ticket{2, Status::open, std::nullopt, {}});
    const Ticket first = storage.get<Ticket>(1);
    REQUIRE(first.status == Status::closed);
    REQUIRE(first.previous == Status::open);
    REQUIRE(first.history == std::vector<Status>{Status::open, Status::closed});
    const Ticket second = storage.get<Ticket>(2);
    REQUIRE(second.status == Status::open);
    REQUIRE_FALSE(second.previous.has_value());
    REQUIRE(second.history.empty());
    REQUIRE(execTestSql(connectionString,
                        "SELECT string_agg(concat_ws(' ', status, previous, history), ', ' ORDER BY id) FROM "
                        "psql_orm_tickets") == "closed open {open,closed}, open {}");
    REQUIRE(storage.count<Ticket>(where(c(&Ticket::status) == Status::closed)) == 1);
    REQUIRE(storage.count<Ticket>(where(c(&Ticket::history) == std::vector<Status>{Status::open, Status::closed})) ==
            1);
    REQUIRE(storage.select(&Ticket::status, order_by(&Ticket::id)) == std::vector<Status>{Status::closed, Status::open});

    //  a label added in the middle, by a newer declaration of the same type
    auto newer = make_storage(
        connectionString,
        make_enum<StatusWithReview>("psql_orm_status",
                                    {{StatusWithReview::open, "open"},
                                     {StatusWithReview::review, "review"},
                                     {StatusWithReview::closed, "closed"}}),
        make_table<ReviewedTicket>("psql_orm_tickets",
                                   make_column("id", &ReviewedTicket::id, primary_key()),
                                   make_column("status", &ReviewedTicket::status, default_value(StatusWithReview::open)),
                                   make_column("previous", &ReviewedTicket::previous),
                                   make_column("history", &ReviewedTicket::history)));
    REQUIRE(newer.sync_schema() == results_t{{"psql_orm_tickets", sync_schema_result::already_in_sync}});
    REQUIRE(labelsOf(connectionString, "psql_orm_status") == "open,review,closed");
    newer.update(ReviewedTicket{2, StatusWithReview::review, StatusWithReview::open, {StatusWithReview::review}});
    REQUIRE(newer.get<ReviewedTicket>(2).history == std::vector<StatusWithReview>{StatusWithReview::review});

    //  the older declaration does not know the label
    REQUIRE_THROWS_MATCHES(storage.get<Ticket>(2),
                           std::system_error,
                           isTypeMismatch("enum \"psql_orm_status\": label \"review\" received, it is not declared: "
                                          "Type of a result column does not match the C++ type"));
    execTestSql(connectionString, "DROP TABLE psql_orm_tickets");
    execTestSql(connectionString, "DROP TYPE psql_orm_status");
}

TEST_CASE("enums: a type of the name that is not an enum fails sync_schema and changes nothing", "[integration]") {
    struct Holder {
        int64_t id = 0;
        NotAnEnum value = NotAnEnum::value;
    };
    const std::string connectionString = testConnectionString();
    execTestSql(connectionString, "DROP TABLE IF EXISTS psql_orm_holders");
    execTestSql(connectionString, "DROP TABLE IF EXISTS psql_orm_not_enum");
    execTestSql(connectionString, "CREATE TABLE psql_orm_not_enum (id integer)");
    auto storage = make_storage(connectionString,
                                make_enum<NotAnEnum>("psql_orm_not_enum", {{NotAnEnum::value, "value"}}),
                                make_table<Holder>("psql_orm_holders",
                                                   make_column("id", &Holder::id, primary_key()),
                                                   make_column("value", &Holder::value)));
    REQUIRE_THROWS_MATCHES(storage.sync_schema(),
                           std::system_error,
                           isTypeMismatch("type \"psql_orm_not_enum\" exists and is not an enum: Type of a result "
                                          "column does not match the C++ type"));
    REQUIRE(execTestSql(connectionString, "SELECT to_regclass('psql_orm_holders') IS NULL") == "t");
    REQUIRE(storage.transaction_status() == PQTRANS_IDLE);
    execTestSql(connectionString, "DROP TABLE psql_orm_not_enum");
}

namespace {
    //  the type of your own of README.md: an extension type, its OID looked up when the storage connects
    struct Email {
        std::string address;
    };
}

namespace psql_orm {
    template<>
    struct type_traits<Email, void> {
        static constexpr std::string_view sql_type_name = "citext";
        static constexpr Oid oid = 0;

        static std::string to_binary(const Email &value) {
            return value.address;
        }

        static Email from_binary(std::string_view data) {
            return Email{std::string(data)};
        }

        static std::string to_literal(const Email &value) {
            return value.address;
        }
    };
}

TEST_CASE("a type of your own without a fixed OID: citext", "[integration]") {
    struct Contact {
        int64_t id = 0;
        Email email;
        std::vector<Email> aliases;
    };
    const std::string connectionString = testConnectionString();
    if (execTestSql(connectionString, "SELECT count(*) FROM pg_available_extensions WHERE name = 'citext'") == "0") {
        SKIP("the server has no citext");
    }
    execTestSql(connectionString, "CREATE EXTENSION IF NOT EXISTS citext");
    execTestSql(connectionString, "DROP TABLE IF EXISTS psql_orm_contacts");
    auto storage = make_storage(connectionString,
                                make_table<Contact>("psql_orm_contacts",
                                                    make_column("id", &Contact::id, primary_key()),
                                                    make_column("email", &Contact::email, default_value(Email{"-"})),
                                                    make_column("aliases", &Contact::aliases)));
    using results_t = std::map<std::string, sync_schema_result>;
    REQUIRE(storage.sync_schema() == results_t{{"psql_orm_contacts", sync_schema_result::new_table_created}});
    REQUIRE(storage.sync_schema() == results_t{{"psql_orm_contacts", sync_schema_result::already_in_sync}});
    REQUIRE(execTestSql(connectionString,
                        "SELECT string_agg(attname || ' ' || format_type(atttypid, atttypmod) || ' ' || "
                        "coalesce(pg_get_expr(adbin, adrelid), '-'), ', ' ORDER BY attnum) FROM pg_attribute "
                        "LEFT JOIN pg_attrdef ON adrelid = attrelid AND adnum = attnum "
                        "WHERE attrelid = 'psql_orm_contacts'::regclass AND attnum > 0") ==
            "id bigint -, email citext '-'::citext, aliases citext[] -");
    storage.insert(Contact{1, Email{"Ann@Example.com"}, {Email{"ANN@x.org"}, Email{"a@y"}}});
    //  compared as citext: without case
    const std::vector<Contact> found = storage.get_all<Contact>(where(c(&Contact::email) == Email{"ann@example.COM"}));
    REQUIRE(found.size() == 1);
    REQUIRE(found[0].email.address == "Ann@Example.com");
    REQUIRE(found[0].aliases.size() == 2);
    REQUIRE(found[0].aliases[0].address == "ANN@x.org");
    REQUIRE(storage.count<Contact>(where(c(&Contact::aliases) == std::vector<Email>{Email{"ann@X.ORG"}, Email{"A@Y"}})) ==
            1);
    execTestSql(connectionString, "DROP TABLE psql_orm_contacts");
}
