#include <catch2/catch_all.hpp>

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

namespace {
    enum class Role { admin, member, guest };
    enum class Unknown { value };
    enum class Twice { one, two };
}

TEST_CASE("type_traits: json is its text, jsonb the version 1 and the text") {
    using psql_orm::json;
    using psql_orm::jsonb;
    REQUIRE(type_traits<json<>>::sql_type_name == "json");
    REQUIRE(type_traits<json<>>::oid == 114);
    REQUIRE(type_traits<jsonb<>>::sql_type_name == "jsonb");
    REQUIRE(type_traits<jsonb<>>::oid == 3802);
    //  encode(json_send('{"b": 1, "a":[1,2]}'::json), 'hex') and the same of jsonb_send on the server
    REQUIRE(hexOf(type_traits<json<>>::to_binary(json<>(R"({"b": 1, "a":[1,2]})"))) ==
            "7b2262223a20312c202261223a5b312c325d7d");
    REQUIRE(type_traits<jsonb<>>::from_binary(fromHex("017b2261223a205b312c20325d2c202262223a20317d")) ==
            jsonb<>(R"({"a": [1, 2], "b": 1})"));
    REQUIRE(hexOf(type_traits<jsonb<>>::to_binary(jsonb<>("[]"))) == "015b5d");
    REQUIRE(roundTrip(json<>(R"({"a": 1, "a": 2})")).value() == R"({"a": 1, "a": 2})");
    REQUIRE(roundTrip(jsonb<>("null")) == jsonb<>("null"));
    REQUIRE(json<>().value().empty());
    REQUIRE_THROWS_MATCHES(type_traits<jsonb<>>::from_binary(fromHex("027b7d")),
                           std::system_error,
                           isTypeMismatch("jsonb: version 2 received, 1 expected: "
                                          "Type of a result column does not match the C++ type"));
    REQUIRE_THROWS_MATCHES(type_traits<jsonb<>>::from_binary(""),
                           std::system_error,
                           isTypeMismatch("jsonb: 0 bytes received, at least 1 expected: "
                                          "Type of a result column does not match the C++ type"));
}

TEST_CASE("type_traits: std::vector is the array of its element") {
    using psql_orm::json;
    using psql_orm::jsonb;
    using psql_orm::numeric;
    using psql_orm::uuid;
    //  format_type(typarray, NULL) and typarray of pg_type
    REQUIRE(type_traits<std::vector<bool>>::sql_type_name == "boolean[]");
    REQUIRE(type_traits<std::vector<bool>>::oid == 1000);
    REQUIRE(type_traits<std::vector<std::vector<std::byte>>>::sql_type_name == "bytea[]");
    REQUIRE(type_traits<std::vector<std::vector<std::byte>>>::oid == 1001);
    REQUIRE(type_traits<std::vector<std::int16_t>>::sql_type_name == "smallint[]");
    REQUIRE(type_traits<std::vector<std::int16_t>>::oid == 1005);
    REQUIRE(type_traits<std::vector<std::int32_t>>::sql_type_name == "integer[]");
    REQUIRE(type_traits<std::vector<std::int32_t>>::oid == 1007);
    REQUIRE(type_traits<std::vector<std::int64_t>>::sql_type_name == "bigint[]");
    REQUIRE(type_traits<std::vector<std::int64_t>>::oid == 1016);
    REQUIRE(type_traits<std::vector<float>>::sql_type_name == "real[]");
    REQUIRE(type_traits<std::vector<float>>::oid == 1021);
    REQUIRE(type_traits<std::vector<double>>::sql_type_name == "double precision[]");
    REQUIRE(type_traits<std::vector<double>>::oid == 1022);
    REQUIRE(type_traits<std::vector<std::string>>::sql_type_name == "text[]");
    REQUIRE(type_traits<std::vector<std::string>>::oid == 1009);
    REQUIRE(type_traits<std::vector<numeric>>::sql_type_name == "numeric[]");
    REQUIRE(type_traits<std::vector<numeric>>::oid == 1231);
    REQUIRE(type_traits<std::vector<uuid>>::sql_type_name == "uuid[]");
    REQUIRE(type_traits<std::vector<uuid>>::oid == 2951);
    REQUIRE(type_traits<std::vector<json<>>>::sql_type_name == "json[]");
    REQUIRE(type_traits<std::vector<json<>>>::oid == 199);
    REQUIRE(type_traits<std::vector<jsonb<>>>::sql_type_name == "jsonb[]");
    REQUIRE(type_traits<std::vector<jsonb<>>>::oid == 3807);
    REQUIRE(type_traits<std::vector<std::optional<std::int32_t>>>::sql_type_name == "integer[]");
    REQUIRE(type_traits<std::vector<std::optional<std::int32_t>>>::oid == 1007);
    REQUIRE(type_traits<std::vector<std::byte>>::sql_type_name == "bytea");
    
    //  text[] is read also from varchar[], char[] and name[]
    REQUIRE(type_traits<std::vector<std::string>>::accepts(1015));
    REQUIRE(type_traits<std::vector<std::string>>::accepts(1014));
    REQUIRE(type_traits<std::vector<std::string>>::accepts(1003));
    REQUIRE_FALSE(type_traits<std::vector<std::string>>::accepts(1007));
    REQUIRE_FALSE(type_traits<std::vector<std::string>>::accepts(25));
    REQUIRE(type_traits<std::vector<std::int32_t>>::accepts(1007));
    REQUIRE_FALSE(type_traits<std::vector<std::int32_t>>::accepts(1016));
}

