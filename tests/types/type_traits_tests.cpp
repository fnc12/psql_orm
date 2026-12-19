#include <catch2/catch_all.hpp>

#include <chrono>
#include <cmath>  //  std::isnan, std::signbit
#include <cstddef>  //  std::byte, std::size_t
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "psql_orm.hpp"
#include "../tests_common.hpp"

using psql_orm::type_traits;
using psql_orm::orm_error_code;

namespace {
    template<class T>
    T roundTrip(const T &value) {
        return type_traits<T>::from_binary(type_traits<T>::to_binary(value));
    }
    
    //  the bytes in hexadecimal, as encode(numeric_send(...), 'hex') shows them on the server
    std::string hexOf(std::string_view bytes) {
        constexpr std::string_view digits = "0123456789abcdef";
        std::string result;
        for (const char byte: bytes) {
            result.push_back(digits[static_cast<unsigned char>(byte) >> 4]);
            result.push_back(digits[static_cast<unsigned char>(byte) & 0x0F]);
        }
        return result;
    }
    
    std::string fromHex(std::string_view hex) {
        std::string result;
        for (std::size_t index = 0; index + 1 < hex.size(); index += 2) {
            result.push_back(char(std::stoi(std::string(hex.substr(index, 2)), nullptr, 16)));
        }
        return result;
    }
    
    auto isTypeMismatch(std::string message) {
        return Catch::Matchers::Predicate<std::system_error>([message](const std::system_error &error) {
            return error.code() == orm_error_code::type_mismatch && std::string(error.what()) == message;
        });
    }
}

TEST_CASE("type_traits: names and OIDs of D8") {
    REQUIRE(type_traits<bool>::sql_type_name == "boolean");
    REQUIRE(type_traits<bool>::oid == 16);
    REQUIRE(type_traits<std::int16_t>::sql_type_name == "smallint");
    REQUIRE(type_traits<std::int16_t>::oid == 21);
    REQUIRE(type_traits<std::int32_t>::sql_type_name == "integer");
    REQUIRE(type_traits<std::int32_t>::oid == 23);
    REQUIRE(type_traits<std::int64_t>::sql_type_name == "bigint");
    REQUIRE(type_traits<std::int64_t>::oid == 20);
    REQUIRE(type_traits<long long>::oid == 20);
    REQUIRE(type_traits<float>::sql_type_name == "real");
    REQUIRE(type_traits<float>::oid == 700);
    REQUIRE(type_traits<double>::sql_type_name == "double precision");
    REQUIRE(type_traits<double>::oid == 701);
    REQUIRE(type_traits<std::string>::sql_type_name == "text");
    REQUIRE(type_traits<std::string>::oid == 25);
    REQUIRE(type_traits<std::vector<std::byte>>::sql_type_name == "bytea");
    REQUIRE(type_traits<std::vector<std::byte>>::oid == 17);
    REQUIRE(type_traits<psql_orm::numeric>::sql_type_name == "numeric");
    REQUIRE(type_traits<psql_orm::numeric>::oid == 1700);
    REQUIRE(type_traits<psql_orm::uuid>::sql_type_name == "uuid");
    REQUIRE(type_traits<psql_orm::uuid>::oid == 2950);
    REQUIRE(type_traits<psql_orm::date>::sql_type_name == "date");
    REQUIRE(type_traits<psql_orm::date>::oid == 1082);
    REQUIRE(type_traits<psql_orm::time>::sql_type_name == "time without time zone");
    REQUIRE(type_traits<psql_orm::time>::oid == 1083);
    REQUIRE(type_traits<psql_orm::timestamp>::sql_type_name == "timestamp without time zone");
    REQUIRE(type_traits<psql_orm::timestamp>::oid == 1114);
    REQUIRE(type_traits<psql_orm::timestamptz>::sql_type_name == "timestamp with time zone");
    REQUIRE(type_traits<psql_orm::timestamptz>::oid == 1184);
    REQUIRE(type_traits<psql_orm::interval>::sql_type_name == "interval");
    REQUIRE(type_traits<psql_orm::interval>::oid == 1186);
}

