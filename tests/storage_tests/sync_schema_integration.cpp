#include <catch2/catch_all.hpp>

#include <cstdint>
#include <map>
#include <optional>
#include <string>

#include "psql_orm.hpp"
#include "../schema/schema_fixtures.hpp"
#include "../tests_common.hpp"

using namespace psql_orm;
using namespace schema_fixtures;

namespace {
    using results_t = std::map<std::string, sync_schema_result>;
    
    struct Person {
        int64_t id = 0;
        std::string name;
        std::optional<int32_t> age;
        int64_t score = 0;
        std::string nickname;
    };
    
    struct Team {
        int32_t id = 0;
    };
    
    struct Member {
        int32_t id = 0;
        std::optional<int32_t> teamId;
        std::string title;
    };
    
    struct Note {
        int32_t id = 0;
        std::string body;
    };
    
    struct Label {
        int32_t id = 0;
        std::string text;
        int32_t weight = 0;
    };
    
    struct Tally {
        int64_t id = 0;
        int64_t score = 0;
    };
    
    struct Doubled {
        int32_t id = 0;
        int32_t a = 0;
        int32_t g = 0;
    };
    
    auto makeChangedStorage(const std::string &connectionString) {
        return make_storage(
            connectionString,
            make_table<Person>("sync_people",
                               make_column("id", &Person::id, primary_key(), identity()),
                               make_column("name", &Person::name, collate("C")),
                               make_column("age", &Person::age, default_value(18), check(c(&Person::age) > 0)),
                               make_column("score", &Person::score, generated_always_as(c(&Person::id) * 3).stored()),
                               make_column("nickname", &Person::nickname, default_value(""))),
            make_table<Member>("sync_members",
                               make_column("id", &Member::id, primary_key()),
                               make_column("team_id", &Member::teamId, references(&Team::id).on_delete.set_null()),
                               make_column("title",
                                           &Member::title,
                                           default_value(""),
                                           check(c(&Member::title) != "x"))),
            make_table<Team>("sync_teams", make_column("id", &Team::id, primary_key())),
            make_table<Note>("sync_notes", make_column("id", &Note::id, primary_key())),
            make_table<Label>("sync_labels",
                              make_column("id", &Label::id, primary_key()),
                              make_column("text", &Label::text),
                              make_column("weight", &Label::weight, default_value(1))));
    }
    
    void dropSchemaTables(const std::string &connectionString) {
        execTestSql(connectionString,
                    "DROP TABLE IF EXISTS counters, tickets, \"order lines\", products, shops, items, users, "
                    "departments, sync_people, sync_members, sync_teams, sync_notes, sync_labels, sync_tallies, "
                    "sync_doubled CASCADE");
    }
    
    std::string columnsOf(const std::string &connectionString, const std::string &table) {
        return execTestSql(connectionString,
                           "SELECT string_agg(attname, ',' ORDER BY attnum) FROM pg_attribute WHERE attrelid = '" +
                               table + "'::regclass AND attnum > 0 AND NOT attisdropped");
    }
    
    //  the tables of makeChangedStorage as an older version of the program left them, with rows
    void createOldTables(const std::string &connectionString) {
        execTestSql(connectionString,
                    "CREATE TABLE sync_people (id integer PRIMARY KEY, name varchar(10), age integer NOT NULL "
                    "DEFAULT 1, legacy text, score bigint GENERATED ALWAYS AS (id * 2) STORED, "
                    "CONSTRAINT age_positive CHECK (age > 0), UNIQUE (name))");
        execTestSql(connectionString, "INSERT INTO sync_people (id, name, age, legacy) VALUES (1, 'ann', 5, 'x')");
        execTestSql(connectionString, "CREATE TABLE sync_teams (id integer PRIMARY KEY)");
        execTestSql(connectionString,
                    "CREATE TABLE sync_members (id integer PRIMARY KEY, team_id integer REFERENCES sync_teams (id) "
                    "ON DELETE CASCADE, title text NOT NULL DEFAULT '' CONSTRAINT title_not_x CHECK (title <> 'x'))");
        execTestSql(connectionString, "INSERT INTO sync_teams VALUES (1)");
        execTestSql(connectionString, "INSERT INTO sync_members (id, team_id) VALUES (1, 1)");
        execTestSql(connectionString, "CREATE TABLE sync_notes (id integer PRIMARY KEY, old text CHECK (old <> ''))");
        execTestSql(connectionString, "CREATE TABLE sync_labels (id integer PRIMARY KEY, text text NOT NULL, "
                                      "colour text)");
    }
}