TEST_CASE("type_traits: binary form of an array is what array_send gives") {
    using Ints = std::vector<std::int32_t>;
    using NullableBigints = std::vector<std::optional<std::int64_t>>;
    //  encode(array_send('{1,2,3}'::int4[]), 'hex') and the like on the server
    REQUIRE(hexOf(type_traits<Ints>::to_binary({1, 2, 3})) ==
            "0000000100000000000000170000000300000001000000040000000100000004000000020000000400000003");
    REQUIRE(hexOf(type_traits<Ints>::to_binary({})) == "000000000000000000000017");
    REQUIRE(hexOf(type_traits<NullableBigints>::to_binary({1, std::nullopt, -3})) ==
            "0000000100000001000000140000000300000001000000080000000000000001ffffffff00000008fffffffffffffffd");
    REQUIRE(hexOf(type_traits<std::vector<std::string>>::to_binary({"a", "b c", ""})) ==
            "000000010000000000000019000000030000000100000001610000000362206300000000");
    REQUIRE(hexOf(type_traits<std::vector<bool>>::to_binary({true, false})) ==
            "000000010000000000000010000000020000000100000001010000000100");
    
    REQUIRE(type_traits<Ints>::from_binary(fromHex(
                "0000000100000000000000170000000300000001000000040000000100000004000000020000000400000003")) ==
            Ints{1, 2, 3});
    REQUIRE(type_traits<Ints>::from_binary(fromHex("000000000000000000000017")).empty());
    REQUIRE(type_traits<NullableBigints>::from_binary(fromHex(
                "0000000100000001000000140000000300000001000000080000000000000001ffffffff00000008fffffffffffffffd")) ==
            NullableBigints{1, std::nullopt, -3});
    //  '[0:1]={5,6}'::int4[]: the lower bound is not kept
    REQUIRE(type_traits<Ints>::from_binary(fromHex("000000010000000000000017000000020000000000000004000000050000000400000006")) ==
            Ints{5, 6});
    //  '{x}'::varchar[] into std::vector<std::string>
    REQUIRE(type_traits<std::vector<std::string>>::from_binary(
                fromHex("00000001000000000000041300000001000000010000000178")) == std::vector<std::string>{"x"});
    REQUIRE(roundTrip(std::vector<bool>{false, true, true}) == std::vector<bool>{false, true, true});
    REQUIRE(roundTrip(std::vector<double>{1.5, -0.0}) == std::vector<double>{1.5, -0.0});
    REQUIRE(roundTrip(std::vector<psql_orm::numeric>{psql_orm::numeric("12.50")})[0].str() == "12.50");
    REQUIRE(roundTrip(std::vector<psql_orm::jsonb<>>{psql_orm::jsonb<>("{}")})[0].value() == "{}");
    REQUIRE(roundTrip(std::vector<std::vector<std::byte>>{{std::byte(0)}, {}}) ==
            std::vector<std::vector<std::byte>>{{std::byte(0)}, {}});
    
    const std::string mismatch = ": Type of a result column does not match the C++ type";
    REQUIRE_THROWS_MATCHES(type_traits<Ints>::from_binary(fromHex(
                               "00000001000000010000001700000002000000010000000400000001ffffffff")),
                           std::system_error,
                           isTypeMismatch("integer[]: NULL element received, the C++ element type is not nullable "
                                          "(use std::optional)" + mismatch));
    //  '{{1,2},{3,4}}'::int4[]
    REQUIRE_THROWS_MATCHES(type_traits<Ints>::from_binary(fromHex(
                               "0000000200000000000000170000000200000001000000020000000100000004000000010000000400000002"
                               "0000000400000003000000040000000004")),
                           std::system_error,
                           isTypeMismatch("integer[]: 2 dimensions received, one expected" + mismatch));
    REQUIRE_THROWS_MATCHES(type_traits<Ints>::from_binary(fromHex(
                               "0000000100000001000000140000000300000001000000080000000000000001ffffffff00000008fffffffffffffffd")),
                           std::system_error,
                           isTypeMismatch("integer[]: element type OID 20 received, 23 expected" + mismatch));
    REQUIRE_THROWS_MATCHES(type_traits<Ints>::from_binary(fromHex("0000000100000000")),
                           std::system_error,
                           isTypeMismatch("integer[]: 8 bytes received, more expected" + mismatch));
    REQUIRE_THROWS_MATCHES(type_traits<Ints>::from_binary(fromHex("0000000000000000000000170000")),
                           std::system_error,
                           isTypeMismatch("integer[]: 14 bytes received, 12 expected" + mismatch));
    REQUIRE_THROWS_MATCHES(type_traits<Ints>::from_binary(fromHex("00000001000000020000001700000001000000010000000400000001")),
                           std::system_error,
                           isTypeMismatch("integer[]: flags 2 are not known" + mismatch));
    REQUIRE_THROWS_MATCHES(type_traits<Ints>::from_binary(fromHex(
                               "000000010000000000000017000000010000000100000008000000010000")),
                           std::system_error,
                           isTypeMismatch("integer[]: element 1 of 8 bytes does not fit in 30 bytes" + mismatch));
    REQUIRE_THROWS_MATCHES(type_traits<Ints>::from_binary(fromHex(
                               "0000000100000000000000170000000100000001000000040000000100")),
                           std::system_error,
                           isTypeMismatch("integer[]: 29 bytes received, 28 expected" + mismatch));
}

