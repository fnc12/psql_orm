#include <catch2/catch_all.hpp>

#include <chrono>
#include <cmath>  //  std::isnan, std::signbit
#include <cstddef>  //  std::byte
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <string>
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

TEST_CASE("date, time, timestamp, timestamptz and interval survive the round trip through a real server",
          "[integration]") {
    struct Event {
        int32_t id = 0;
        date day;
        psql_orm::time starts;
        timestamp local;
        timestamptz moment;
        interval length;
        std::optional<timestamptz> finished;
    };
    const std::string connectionString = testConnectionString();
    execTestSql(connectionString, "DROP TABLE IF EXISTS psql_orm_events");
    //  the binary format and the literals do not depend on the settings of the session
    const std::string otherSettings =
        connectionString + " options='-c TimeZone=Asia/Almaty -c DateStyle=SQL,DMY -c IntervalStyle=sql_standard'";
    auto storage = make_storage(
        otherSettings,
        make_table<Event>(
            "psql_orm_events",
            make_column("id", &Event::id, primary_key()),
            make_column("day",
                        &Event::day,
                        default_value(date(2026, 12, 19)),
                        check(c(&Event::day) > date(-99, 1, 1))),
            make_column("starts", &Event::starts, default_value(psql_orm::time(9, 30, 0))),
            make_column("local", &Event::local, default_value(timestamp::infinity())),
            make_column("moment",
                        &Event::moment,
                        default_value(timestamptz(std::chrono::microseconds(1797657072345678)))),
            make_column("length", &Event::length, default_value(interval{-1, 2, -91800000001})),
            make_column("finished", &Event::finished)));
    using results_t = std::map<std::string, sync_schema_result>;
    REQUIRE(storage.sync_schema() == results_t{{"psql_orm_events", sync_schema_result::new_table_created}});
    REQUIRE(storage.sync_schema() == results_t{{"psql_orm_events", sync_schema_result::already_in_sync}});
    REQUIRE(execTestSql(connectionString,
                        "SET TimeZone = 'UTC'; SELECT string_agg(attname || ' ' || format_type(atttypid, atttypmod) "
                        "|| ' ' || coalesce(pg_get_expr(adbin, adrelid), '-'), ', ' ORDER BY attnum) FROM "
                        "pg_attribute LEFT JOIN pg_attrdef ON adrelid = attrelid AND adnum = attnum "
                        "WHERE attrelid = 'psql_orm_events'::regclass AND attnum > 0") ==
            "id integer -, day date '2026-12-19'::date, starts time without time zone '09:30:00'::time without "
            "time zone, local timestamp without time zone 'infinity'::timestamp without time zone, moment "
            "timestamp with time zone '2026-12-19 05:11:12.345678+00'::timestamp with time zone, length interval "
            "'-1 mons +2 days -25:30:00.000001'::interval, finished timestamp with time zone -");

    const std::vector<Event> events{
        {1,
         date(2026, 12, 19),
         psql_orm::time(10, 11, 12, 345678),
         timestamp(date(2026, 12, 19), psql_orm::time(10, 11, 12, 345678)),
         timestamptz(std::chrono::microseconds(1797657072345678)),
         interval{14, 3, 14706500000},
         std::nullopt},
        {2,
         date(-43, 3, 15),
         psql_orm::time(24, 0, 0),
         timestamp(date(-4713, 11, 24), psql_orm::time()),
         timestamptz(std::chrono::microseconds(-63517780800000000)),
         interval{0, -1, 3600000000},
         timestamptz::max()},
        {3,
         date::infinity(),
         psql_orm::time(),
         timestamp(date(294276, 12, 31), psql_orm::time(23, 59, 59, 999999)),
         timestamptz::min(),
         interval{0, 0, -1},
         timestamptz()},
        {4,
         date(5874897, 12, 31),
         psql_orm::time(0, 0, 0, 1),
         timestamp::minus_infinity(),
         timestamptz(std::chrono::microseconds(-1)),
         interval{},
         timestamptz(std::chrono::microseconds(1))},
    };
    for (const Event &event: events) {
        storage.insert(event);
    }
    for (const Event &event: events) {
        INFO(event.id);
        const Event stored = storage.get<Event>(event.id);
        REQUIRE(stored.day == event.day);
        REQUIRE(stored.starts == event.starts);
        REQUIRE(stored.local == event.local);
        REQUIRE(stored.moment == event.moment);
        REQUIRE(stored.length == event.length);
        REQUIRE(stored.finished == event.finished);
    }

    //  the server stored the values, not their text: compare with what it prints itself, and str() with that
    const std::string printed = "SET DateStyle = ISO; SET IntervalStyle = postgres; SET TimeZone = 'UTC'; "
                                "SELECT concat_ws(',', day, starts, local, moment, length, finished) FROM "
                                "psql_orm_events WHERE id = ";
    REQUIRE(execTestSql(connectionString, printed + "1") ==
            "2026-12-19,10:11:12.345678,2026-12-19 10:11:12.345678,2026-12-19 05:11:12.345678+00,"
            "1 year 2 mons 3 days 04:05:06.5");
    REQUIRE(execTestSql(connectionString, printed + "2") ==
            "0044-03-15 BC,24:00:00,4714-11-24 00:00:00 BC,0044-03-15 12:00:00+00 BC,-1 days +01:00:00,infinity");
    REQUIRE(execTestSql(connectionString, printed + "3") ==
            "infinity,00:00:00,294276-12-31 23:59:59.999999,-infinity,-00:00:00.000001,1970-01-01 00:00:00+00");
    REQUIRE(execTestSql(connectionString, printed + "4") ==
            "5874897-12-31,00:00:00.000001,-infinity,1969-12-31 23:59:59.999999+00,00:00:00,"
            "1970-01-01 00:00:00.000001+00");
    for (const Event &event: events) {
        INFO(event.id);
        REQUIRE(execTestSql(connectionString,
                            "SET DateStyle = ISO; SET IntervalStyle = postgres; SELECT concat_ws(',', day, starts, "
                            "local, length) FROM psql_orm_events WHERE id = " +
                                std::to_string(event.id)) == event.day.str() + "," + event.starts.str() + "," +
                                                                 event.local.str() + "," + event.length.str());
    }

    //  values in conditions are parameters of their type; the defaults are the constants of the schema
    REQUIRE(storage.count<Event>(where(c(&Event::day) < date::infinity())) == 3);
    REQUIRE(storage.count<Event>(where(c(&Event::moment) > timestamptz())) == 1);
    REQUIRE(storage.count<Event>(where(c(&Event::length) == interval{0, 0, 3600000000 - 86400000000})) == 1);
    REQUIRE(storage.min(&Event::day) == date(-43, 3, 15));
    REQUIRE(storage.max(&Event::local) == timestamp(date(294276, 12, 31), psql_orm::time(23, 59, 59, 999999)));
    REQUIRE(storage.select(&Event::finished, where(c(&Event::id) == 2)) ==
            std::vector<std::optional<timestamptz>>{timestamptz::max()});
    execTestSql(connectionString, "INSERT INTO psql_orm_events (id) VALUES (5)");
    const Event defaults = storage.get<Event>(5);
    REQUIRE(defaults.day == date(2026, 12, 19));
    REQUIRE(defaults.starts == psql_orm::time(9, 30, 0));
    REQUIRE(defaults.local == timestamp::infinity());
    REQUIRE(defaults.moment == timestamptz(std::chrono::microseconds(1797657072345678)));
    REQUIRE(defaults.length == interval{-1, 2, -91800000001});

    //  the check of the schema compares a date parameter
    bool caught = false;
    try {
        storage.insert(Event{6, date(-200, 1, 1), {}, {}, {}, {}, std::nullopt});
    } catch (const pg_error &error) {
        caught = true;
        REQUIRE(error.code() == sqlstate::check_violation);
    }
    REQUIRE(caught);
    execTestSql(connectionString, "DROP TABLE psql_orm_events");
}