TEST_CASE("type_traits: binary form of bool") {
    REQUIRE(type_traits<bool>::to_binary(true) == binary("\1"));
    REQUIRE(type_traits<bool>::to_binary(false) == binary("\0"));
    REQUIRE(type_traits<bool>::from_binary(binary("\1")));
    REQUIRE_FALSE(type_traits<bool>::from_binary(binary("\0")));
    REQUIRE_THROWS_MATCHES(type_traits<bool>::from_binary(binary("\0\1")),
                           std::system_error,
                           isTypeMismatch("boolean: 2 bytes received, 1 expected: "
                                          "Type of a result column does not match the C++ type"));
}

TEST_CASE("type_traits: binary form of integers is big-endian two's complement") {
    REQUIRE(type_traits<std::int16_t>::to_binary(1) == binary("\0\1"));
    REQUIRE(type_traits<std::int16_t>::to_binary(-2) == binary("\xff\xfe"));
    REQUIRE(type_traits<std::int16_t>::to_binary(std::numeric_limits<std::int16_t>::min()) == binary("\x80\0"));
    REQUIRE(type_traits<std::int32_t>::to_binary(1) == binary("\0\0\0\1"));
    REQUIRE(type_traits<std::int32_t>::to_binary(0x12345678) == binary("\x12\x34\x56\x78"));
    REQUIRE(type_traits<std::int32_t>::to_binary(-1) == binary("\xff\xff\xff\xff"));
    REQUIRE(type_traits<std::int64_t>::to_binary(1) == binary("\0\0\0\0\0\0\0\1"));
    REQUIRE(type_traits<std::int64_t>::to_binary(std::numeric_limits<std::int64_t>::min()) ==
            binary("\x80\0\0\0\0\0\0\0"));
    REQUIRE(type_traits<std::int64_t>::to_binary(0x0102030405060708) == binary("\1\2\3\4\5\6\7\x08"));
    
    REQUIRE(type_traits<std::int16_t>::from_binary(binary("\xff\xfe")) == -2);
    REQUIRE(type_traits<std::int32_t>::from_binary(binary("\x12\x34\x56\x78")) == 0x12345678);
    REQUIRE(type_traits<std::int64_t>::from_binary(binary("\x80\0\0\0\0\0\0\0")) ==
            std::numeric_limits<std::int64_t>::min());
    
    REQUIRE(roundTrip<std::int16_t>(std::numeric_limits<std::int16_t>::max()) ==
            std::numeric_limits<std::int16_t>::max());
    REQUIRE(roundTrip<std::int32_t>(std::numeric_limits<std::int32_t>::min()) ==
            std::numeric_limits<std::int32_t>::min());
    REQUIRE(roundTrip<std::int64_t>(std::numeric_limits<std::int64_t>::max()) ==
            std::numeric_limits<std::int64_t>::max());
    REQUIRE(roundTrip<std::int64_t>(-1234567890123) == -1234567890123);
    
    REQUIRE_THROWS_MATCHES(type_traits<std::int32_t>::from_binary(binary("\0\0\0\0\0\0\0\1")),
                           std::system_error,
                           isTypeMismatch("integer: 8 bytes received, 4 expected: "
                                          "Type of a result column does not match the C++ type"));
    REQUIRE_THROWS_MATCHES(type_traits<std::int64_t>::from_binary(binary("\0\1")),
                           std::system_error,
                           isTypeMismatch("bigint: 2 bytes received, 8 expected: "
                                          "Type of a result column does not match the C++ type"));
}