TEST_CASE("sync_schema creates the declared tables, then finds them in sync", "[integration]") {
    const std::string connectionString = testConnectionString();
    dropSchemaTables(connectionString);
    auto storage = makeSchemaStorage(connectionString);
    const results_t created = {{"counters", sync_schema_result::new_table_created},
                               {"departments", sync_schema_result::new_table_created},
                               {"items", sync_schema_result::new_table_created},
                               {"order lines", sync_schema_result::new_table_created},
                               {"products", sync_schema_result::new_table_created},
                               {"shops", sync_schema_result::new_table_created},
                               {"tickets", sync_schema_result::new_table_created},
                               {"users", sync_schema_result::new_table_created}};
    REQUIRE(storage.sync_schema_simulate() == created);
    REQUIRE_FALSE(storage.table_exists<User>());
    REQUIRE(storage.sync_schema() == created);
    REQUIRE(storage.table_exists<User>());
    REQUIRE(storage.table_exists<OrderLine>());
    
    //  users is declared before departments and references it
    storage.insert(Department{0, "R&D"});
    storage.insert(User{0, "ann@example.com", std::nullopt, "today", 1});
    REQUIRE_THROWS_MATCHES(storage.insert(User{0, "bob@example.com", std::nullopt, "today", 2}),
                           pg_error,
                           Catch::Matchers::Predicate<pg_error>([](const pg_error &error) {
                               return error.sqlstate() == "23503" &&
                                      error.constraint_name() == "users_department_id_fkey";
                           }));
    
    //  defaults, checks and generated columns are compared as the server normalizes them
    const results_t inSync = {{"counters", sync_schema_result::already_in_sync},
                              {"departments", sync_schema_result::already_in_sync},
                              {"items", sync_schema_result::already_in_sync},
                              {"order lines", sync_schema_result::already_in_sync},
                              {"products", sync_schema_result::already_in_sync},
                              {"shops", sync_schema_result::already_in_sync},
                              {"tickets", sync_schema_result::already_in_sync},
                              {"users", sync_schema_result::already_in_sync}};
    REQUIRE(storage.sync_schema_simulate() == inSync);
    REQUIRE(storage.sync_schema() == inSync);
    REQUIRE(storage.get<User>(1).email == "ann@example.com");
    
    //  tables made by create_table are in sync as well
    dropSchemaTables(connectionString);
    storage.create_table<Department>();
    storage.create_table<User>();
    REQUIRE(storage.sync_schema_simulate().at("users") == sync_schema_result::already_in_sync);
    REQUIRE(storage.transaction_status() == PQTRANS_IDLE);
    REQUIRE(execTestSql(connectionString, "SELECT count(*) FROM pg_class WHERE relname = 'psql_orm_sync_schema'") ==
            "0");
    dropSchemaTables(connectionString);
}