TEST_CASE("a timestamptz the server keeps beyond the microseconds since 1970 is invalid_timestamp",
          "[integration]") {
    struct Moment {
        int32_t id = 0;
        timestamptz at;
    };
    const std::string connectionString = testConnectionString();
    execTestSql(connectionString, "DROP TABLE IF EXISTS psql_orm_moments");
    execTestSql(connectionString, "CREATE TABLE psql_orm_moments (id integer PRIMARY KEY, at timestamptz NOT NULL)");
    execTestSql(connectionString, "INSERT INTO psql_orm_moments VALUES (1, '294276-12-31 23:59:59.999999+00')");
    auto storage = make_storage(connectionString,
                                make_table<Moment>("psql_orm_moments",
                                                   make_column("id", &Moment::id, primary_key()),
                                                   make_column("at", &Moment::at)));
    REQUIRE_THROWS_MATCHES(storage.get<Moment>(1),
                           std::system_error,
                           Catch::Matchers::Predicate<std::system_error>([](const std::system_error &error) {
                               return error.code() == orm_error_code::invalid_timestamp &&
                                   std::string(error.what()) == "294276-12-31 23:59:59.999999+00 does not fit "
                                                                "timestamptz: Not a timestamp PostgreSQL keeps";
                           }));
    execTestSql(connectionString, "DROP TABLE psql_orm_moments");
}