TEST_CASE("type_traits: text form of an array for constants of the schema") {
    using psql_orm::internal::has_to_literal;
    REQUIRE(type_traits<std::vector<std::int32_t>>::to_literal({1, -2}) == R"({"1","-2"})");
    REQUIRE(type_traits<std::vector<std::int32_t>>::to_literal({}) == "{}");
    //  MSVC does not take a raw string with \" in the arguments of a macro
    const std::string_view texts = R"({"a\"b","c\\d","","NULL"})";
    REQUIRE(type_traits<std::vector<std::string>>::to_literal({"a\"b", "c\\d", "", "NULL"}) == texts);
    REQUIRE(type_traits<std::vector<std::optional<std::string>>>::to_literal({std::nullopt, "x"}) == R"({NULL,"x"})");
    REQUIRE(type_traits<std::vector<bool>>::to_literal({true, false}) == R"({"t","f"})");
    REQUIRE(type_traits<std::vector<double>>::to_literal({std::numeric_limits<double>::quiet_NaN(),
                                                          std::numeric_limits<double>::infinity(),
                                                          -std::numeric_limits<double>::infinity()}) ==
            R"({"NaN","Infinity","-Infinity"})");
    REQUIRE(type_traits<std::vector<psql_orm::uuid>>::to_literal({psql_orm::uuid()}) ==
            R"({"00000000-0000-0000-0000-000000000000"})");
    const std::string_view documents = R"({"{\"a\": 1}"})";
    REQUIRE(type_traits<std::vector<psql_orm::jsonb<>>>::to_literal({psql_orm::jsonb<>(R"({"a": 1})")}) == documents);
    REQUIRE(has_to_literal<std::vector<std::int64_t>>::value);
    REQUIRE(has_to_literal<std::vector<std::vector<std::byte>>>::value);
}

