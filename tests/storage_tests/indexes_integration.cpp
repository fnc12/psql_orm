#include <catch2/catch_all.hpp>

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "psql_orm.hpp"
#include "../tests_common.hpp"

using namespace psql_orm;

namespace {
    using results_t = std::map<std::string, sync_schema_result>;
    
    struct Article {
        int64_t id = 0;
        std::string slug;
        std::string title;
        std::string body;
        bool published = false;
        int32_t views = 0;
    };
    
    auto articlesTable() {
        return make_table<Article>("idx_articles",
                                   make_column("id", &Article::id, primary_key(), identity()),
                                   make_column("slug", &Article::slug),
                                   make_column("title", &Article::title),
                                   make_column("body", &Article::body),
                                   make_column("published", &Article::published),
                                   make_column("views", &Article::views));
    }
    
    auto makeFirstStorage(const std::string &connectionString) {
        return make_storage(connectionString,
                            articlesTable(),
                            make_index("idx_articles_title_lower", lower(&Article::title)).using_(index_method::btree),
                            make_unique_index("idx_articles_slug", &Article::slug).include(&Article::title),
                            make_index("idx_articles_popular", &Article::views, where(c(&Article::published) == true)),
                            make_index("idx_articles_body", &Article::body).using_(index_method::hash),
                            make_index("idx_articles_views", &Article::views).using_(index_method::brin));
    }
    
    //  the same indexes, three of them changed: the predicate, the included columns, the method
    auto makeChangedStorage(const std::string &connectionString) {
        return make_storage(
            connectionString,
            articlesTable(),
            make_index("idx_articles_title_lower", lower(&Article::title)).using_(index_method::btree),
            make_unique_index("idx_articles_slug", &Article::slug).include(&Article::title, &Article::views),
            make_index("idx_articles_popular",
                       &Article::views,
                       where(c(&Article::published) == true && c(&Article::views) > 100)),
            make_index("idx_articles_body", &Article::body),
            make_index("idx_articles_views", &Article::views).using_(index_method::brin));
    }
    
    std::string indexDefinition(const std::string &connectionString, const std::string &name) {
        return execTestSql(connectionString,
                           "SELECT pg_get_indexdef(to_regclass('" + name + "'))");
    }
}