TEST_CASE("type_traits: binary form of float and double is IEEE 754, big-endian") {
    REQUIRE(type_traits<float>::to_binary(1.0f) == binary("\x3f\x80\0\0"));
    REQUIRE(type_traits<float>::to_binary(-2.5f) == binary("\xc0\x20\0\0"));
    REQUIRE(type_traits<float>::to_binary(-0.0f) == binary("\x80\0\0\0"));
    REQUIRE(type_traits<float>::to_binary(std::numeric_limits<float>::infinity()) == binary("\x7f\x80\0\0"));
    REQUIRE(type_traits<double>::to_binary(1.0) == binary("\x3f\xf0\0\0\0\0\0\0"));
    REQUIRE(type_traits<double>::to_binary(0.1) == binary("\x3f\xb9\x99\x99\x99\x99\x99\x9a"));
    REQUIRE(type_traits<double>::to_binary(-std::numeric_limits<double>::infinity()) ==
            binary("\xff\xf0\0\0\0\0\0\0"));
    
    REQUIRE(type_traits<float>::from_binary(binary("\xc0\x20\0\0")) == -2.5f);
    REQUIRE(type_traits<double>::from_binary(binary("\x3f\xb9\x99\x99\x99\x99\x99\x9a")) == 0.1);
    REQUIRE(std::signbit(roundTrip(-0.0)));
    REQUIRE(roundTrip(std::numeric_limits<double>::denorm_min()) == std::numeric_limits<double>::denorm_min());
    REQUIRE(roundTrip(std::numeric_limits<float>::max()) == std::numeric_limits<float>::max());
    REQUIRE(std::isnan(roundTrip(std::numeric_limits<double>::quiet_NaN())));
    REQUIRE(std::isnan(roundTrip(std::numeric_limits<float>::quiet_NaN())));
    
    REQUIRE_THROWS_MATCHES(type_traits<double>::from_binary(binary("\x3f\x80\0\0")),
                           std::system_error,
                           isTypeMismatch("double precision: 4 bytes received, 8 expected: "
                                          "Type of a result column does not match the C++ type"));
}

TEST_CASE("type_traits: binary form of text is its bytes") {
    REQUIRE(type_traits<std::string>::to_binary("Hello") == "Hello");
    REQUIRE(type_traits<std::string>::to_binary("") == "");
    REQUIRE(type_traits<std::string>::to_binary("it's \\ \"q\"") == "it's \\ \"q\"");
    REQUIRE(type_traits<std::string>::from_binary("Привет") == "Привет");
    REQUIRE(type_traits<std::string>::accepts(25));
    REQUIRE(type_traits<std::string>::accepts(1043));
    REQUIRE(type_traits<std::string>::accepts(1042));
    REQUIRE(type_traits<std::string>::accepts(19));
    REQUIRE_FALSE(type_traits<std::string>::accepts(23));
    REQUIRE_FALSE(type_traits<std::string>::accepts(17));
}

TEST_CASE("parameters: OIDs, binary values and NULL") {
    psql_orm::internal::parameters values;
    values.add(std::int32_t(7));
    values.add(std::string("x"));
    values.add(std::optional<std::int64_t>());
    values.add(std::optional<std::string>("y"));
    values.add(true);
    REQUIRE(values.size() == 5);
    REQUIRE(values.oids() == std::vector<Oid>{23, 25, 20, 25, 16});
    REQUIRE(values.value(0) == binary("\0\0\0\7"));
    REQUIRE(values.value(1) == "x");
    REQUIRE(values.is_null(2));
    REQUIRE_FALSE(values.is_null(3));
    REQUIRE(values.value(3) == "y");
    REQUIRE(values.value(4) == binary("\1"));
}

TEST_CASE("type_traits: binary form of bytea is the bytes") {
    using bytes = std::vector<std::byte>;
    const bytes value{std::byte(0), std::byte(0x5c), std::byte(0xff), std::byte(0x27)};
    REQUIRE(type_traits<bytes>::to_binary(value) == binary("\0\\\xff'"));
    REQUIRE(type_traits<bytes>::to_binary(bytes()) == "");
    REQUIRE(type_traits<bytes>::from_binary(binary("\0\\\xff'")) == value);
    REQUIRE(type_traits<bytes>::from_binary("").empty());
    bytes all;
    for (int byte = 0; byte < 256; ++byte) {
        all.push_back(std::byte(byte));
    }
    REQUIRE(roundTrip(all) == all);
}