TEST_CASE("sync_schema alters tables in place and keeps their rows", "[integration]") {
    const std::string connectionString = testConnectionString();
    dropSchemaTables(connectionString);
    createOldTables(connectionString);
    auto storage = makeChangedStorage(connectionString);
    const results_t planned = {{"sync_labels", sync_schema_result::new_columns_added_and_old_columns_removed},
                               {"sync_members", sync_schema_result::altered},
                               {"sync_notes", sync_schema_result::old_columns_removed},
                               {"sync_people", sync_schema_result::altered},
                               {"sync_teams", sync_schema_result::already_in_sync}};
    REQUIRE(storage.sync_schema_simulate() == planned);
    REQUIRE(columnsOf(connectionString, "sync_people") == "id,name,age,legacy,score");
    
    REQUIRE(storage.sync_schema() == planned);
    REQUIRE(columnsOf(connectionString, "sync_people") == "id,name,age,score,nickname");
    REQUIRE(columnsOf(connectionString, "sync_notes") == "id");
    REQUIRE(columnsOf(connectionString, "sync_labels") == "id,text,weight");
    
    //  the row is kept, converted; the generated column is computed by the new expression
    const Person ann = storage.get<Person>(1);
    REQUIRE(ann.name == "ann");
    REQUIRE(ann.age == 5);
    REQUIRE(ann.score == 3);
    REQUIRE(ann.nickname == "");
    REQUIRE(execTestSql(connectionString,
                        "SELECT format_type(atttypid, atttypmod) || ' ' || attidentity::text || ' ' || "
                        "attnotnull::text FROM pg_attribute WHERE attrelid = 'sync_people'::regclass AND "
                        "attname = 'id'") == "bigint d true");
    REQUIRE(execTestSql(connectionString,
                        "SELECT collname FROM pg_attribute JOIN pg_collation ON pg_collation.oid = attcollation "
                        "WHERE attrelid = 'sync_people'::regclass AND attname = 'name'") == "C");
    //  the check that was already there under another name is kept; the unique constraint is gone
    REQUIRE(execTestSql(connectionString,
                        "SELECT string_agg(conname, ',' ORDER BY conname) FROM pg_constraint WHERE conrelid = "
                        "'sync_people'::regclass AND contype IN ('c', 'u')") == "age_positive");
    execTestSql(connectionString, "INSERT INTO sync_people (id, name) VALUES (2, 'ann')");
    REQUIRE(storage.get<Person>(2).age == 18);
    
    //  the foreign key with another action is dropped and added
    REQUIRE(execTestSql(connectionString,
                        "SELECT confdeltype::text FROM pg_constraint WHERE conrelid = 'sync_members'::regclass AND "
                        "contype = 'f'") == "n");
    REQUIRE(execTestSql(connectionString,
                        "SELECT conname FROM pg_constraint WHERE conrelid = 'sync_members'::regclass AND "
                        "contype = 'c'") == "title_not_x");
    execTestSql(connectionString, "DELETE FROM sync_teams");
    REQUIRE(storage.get<Member>(1).teamId == std::nullopt);
    
    const results_t inSync = {{"sync_labels", sync_schema_result::already_in_sync},
                              {"sync_members", sync_schema_result::already_in_sync},
                              {"sync_notes", sync_schema_result::already_in_sync},
                              {"sync_people", sync_schema_result::already_in_sync},
                              {"sync_teams", sync_schema_result::already_in_sync}};
    REQUIRE(storage.sync_schema() == inSync);
    dropSchemaTables(connectionString);
}

