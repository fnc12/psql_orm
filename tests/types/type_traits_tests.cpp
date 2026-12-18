#include <catch2/catch_all.hpp>

#include <cmath>  //  std::isnan, std::signbit
#include <cstdint>
#include <limits>
#include <string>

#include "psql_orm.hpp"
#include "../tests_common.hpp"

using psql_orm::type_traits;
using psql_orm::orm_error_code;

namespace {
    template<class T>
    T roundTrip(const T &value) {
        return type_traits<T>::from_binary(type_traits<T>::to_binary(value));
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