TEST_CASE("type_traits: binary form of numeric is what numeric_send gives") {
    using psql_orm::numeric;
    //  the hex of encode(numeric_send(text::numeric), 'hex') on PostgreSQL 17 for each text
    const std::vector<std::pair<std::string, std::string>> sent{
        {"0", "0000000000000000"},
        {"0.00", "0000000000000002"},
        {"12.50", "0002000000000002000c1388"},
        {"-12.50", "0002000040000002000c1388"},
        {"1", "00010000000000000001"},
        {"10000", "00010001000000000001"},
        {"123456789.000123", "0005000200000006000109291a85000108fc"},
        {"0.0001", "0001ffff000000040001"},
        {"0.00012", "0002ffff00000005000107d0"},
        {"-0.5", "0001ffff400000011388"},
        {"15.0", "0001000000000001000f"},
        {"7.10", "0002000000000002000703e8"},
        {"99999999999999999999.99999", "0007000400000005270f270f270f270f270f270f2328"},
        {"NaN", "00000000c0000000"},
    };
    for (const auto &pair: sent) {
        INFO(pair.first);
        REQUIRE(hexOf(type_traits<numeric>::to_binary(numeric(pair.first))) == pair.second);
        REQUIRE(type_traits<numeric>::from_binary(fromHex(pair.second)).str() == pair.first);
    }
    //  the server sends a scale with the infinities and ignores it on the way in
    REQUIRE(type_traits<numeric>::from_binary(fromHex("00000000d0000020")).str() == "Infinity");
    REQUIRE(type_traits<numeric>::from_binary(fromHex("00000000f0000020")).str() == "-Infinity");
    REQUIRE(hexOf(type_traits<numeric>::to_binary(numeric("Infinity"))) == "00000000d0000000");
    REQUIRE(hexOf(type_traits<numeric>::to_binary(numeric("-Infinity"))) == "00000000f0000000");
    //  digits past those sent are zeros: 1 with weight 2 and scale 3
    REQUIRE(type_traits<numeric>::from_binary(fromHex("00010002000000030001")).str() == "100000000.000");
    
    const std::string huge = "9" + std::string(131071, '0') + "." + std::string(16382, '0') + "1";
    REQUIRE(roundTrip(numeric(huge)).str() == huge);
    
    REQUIRE_THROWS_MATCHES(type_traits<numeric>::from_binary(fromHex("000100000000")),
                           std::system_error,
                           isTypeMismatch("numeric: 6 bytes received, at least 8 expected: "
                                          "Type of a result column does not match the C++ type"));
    REQUIRE_THROWS_MATCHES(type_traits<numeric>::from_binary(fromHex("0002000000000000000c")),
                           std::system_error,
                           isTypeMismatch("numeric: 10 bytes received, 12 expected: "
                                          "Type of a result column does not match the C++ type"));
    REQUIRE_THROWS_MATCHES(type_traits<numeric>::from_binary(fromHex("0000000012340000")),
                           std::system_error,
                           isTypeMismatch("numeric: sign 4660 is not known: "
                                          "Type of a result column does not match the C++ type"));
    REQUIRE_THROWS_MATCHES(type_traits<numeric>::from_binary(fromHex("00010000000000002710")),
                           std::system_error,
                           isTypeMismatch("numeric: digit 10000 is not below 10000: "
                                          "Type of a result column does not match the C++ type"));
}

TEST_CASE("type_traits: binary form of uuid is its 16 bytes") {
    using psql_orm::uuid;
    const uuid value("a0eebc99-9c0b-4ef8-bb6d-6bb9bd380a11");
    //  encode(uuid_send(...), 'hex') on the server
    REQUIRE(hexOf(type_traits<uuid>::to_binary(value)) == "a0eebc999c0b4ef8bb6d6bb9bd380a11");
    REQUIRE(type_traits<uuid>::from_binary(fromHex("a0eebc999c0b4ef8bb6d6bb9bd380a11")) == value);
    REQUIRE(roundTrip(uuid()) == uuid());
    REQUIRE_THROWS_MATCHES(type_traits<uuid>::from_binary(fromHex("a0eebc99")),
                           std::system_error,
                           isTypeMismatch("uuid: 4 bytes received, 16 expected: "
                                          "Type of a result column does not match the C++ type"));
}

