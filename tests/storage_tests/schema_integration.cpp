#include <catch2/catch_all.hpp>

#include <string>
#include <system_error>

#include "psql_orm.hpp"
#include "../schema/schema_fixtures.hpp"
#include "../tests_common.hpp"

using namespace psql_orm;
using namespace schema_fixtures;

namespace {
    auto isPgError(std::string sqlstate, std::string constraint) {
        return Catch::Matchers::Predicate<pg_error>([sqlstate, constraint](const pg_error &error) {
            return error.sqlstate() == sqlstate && error.constraint_name() == constraint;
        });
    }
    
    void dropSchemaTables(const std::string &connectionString) {
        execTestSql(connectionString,
                    "DROP TABLE IF EXISTS counters, tickets, \"order lines\", products, shops, items, users, "
                    "departments");
    }
}

TEST_CASE("tables made by sync_schema and dropped by drop_table: constraints work as declared", "[integration]") {
    const std::string connectionString = testConnectionString();
    dropSchemaTables(connectionString);
    auto storage = makeSchemaStorage(connectionString);
    storage.sync_schema();
    
    //  identity always: the id of the object is not sent, the server numbers the rows
    storage.insert(Department{100, "R&D"});
    storage.insert(Department{100, "Sales"});
    REQUIRE(storage.get<Department>(1).name == "R&D");
    REQUIRE(storage.get<Department>(2).name == "Sales");
    REQUIRE(execTestSql(connectionString,
                        "SELECT collname FROM pg_attribute JOIN pg_collation ON pg_collation.oid = attcollation "
                        "WHERE attrelid = 'departments'::regclass AND attname = 'name'") == "C");
    REQUIRE_THROWS_MATCHES(storage.insert(Department{0, ""}), pg_error, isPgError("23514", "departments_name_check"));
    
    //  identity by default, unique, check of the table, default now(), references with ON DELETE CASCADE
    storage.insert(User{0, "ann@example.com", std::nullopt, "today", 1});
    storage.insert(User{0, "bob@example.com", std::string("Bob"), "today", 2});
    REQUIRE(storage.get<User>(1).email == "ann@example.com");
    REQUIRE(storage.get<User>(2).name == std::optional<std::string>("Bob"));
    REQUIRE_THROWS_MATCHES(storage.insert(User{0, "ann@example.com", std::nullopt, "", 1}),
                           pg_error,
                           isPgError("23505", "users_email_key"));
    REQUIRE_THROWS_MATCHES(storage.insert(User{0, "a@b", std::nullopt, "", 1}),
                           pg_error,
                           isPgError("23514", "users_email_check"));
    REQUIRE_THROWS_MATCHES(storage.insert(User{0, "eve@example.com", std::nullopt, "", 3}),
                           pg_error,
                           isPgError("23503", "users_department_id_fkey"));
    REQUIRE(execTestSql(connectionString,
                        "INSERT INTO users (email, department_id) VALUES ('cy@example.com', 2) "
                        "RETURNING created_at::timestamptz <= now()") == "t");
    execTestSql(connectionString, "DELETE FROM departments WHERE id = 2");
    REQUIRE(storage.get_all<User>().size() == 1);
    
    //  defaults written as literals, checks with nested operators, a generated column
    execTestSql(connectionString, "INSERT INTO items (id, quantity) VALUES (2, 4)");
    const Item defaults = storage.get<Item>(2);
    REQUIRE(defaults.price == 0.5);
    REQUIRE(defaults.quantity == 4);
    REQUIRE(defaults.discount == std::nullopt);
    REQUIRE(defaults.total == 2.0);
    REQUIRE(defaults.note == "it's \\ new");
    REQUIRE(defaults.active);
    storage.insert(Item{1, 2.5, 3, 1.25, 0, "n", false});
    REQUIRE(storage.get<Item>(1).total == 7.5);
    storage.update(Item{1, 4, 3, 2, 0, "n", true});
    REQUIRE(storage.get<Item>(1).total == 12);
    REQUIRE_THROWS_MATCHES(storage.insert(Item{3, 1, 0, std::nullopt, 0, "n", true}),
                           pg_error,
                           isPgError("23514", "items_quantity_check"));
    REQUIRE_THROWS_MATCHES(storage.insert(Item{3, 1000, 1, std::nullopt, 0, "n", true}),
                           pg_error,
                           isPgError("23514", "items_price_check"));
    REQUIRE_THROWS_MATCHES(storage.insert(Item{3, 1, 1, 0.75, 0, "n", true}),
                           pg_error,
                           isPgError("23514", "items_check"));
    //  the table check fails only where both sides are equal: (1 % 2) + 1 = 2 and ((-(-18)) / 3) - 4 = 2
    REQUIRE_THROWS_MATCHES(storage.insert(Item{-18, 1, 1, std::nullopt, 0, "n", true}),
                           pg_error,
                           isPgError("23514", "items_check1"));
    
    //  table primary_key(...), unique(...), a composite foreign key
    storage.insert(Shop{1, "Main"});
    REQUIRE_THROWS_MATCHES(storage.insert(Shop{2, "Main"}), pg_error, isPgError("23505", "shops_name_key"));
    storage.insert(Product{1, "A-1", "Pen"});
    storage.insert(Product{1, "A-2", "Ink"});
    storage.update(Product{1, "A-1", "Pencil"});
    REQUIRE(storage.get<Product>("A-1", 1).title == "Pencil");
    REQUIRE(storage.get<Product>("A-2", 1).title == "Ink");
    REQUIRE_THROWS_MATCHES(storage.insert(Product{1, "A-1", "Pen"}), pg_error, isPgError("23505", "products_pkey"));
    storage.insert(OrderLine{0, 1, "A-1", 2});
    REQUIRE(storage.get<OrderLine>(1).productCode == "A-1");
    REQUIRE_THROWS_MATCHES(storage.insert(OrderLine{0, 1, "B-9", 2}),
                           pg_error,
                           isPgError("23503", "order lines_product_code_shop_id_fkey"));
    REQUIRE_THROWS_MATCHES(storage.insert(OrderLine{0, 1, "A-2", 0}),
                           pg_error,
                           isPgError("23514", "order lines_amount_check"));
    storage.remove<Product>("A-2", 1);
    REQUIRE(storage.get_all<Product>().size() == 1);
    
    //  two identity columns, one of them always; a table of nothing but server values
    storage.insert(Ticket{"T-1", 50, 60});
    storage.update(Ticket{"T-1", 50, 60});
    const Ticket ticket = storage.get<Ticket>("T-1");
    REQUIRE(ticket.number == 1);
    REQUIRE(ticket.sequence == 60);
    REQUIRE(execTestSql(connectionString,
                        "SELECT string_agg(attname || '=' || attidentity::text, ',' ORDER BY attnum) FROM pg_attribute "
                        "WHERE attrelid = 'tickets'::regclass AND attnum > 0") == "code=,number=a,sequence=d");
    storage.insert(Counter{7, 7});
    storage.insert(Counter{7, 7});
    const auto counters = storage.get_all<Counter>();
    REQUIRE(counters.size() == 2);
    REQUIRE(storage.get<Counter>(2).twice == 4);
    
    //  a referenced table cannot be dropped before the tables that reference it
    REQUIRE_THROWS_MATCHES(storage.drop_table<Product>(),
                           pg_error,
                           Catch::Matchers::Predicate<pg_error>([](const pg_error &error) {
                               return error.sqlstate() == "2BP01";
                           }));
    storage.drop_table<Counter>();
    storage.drop_table<Ticket>();
    storage.drop_table<OrderLine>();
    storage.drop_table<Product>();
    storage.drop_table<Shop>();
    storage.drop_table<Item>();
    storage.drop_table<User>();
    storage.drop_table<Department>();
    REQUIRE(execTestSql(connectionString,
                        "SELECT count(*) FROM pg_class WHERE relname IN ('counters', 'tickets', 'order lines', "
                        "'products', 'shops', 'items', 'users', 'departments') AND relkind = 'r'") == "0");
    REQUIRE_THROWS_MATCHES(storage.drop_table<Shop>(),
                           pg_error,
                           Catch::Matchers::Predicate<pg_error>([](const pg_error &error) {
                               return error.code() == sqlstate::undefined_table;
                           }));
}

TEST_CASE("drop_table, drop_table_if_exists and table_exists by name, as in sqlite_orm", "[integration]") {
    const std::string connectionString = testConnectionString();
    execTestSql(connectionString, "DROP TABLE IF EXISTS \"not declared\"");
    auto storage = makeSchemaStorage(connectionString);
    //  the database is asked, not the storage: the table is not declared in it
    REQUIRE_FALSE(storage.table_exists("not declared"));
    execTestSql(connectionString, "CREATE TABLE \"not declared\" (id integer)");
    REQUIRE(storage.table_exists("not declared"));
    REQUIRE_FALSE(storage.table_exists("Not declared"));
    storage.drop_table("not declared");
    REQUIRE_FALSE(storage.table_exists("not declared"));
    REQUIRE_THROWS_MATCHES(storage.drop_table("not declared"),
                           pg_error,
                           Catch::Matchers::Predicate<pg_error>([](const pg_error &error) {
                               return error.code() == sqlstate::undefined_table;
                           }));
    storage.drop_table_if_exists("not declared");
    execTestSql(connectionString, "CREATE TABLE \"not declared\" (id integer)");
    storage.drop_table_if_exists("not declared");
    REQUIRE_FALSE(storage.table_exists("not declared"));
}
