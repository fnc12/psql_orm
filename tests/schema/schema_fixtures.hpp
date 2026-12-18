#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "psql_orm.hpp"

//  Tables of the schema tests: every column and table constraint of D5.
namespace schema_fixtures {
    struct Department {
        int64_t id = 0;
        std::string name;
    };
    
    struct User {
        int64_t id = 0;
        std::string email;
        std::optional<std::string> name;
        std::string createdAt;
        int64_t departmentId = 0;
    };
    
    struct Item {
        int32_t id = 0;
        double price = 0;
        int32_t quantity = 0;
        std::optional<double> discount;
        double total = 0;
        std::string note;
        bool active = false;
    };
    
    struct Shop {
        int32_t id = 0;
        std::string name;
    };
    
    struct Product {
        int32_t shopId = 0;
        std::string code;
        std::string title;
    };
    
    struct OrderLine {
        int64_t id = 0;
        int32_t shopId = 0;
        std::string productCode;
        int16_t amount = 0;
    };
    
    struct Ticket {
        std::string code;
        int64_t number = 0;
        int32_t sequence = 0;
    };
    
    struct Counter {
        int64_t id = 0;
        int64_t twice = 0;
    };
    
    template<class ...Args>
    auto makeSchemaStorage(Args ...args) {
        using namespace psql_orm;
        return make_storage(
            args...,
            make_table<User>("users",
                             make_column("id", &User::id, primary_key(), identity()),
                             make_column("email", &User::email, unique()),
                             make_column("name", &User::name),
                             make_column("created_at", &User::createdAt, default_value(now())),
                             make_column("department_id",
                                         &User::departmentId,
                                         references(&Department::id).on_delete.cascade()),
                             check(length(&User::email) > 3)),
            make_table<Department>("departments",
                                   make_column("id", &Department::id, primary_key(), identity().always()),
                                   make_column("name",
                                               &Department::name,
                                               collate("C"),
                                               check(c(&Department::name) != ""))),
            make_table<Item>(
                "items",
                make_column("id", &Item::id, primary_key()),
                make_column("price",
                            &Item::price,
                            default_value(0.5),
                            check(c(&Item::price) >= 0 && c(&Item::price) < 1000.0)),
                make_column("quantity", &Item::quantity, default_value(-1), check(!(c(&Item::quantity) == 0))),
                make_column("discount",
                            &Item::discount,
                            check(is_null(&Item::discount) || c(&Item::discount) <= c(&Item::price) * 0.5)),
                make_column("total", &Item::total, generated_always_as(c(&Item::price) * &Item::quantity).stored()),
                make_column("note",
                            &Item::note,
                            default_value("it's \\ new"),
                            check(lower(&Item::note) == upper(&Item::note) || is_not_null(&Item::note))),
                make_column("active", &Item::active, default_value(true)),
                check(c(&Item::quantity) % 2 + 1 != -c(&Item::id) / 3 - 4)),
            make_table<Shop>("shops",
                             make_column("id", &Shop::id, primary_key()),
                             make_column("name", &Shop::name),
                             unique(&Shop::name)),
            make_table<Product>("products",
                                make_column("shop_id",
                                            &Product::shopId,
                                            references(&Shop::id).on_delete.cascade().on_update.restrict_()),
                                make_column("code", &Product::code),
                                make_column("title", &Product::title, default_value("")),
                                primary_key(&Product::code, &Product::shopId)),
            make_table<OrderLine>("order lines",
                                  make_column("id", &OrderLine::id, primary_key(), identity()),
                                  make_column("shop_id", &OrderLine::shopId),
                                  make_column("product_code", &OrderLine::productCode),
                                  make_column("amount", &OrderLine::amount, check(c(&OrderLine::amount) > 0)),
                                  foreign_key(&OrderLine::productCode, &OrderLine::shopId)
                                      .references(&Product::code, &Product::shopId)
                                      .on_delete.set_default()
                                      .on_update.no_action(),
                                  unique(&OrderLine::shopId, &OrderLine::productCode)),
            make_table<Ticket>("tickets",
                               make_column("code", &Ticket::code, primary_key()),
                               make_column("number", &Ticket::number, identity().always()),
                               make_column("sequence", &Ticket::sequence, identity())),
            make_table<Counter>(
                "counters",
                make_column("id", &Counter::id, primary_key(), identity()),
                make_column("twice", &Counter::twice, generated_always_as(c(&Counter::id) * 2).stored())));
    }
    
    template<class O, class S>
    std::string createTableSql(const S &storage) {
        return psql_orm::internal::create_table_sql(storage.tables,
                                                    psql_orm::internal::find_table_by_object<O>(storage.tables));
    }
}