TEST_CASE("type_traits: an enum of make_enum is its label") {
    using psql_orm::make_enum;
    const auto declaration = make_enum<Role>("Role", {{Role::admin, "admin"}, {Role::member, "member"}});
    REQUIRE(declaration.name == "Role");
    REQUIRE(declaration.labels.size() == 2);
    REQUIRE(std::string_view(type_traits<Role>::sql_type_name) == "\"Role\"");
    REQUIRE(type_traits<Role>::oid == 0);
    REQUIRE(std::string_view(type_traits<std::vector<Role>>::sql_type_name) == "\"Role\"[]");
    REQUIRE(type_traits<std::vector<Role>>::oid == 0);
    //  encode(enum_send('admin'::role), 'hex')
    REQUIRE(hexOf(type_traits<Role>::to_binary(Role::admin)) == "61646d696e");
    REQUIRE(type_traits<Role>::from_binary("member") == Role::member);
    REQUIRE(type_traits<Role>::to_literal(Role::member) == "member");
    REQUIRE(psql_orm::internal::sql_literal(Role::admin) == R"('admin'::"Role")");
    //  the element type is the OID of the enum on the connection, written in by the executor; 0 until then
    REQUIRE(hexOf(type_traits<std::vector<Role>>::to_binary({Role::admin, Role::member})) ==
            "00000001000000000000000000000002000000010000000561646d696e000000066d656d626572");
    REQUIRE(type_traits<std::vector<Role>>::from_binary(fromHex(
                "00000001000000000000400100000002000000010000000561646d696e000000066d656d626572")) ==
            std::vector<Role>{Role::admin, Role::member});
    
    const std::string mismatch = ": Type of a result column does not match the C++ type";
    REQUIRE_THROWS_MATCHES(type_traits<Role>::to_binary(Role::guest),
                           std::system_error,
                           isTypeMismatch("enum \"Role\": the value has no label" + mismatch));
    REQUIRE_THROWS_MATCHES(type_traits<Role>::from_binary("owner"),
                           std::system_error,
                           isTypeMismatch("enum \"Role\": label \"owner\" received, it is not declared" + mismatch));
    REQUIRE_THROWS_MATCHES(type_traits<Unknown>::to_binary(Unknown::value),
                           std::system_error,
                           isTypeMismatch("the enum is not declared with make_enum" + mismatch));
    REQUIRE_THROWS_MATCHES(type_traits<Unknown>::from_binary("value"),
                           std::system_error,
                           isTypeMismatch("the enum is not declared with make_enum" + mismatch));
    
    //  the same declaration again, as a storage made again declares it
    REQUIRE_NOTHROW(make_enum<Role>("Role", {{Role::admin, "admin"}, {Role::member, "member"}}));
    REQUIRE_THROWS_MATCHES(make_enum<Role>("Role", {{Role::admin, "admin"}}),
                           std::system_error,
                           isTypeMismatch("enum \"Role\": the C++ enum is declared already as \"Role\" with other "
                                          "labels or another name" + mismatch));
    REQUIRE_THROWS_MATCHES(make_enum<Role>("role", {{Role::admin, "admin"}, {Role::member, "member"}}),
                           std::system_error,
                           isTypeMismatch("enum \"role\": the C++ enum is declared already as \"Role\" with other "
                                          "labels or another name" + mismatch));
    REQUIRE_THROWS_MATCHES(make_enum<Twice>("twice", {{Twice::one, "one"}, {Twice::two, "one"}}),
                           std::system_error,
                           isTypeMismatch("enum \"twice\": label \"one\" repeats a value or a label of \"one\"" +
                                          mismatch));
    REQUIRE_THROWS_MATCHES(make_enum<Twice>("twice", {{Twice::one, "one"}, {Twice::one, "two"}}),
                           std::system_error,
                           isTypeMismatch("enum \"twice\": label \"two\" repeats a value or a label of \"one\"" +
                                          mismatch));
    //  a declaration that threw is not kept
    REQUIRE_THROWS_MATCHES(type_traits<Twice>::to_binary(Twice::one),
                           std::system_error,
                           isTypeMismatch("the enum is not declared with make_enum" + mismatch));
}

TEST_CASE("parameters: a type without a fixed OID is named for the executor") {
    using psql_orm::internal::parameters;
    psql_orm::make_enum<Role>("Role", {{Role::admin, "admin"}, {Role::member, "member"}});
    parameters values;
    values.add(std::int32_t(1));
    values.add(Role::admin);
    values.add(std::vector<Role>{Role::member});
    values.add(std::optional<std::vector<Role>>());
    REQUIRE(values.oids() == std::vector<Oid>{23, 0, 0, 0});
    const auto &named = values.named_types();
    REQUIRE(named.size() == 4);
    REQUIRE((named[0].index == 1 && named[0].name == "\"Role\"" && !named[0].element));
    REQUIRE((named[1].index == 2 && named[1].name == "\"Role\"[]" && !named[1].element));
    REQUIRE((named[2].index == 2 && named[2].name == "\"Role\"" && named[2].element));
    //  a NULL array has no element type to write
    REQUIRE((named[3].index == 3 && named[3].name == "\"Role\"[]" && !named[3].element));
    
    values.set_type(named[0], 16385);
    values.set_type(named[2], 16385);
    REQUIRE(values.oids() == std::vector<Oid>{23, 16385, 0, 0});
    REQUIRE(hexOf(values.value(2)) == "0000000100000000000040010000000100000001000000066d656d626572");
}