TEST_CASE("type_traits: binary forms of date, time and timestamp are what the server sends") {
    using psql_orm::date;
    using psql_orm::timestamp;
    //  encode(date_send(...), 'hex'), time_send and timestamp_send on PostgreSQL 17
    REQUIRE(hexOf(type_traits<date>::to_binary(date(2026, 12, 19))) == "00002679");
    REQUIRE(hexOf(type_traits<date>::to_binary(date(1970, 1, 1))) == "ffffd533");
    REQUIRE(hexOf(type_traits<date>::to_binary(date(-43, 3, 15))) == "fff49d7b");
    REQUIRE(hexOf(type_traits<date>::to_binary(date::infinity())) == "7fffffff");
    REQUIRE(hexOf(type_traits<date>::to_binary(date::minus_infinity())) == "80000000");
    REQUIRE(type_traits<date>::from_binary(fromHex("7fda970c")) == date(5874897, 12, 31));
    REQUIRE(type_traits<date>::from_binary(fromHex("ffffffff")) == date(1999, 12, 31));
    REQUIRE(type_traits<date>::from_binary(fromHex("80000000")) == date::minus_infinity());

    REQUIRE(hexOf(type_traits<psql_orm::time>::to_binary(psql_orm::time(12, 34, 56, 500000))) ==
            "0000000a8be1bd20");
    REQUIRE(hexOf(type_traits<psql_orm::time>::to_binary(psql_orm::time(24, 0, 0))) == "000000141dd76000");
    REQUIRE(type_traits<psql_orm::time>::from_binary(fromHex("000000141dd75fff")) ==
            psql_orm::time(23, 59, 59, 999999));
    REQUIRE(type_traits<psql_orm::time>::from_binary(fromHex("0000000000000000")) == psql_orm::time());

    REQUIRE(hexOf(type_traits<timestamp>::to_binary(
                timestamp(date(2026, 12, 19), psql_orm::time(10, 11, 12, 345678)))) == "000305f89ce3f64e");
    REQUIRE(hexOf(type_traits<timestamp>::to_binary(timestamp())) == "fffca2fec4c82000");
    REQUIRE(hexOf(type_traits<timestamp>::to_binary(timestamp::infinity())) == "7fffffffffffffff");
    REQUIRE(type_traits<timestamp>::from_binary(fromHex("ff1af9e8fb46d000")) ==
            timestamp(date(-43, 3, 15), psql_orm::time(12, 0, 0)));
    REQUIRE(type_traits<timestamp>::from_binary(fromHex("8000000000000000")) == timestamp::minus_infinity());

    REQUIRE_THROWS_MATCHES(type_traits<date>::from_binary(fromHex("00002679ff")),
                           std::system_error,
                           isTypeMismatch("date: 5 bytes received, 4 expected: "
                                          "Type of a result column does not match the C++ type"));
    REQUIRE_THROWS_MATCHES(type_traits<psql_orm::time>::from_binary(fromHex("00002679")),
                           std::system_error,
                           isTypeMismatch("time without time zone: 4 bytes received, 8 expected: "
                                          "Type of a result column does not match the C++ type"));
    REQUIRE_THROWS_MATCHES(type_traits<timestamp>::from_binary(fromHex("00")),
                           std::system_error,
                           isTypeMismatch("timestamp without time zone: 1 bytes received, 8 expected: "
                                          "Type of a result column does not match the C++ type"));
}