TEST_CASE("sync_schema applies everything or nothing", "[integration]") {
    const std::string connectionString = testConnectionString();
    dropSchemaTables(connectionString);
    createOldTables(connectionString);
    //  a NOT NULL column without a default cannot be added to sync_labels once it has rows
    execTestSql(connectionString, "INSERT INTO sync_labels (id, text) VALUES (1, 'a')");
    execTestSql(connectionString, "ALTER TABLE sync_labels DROP COLUMN text");
    auto storage = makeChangedStorage(connectionString);
    REQUIRE(storage.sync_schema_simulate().at("sync_labels") ==
            sync_schema_result::new_columns_added_and_old_columns_removed);
    REQUIRE_THROWS_MATCHES(storage.sync_schema(),
                           pg_error,
                           Catch::Matchers::Predicate<pg_error>([](const pg_error &error) {
                               return error.code() == sqlstate::not_null_violation;
                           }));
    REQUIRE(storage.transaction_status() == PQTRANS_IDLE);
    REQUIRE(columnsOf(connectionString, "sync_people") == "id,name,age,legacy,score");
    REQUIRE(columnsOf(connectionString, "sync_notes") == "id,old");
    REQUIRE(columnsOf(connectionString, "sync_labels") == "id,colour");
    
    //  in a transaction of the caller: a savepoint, and the transaction goes on
    storage.begin_transaction();
    REQUIRE_THROWS_AS(storage.sync_schema(), pg_error);
    REQUIRE(storage.transaction_status() == PQTRANS_INTRANS);
    execTestSql(connectionString, "DELETE FROM sync_labels");
    REQUIRE(storage.sync_schema_simulate().at("sync_notes") == sync_schema_result::old_columns_removed);
    storage.commit();
    REQUIRE(storage.sync_schema().at("sync_labels") == sync_schema_result::new_columns_added_and_old_columns_removed);
    REQUIRE(columnsOf(connectionString, "sync_labels") == "id,text,weight");
    dropSchemaTables(connectionString);
}

TEST_CASE("sync_schema adds generated columns again around the columns they read", "[integration]") {
    const std::string connectionString = testConnectionString();
    dropSchemaTables(connectionString);
    //  score reads id, whose type changes, by the same expression; g reads legacy, which the code dropped
    execTestSql(connectionString,
                "CREATE TABLE sync_tallies (id integer PRIMARY KEY, score bigint GENERATED ALWAYS AS (id * 3) "
                "STORED)");
    execTestSql(connectionString, "INSERT INTO sync_tallies (id) VALUES (2)");
    execTestSql(connectionString,
                "CREATE TABLE sync_doubled (id integer PRIMARY KEY, a integer NOT NULL, legacy integer, g integer "
                "GENERATED ALWAYS AS (legacy * 2) STORED)");
    execTestSql(connectionString, "INSERT INTO sync_doubled (id, a, legacy) VALUES (1, 5, 7)");
    auto storage = make_storage(
        connectionString,
        make_table<Tally>("sync_tallies",
                          make_column("id", &Tally::id, primary_key()),
                          make_column("score", &Tally::score, generated_always_as(c(&Tally::id) * 3).stored())),
        make_table<Doubled>("sync_doubled",
                            make_column("id", &Doubled::id, primary_key()),
                            make_column("a", &Doubled::a),
                            make_column("g", &Doubled::g, generated_always_as(c(&Doubled::a) * 2).stored())));
    const results_t altered = {{"sync_doubled", sync_schema_result::altered},
                               {"sync_tallies", sync_schema_result::altered}};
    REQUIRE(storage.sync_schema_simulate() == altered);
    REQUIRE(storage.sync_schema() == altered);
    REQUIRE(columnsOf(connectionString, "sync_tallies") == "id,score");
    REQUIRE(columnsOf(connectionString, "sync_doubled") == "id,a,g");
    REQUIRE(execTestSql(connectionString,
                        "SELECT format_type(atttypid, atttypmod) FROM pg_attribute WHERE attrelid = "
                        "'sync_tallies'::regclass AND attname = 'id'") == "bigint");
    
    //  the rows are kept; the generated columns are computed again
    REQUIRE(storage.get<Tally>(2).score == 6);
    const Doubled doubled = storage.get<Doubled>(1);
    REQUIRE(doubled.a == 5);
    REQUIRE(doubled.g == 10);
    
    const results_t inSync = {{"sync_doubled", sync_schema_result::already_in_sync},
                              {"sync_tallies", sync_schema_result::already_in_sync}};
    REQUIRE(storage.sync_schema() == inSync);
    dropSchemaTables(connectionString);
}