TEST_CASE("sync_schema creates indexes, finds them in sync and recreates the changed ones", "[integration]") {
    const std::string connectionString = testConnectionString();
    execTestSql(connectionString, "DROP TABLE IF EXISTS idx_articles");
    
    auto storage = makeFirstStorage(connectionString);
    const results_t created = {{"idx_articles", sync_schema_result::new_table_created},
                               {"idx_articles_body", sync_schema_result::new_table_created},
                               {"idx_articles_popular", sync_schema_result::new_table_created},
                               {"idx_articles_slug", sync_schema_result::new_table_created},
                               {"idx_articles_title_lower", sync_schema_result::new_table_created},
                               {"idx_articles_views", sync_schema_result::new_table_created}};
    REQUIRE(storage.sync_schema_simulate() == created);
    REQUIRE(storage.sync_schema() == created);
    REQUIRE(indexDefinition(connectionString, "idx_articles_popular") ==
            "CREATE INDEX idx_articles_popular ON public.idx_articles USING btree (views) WHERE (published = true)");
    REQUIRE(indexDefinition(connectionString, "idx_articles_slug") ==
            "CREATE UNIQUE INDEX idx_articles_slug ON public.idx_articles USING btree (slug) INCLUDE (title)");
    REQUIRE(indexDefinition(connectionString, "idx_articles_title_lower") ==
            "CREATE INDEX idx_articles_title_lower ON public.idx_articles USING btree (lower(title))");
    REQUIRE(indexDefinition(connectionString, "idx_articles_body") ==
            "CREATE INDEX idx_articles_body ON public.idx_articles USING hash (body)");
    REQUIRE(indexDefinition(connectionString, "idx_articles_views") ==
            "CREATE INDEX idx_articles_views ON public.idx_articles USING brin (views)");
    
    //  the expressions are compared as the server prints them, not as psql_orm wrote them
    const results_t inSync = {{"idx_articles", sync_schema_result::already_in_sync},
                              {"idx_articles_body", sync_schema_result::already_in_sync},
                              {"idx_articles_popular", sync_schema_result::already_in_sync},
                              {"idx_articles_slug", sync_schema_result::already_in_sync},
                              {"idx_articles_title_lower", sync_schema_result::already_in_sync},
                              {"idx_articles_views", sync_schema_result::already_in_sync}};
    REQUIRE(storage.sync_schema() == inSync);
    
    storage.insert(Article{0, "hello", "Hello", "text", true, 5});
    REQUIRE_THROWS_MATCHES(storage.insert(Article{0, "hello", "Again", "", false, 0}),
                           pg_error,
                           Catch::Matchers::Predicate<pg_error>([](const pg_error &error) {
                               return error.code() == sqlstate::unique_violation &&
                                      error.constraint_name() == "idx_articles_slug";
                           }));
    
    auto changed = makeChangedStorage(connectionString);
    const results_t planned = {{"idx_articles", sync_schema_result::already_in_sync},
                               {"idx_articles_body", sync_schema_result::dropped_and_recreated},
                               {"idx_articles_popular", sync_schema_result::dropped_and_recreated},
                               {"idx_articles_slug", sync_schema_result::dropped_and_recreated},
                               {"idx_articles_title_lower", sync_schema_result::already_in_sync},
                               {"idx_articles_views", sync_schema_result::already_in_sync}};
    REQUIRE(changed.sync_schema_simulate() == planned);
    REQUIRE(indexDefinition(connectionString, "idx_articles_body") ==
            "CREATE INDEX idx_articles_body ON public.idx_articles USING hash (body)");
    REQUIRE(changed.sync_schema() == planned);
    REQUIRE(indexDefinition(connectionString, "idx_articles_popular") ==
            "CREATE INDEX idx_articles_popular ON public.idx_articles USING btree (views) WHERE ((published = true) "
            "AND (views > 100))");
    REQUIRE(indexDefinition(connectionString, "idx_articles_slug") ==
            "CREATE UNIQUE INDEX idx_articles_slug ON public.idx_articles USING btree (slug) INCLUDE (title, views)");
    REQUIRE(indexDefinition(connectionString, "idx_articles_body") ==
            "CREATE INDEX idx_articles_body ON public.idx_articles USING btree (body)");
    REQUIRE(changed.sync_schema() == results_t{{"idx_articles", sync_schema_result::already_in_sync},
                                               {"idx_articles_body", sync_schema_result::already_in_sync},
                                               {"idx_articles_popular", sync_schema_result::already_in_sync},
                                               {"idx_articles_slug", sync_schema_result::already_in_sync},
                                               {"idx_articles_title_lower", sync_schema_result::already_in_sync},
                                               {"idx_articles_views", sync_schema_result::already_in_sync}});
    REQUIRE(changed.get<Article>(1).slug == "hello");
    REQUIRE(execTestSql(connectionString,
                        "SELECT count(*) FROM pg_class WHERE relname LIKE 'psql_orm_sync_schema%'") == "0");
    execTestSql(connectionString, "DROP TABLE idx_articles");
}

namespace {
    struct Item {
        int64_t id = 0;
        std::string name;
    };
    
    struct PublicItem {
        int64_t id = 0;
        int64_t itemId = 0;
    };
    
    //  two tables named sch_items: one in the schema psql_orm_app, one found by the search_path
    auto makeSchemaStorage(const std::string &connectionString) {
        return make_storage(connectionString,
                            make_table<Item>("sch_items",
                                             make_column("id", &Item::id, primary_key(), identity()),
                                             make_column("name", &Item::name))
                                .schema("psql_orm_app"),
                            make_table<PublicItem>("sch_items",
                                                   make_column("id", &PublicItem::id, primary_key(), identity()),
                                                   make_column("item_id",
                                                               &PublicItem::itemId,
                                                               references(&Item::id).on_delete.cascade())),
                            make_unique_index("sch_items_name", &Item::name));
    }
}