TEST_CASE("type_traits: binary form of timestamptz is UTC since 2000, its infinities max() and min()") {
    using psql_orm::timestamptz;
    using std::chrono::microseconds;
    //  timestamptz_send on PostgreSQL 17 of '2026-12-19 10:11:12.345678+05'
    const timestamptz moment(microseconds(1797657072345678));
    REQUIRE(hexOf(type_traits<timestamptz>::to_binary(moment)) == "000305f46c01c24e");
    REQUIRE(type_traits<timestamptz>::from_binary(fromHex("000305f46c01c24e")) == moment);
    REQUIRE(hexOf(type_traits<timestamptz>::to_binary(timestamptz())) == "fffca2fec4c82000");
    REQUIRE(type_traits<timestamptz>::from_binary(fromHex("0000000000000000")) ==
            timestamptz(microseconds(946684800000000)));
    REQUIRE(hexOf(type_traits<timestamptz>::to_binary(timestamptz::max())) == "7fffffffffffffff");
    REQUIRE(hexOf(type_traits<timestamptz>::to_binary(timestamptz::min())) == "8000000000000000");
    REQUIRE(type_traits<timestamptz>::from_binary(fromHex("7fffffffffffffff")) == timestamptz::max());
    REQUIRE(type_traits<timestamptz>::from_binary(fromHex("8000000000000000")) == timestamptz::min());
    REQUIRE(roundTrip(timestamptz(microseconds(-1))) == timestamptz(microseconds(-1)));

    //  every later time_point is a timestamp the server keeps (294247-01-10 04:00:54.775806 UTC)
    REQUIRE(hexOf(type_traits<timestamptz>::to_binary(timestamptz::max() - microseconds(1))) == "7ffca2fec4c81ffe");

    //  what the server does not keep, and what it keeps beyond the microseconds since 1970 in int64
    const auto isInvalidTimestamp = [](std::string message) {
        return Catch::Matchers::Predicate<std::system_error>([message](const std::system_error &error) {
            return error.code() == orm_error_code::invalid_timestamp && std::string(error.what()) == message;
        });
    };
    REQUIRE_THROWS_MATCHES(type_traits<timestamptz>::to_binary(timestamptz::min() + microseconds(1)),
                           std::system_error,
                           isInvalidTimestamp("-9223372036854775807 microseconds since 1970-01-01 UTC: "
                                              "Not a timestamp PostgreSQL keeps"));
    REQUIRE_THROWS_MATCHES(type_traits<timestamptz>::from_binary(fromHex("7fffff5bb3b29fff")),
                           std::system_error,
                           isInvalidTimestamp("294276-12-31 23:59:59.999999+00 does not fit timestamptz: "
                                              "Not a timestamp PostgreSQL keeps"));
    REQUIRE_THROWS_MATCHES(type_traits<timestamptz>::from_binary(fromHex("0000")),
                           std::system_error,
                           isTypeMismatch("timestamp with time zone: 2 bytes received, 8 expected: "
                                          "Type of a result column does not match the C++ type"));
}

TEST_CASE("type_traits: binary form of interval is microseconds, days, months") {
    using psql_orm::interval;
    //  encode(interval_send(...), 'hex') on PostgreSQL 17
    REQUIRE(hexOf(type_traits<interval>::to_binary(interval{14, 3, 14706500000})) ==
            "000000036c9361a0000000030000000e");
    REQUIRE(hexOf(type_traits<interval>::to_binary(interval{-1, 2, 1000000})) == "00000000000f424000000002ffffffff");
    REQUIRE(hexOf(type_traits<interval>::to_binary(interval::infinity())) == "7fffffffffffffff7fffffff7fffffff");
    REQUIRE(hexOf(type_traits<interval>::to_binary(interval::minus_infinity())) ==
            "80000000000000008000000080000000");
    REQUIRE(type_traits<interval>::from_binary(fromHex("00000000d693a400ffffffff00000000")) ==
            interval{0, -1, 3600000000});
    REQUIRE(type_traits<interval>::from_binary(fromHex("ffffffeaa04b29ff0000000000000000")) ==
            interval{0, 0, -91800000001});
    REQUIRE(type_traits<interval>::from_binary(fromHex("000000000000000000000003fffffff2")) == interval{-14, 3, 0});
    REQUIRE_THROWS_MATCHES(type_traits<interval>::from_binary(fromHex("0000000000000000")),
                           std::system_error,
                           isTypeMismatch("interval: 8 bytes received, 16 expected: "
                                          "Type of a result column does not match the C++ type"));
}