TEST_CASE("schema: a table of .schema(...) in its schema, created by sync_schema", "[integration]") {
    const std::string connectionString = testConnectionString();
    execTestSql(connectionString, "DROP TABLE IF EXISTS sch_items");
    execTestSql(connectionString, "DROP SCHEMA IF EXISTS psql_orm_app CASCADE");
    
    auto storage = makeSchemaStorage(connectionString);
    const results_t created = {{"psql_orm_app.sch_items", sync_schema_result::new_table_created},
                               {"psql_orm_app.sch_items_name", sync_schema_result::new_table_created},
                               {"sch_items", sync_schema_result::new_table_created}};
    REQUIRE(storage.sync_schema_simulate() == created);
    REQUIRE(execTestSql(connectionString, "SELECT count(*) FROM pg_namespace WHERE nspname = 'psql_orm_app'") == "0");
    REQUIRE(storage.sync_schema() == created);
    REQUIRE(storage.sync_schema() == results_t{{"psql_orm_app.sch_items", sync_schema_result::already_in_sync},
                                               {"psql_orm_app.sch_items_name", sync_schema_result::already_in_sync},
                                               {"sch_items", sync_schema_result::already_in_sync}});
    REQUIRE(storage.table_exists<Item>());
    REQUIRE(indexDefinition(connectionString, "psql_orm_app.sch_items_name") ==
            "CREATE UNIQUE INDEX sch_items_name ON psql_orm_app.sch_items USING btree (name)");
    
    const int64_t id = storage.insert(Item{0, "lamp"});
    storage.insert(PublicItem{0, id});
    REQUIRE(storage.get<Item>(id).name == "lamp");
    REQUIRE(storage.select(&PublicItem::itemId) == std::vector<int64_t>{id});
    REQUIRE(execTestSql(connectionString, "SELECT name FROM psql_orm_app.sch_items") == "lamp");
    storage.remove<Item>(id);
    REQUIRE(storage.count<PublicItem>() == 0);
    
    storage.drop_table<PublicItem>();
    storage.drop_table<Item>();
    REQUIRE_FALSE(storage.table_exists<Item>());
    execTestSql(connectionString, "DROP SCHEMA psql_orm_app");
}

namespace {
    struct Lowered {
        int64_t id = 0;
        std::string name;
        std::string folded;
    };
    
    auto makeLoweredStorage(const std::string &connectionString, bool toUpper) {
        return make_storage(connectionString,
                            make_table<Lowered>("idx_lowered",
                                                make_column("id", &Lowered::id, primary_key()),
                                                make_column("name", &Lowered::name),
                                                make_column("folded",
                                                            &Lowered::folded,
                                                            generated_always_as(toUpper ? upper(&Lowered::name)
                                                                                        : lower(&Lowered::name))
                                                                .stored())),
                            make_index("idx_lowered_folded", &Lowered::folded));
    }
}

TEST_CASE("sync_schema creates again an index whose column is dropped and added again", "[integration]") {
    const std::string connectionString = testConnectionString();
    execTestSql(connectionString, "DROP TABLE IF EXISTS idx_lowered");
    makeLoweredStorage(connectionString, false).sync_schema();
    REQUIRE(indexDefinition(connectionString, "idx_lowered_folded") ==
            "CREATE INDEX idx_lowered_folded ON public.idx_lowered USING btree (folded)");
    
    //  another expression of the generated column: DROP COLUMN takes the index with it
    auto changed = makeLoweredStorage(connectionString, true);
    const results_t planned = {{"idx_lowered", sync_schema_result::altered},
                               {"idx_lowered_folded", sync_schema_result::dropped_and_recreated}};
    REQUIRE(changed.sync_schema_simulate() == planned);
    REQUIRE(indexDefinition(connectionString, "idx_lowered_folded") ==
            "CREATE INDEX idx_lowered_folded ON public.idx_lowered USING btree (folded)");
    REQUIRE(changed.sync_schema() == planned);
    REQUIRE(indexDefinition(connectionString, "idx_lowered_folded") ==
            "CREATE INDEX idx_lowered_folded ON public.idx_lowered USING btree (folded)");
    REQUIRE(changed.sync_schema() == results_t{{"idx_lowered", sync_schema_result::already_in_sync},
                                               {"idx_lowered_folded", sync_schema_result::already_in_sync}});
    execTestSql(connectionString, "DROP TABLE idx_lowered");
}
