#include <catch2/catch_all.hpp>

#include <stdexcept>
#include <string>
#include <system_error>
#include <variant>
#include <vector>

#include "LibpqFake.hpp"
#include "LibpqProxy.hpp"
#include "psql_orm.hpp"

using namespace psql_orm;

namespace {
    auto makeTransactionStorage() {
        auto storage = make_storage("dbname=app", LibpqFake::make());
        storage.open();
        LibpqProxy::calls.clear();
        return storage;
    }
    
    //  the SQL of every PQexec and PQexecParams, in order
    std::vector<std::string> sentStatements() {
        std::vector<std::string> result;
        for (const LibpqProxy::Call &call : LibpqProxy::calls) {
            if (const auto *exec = std::get_if<LibpqProxy::PQexecCall>(&call)) {
                result.push_back(exec->query);
            } else if (const auto *execParams = std::get_if<LibpqProxy::PQexecParamsCall>(&call)) {
                result.push_back(execParams->command);
            }
        }
        return result;
    }
    
    LibpqFake::Reply statusReply(PGTransactionStatusType transactionStatus) {
        LibpqFake::Reply reply;
        reply.transactionStatus = transactionStatus;
        return reply;
    }
    
    LibpqFake::Reply errorReply(const std::string &sqlstate, PGTransactionStatusType transactionStatus) {
        LibpqFake::Reply reply;
        reply.status = PGRES_FATAL_ERROR;
        reply.errorFields = {{PG_DIAG_SQLSTATE, sqlstate}, {PG_DIAG_MESSAGE_PRIMARY, "failed"}};
        reply.transactionStatus = transactionStatus;
        return reply;
    }
    
    //  the reply to set_config
    LibpqFake::Reply tuplesReply() {
        LibpqFake::Reply reply;
        reply.status = PGRES_TUPLES_OK;
        return reply;
    }
    
    //  BEGIN, then set_config in the function, then the end of the transaction
    void replyTransaction() {
        LibpqFake::replies = {statusReply(PQTRANS_INTRANS), tuplesReply(), statusReply(PQTRANS_IDLE)};
    }
    
    auto isOrmError(orm_error_code code) {
        return Catch::Matchers::Predicate<std::system_error>([code](const std::system_error &error) {
            return error.code() == code;
        });
    }
}

TEST_CASE("transaction: true commits, false rolls back, the result is what the function returned") {
    LibpqFake::reset();
    auto storage = makeTransactionStorage();
    SECTION("true") {
        replyTransaction();
        REQUIRE(storage.transaction([&] {
            storage.set_config("search_path", "app");
            return true;
        }));
        REQUIRE(sentStatements() ==
                std::vector<std::string>{"BEGIN", "SELECT set_config($1, $2, false)", "COMMIT"});
    }
    SECTION("false") {
        replyTransaction();
        REQUIRE_FALSE(storage.transaction([&] {
            storage.set_config("search_path", "app");
            return false;
        }));
        REQUIRE(sentStatements() ==
                std::vector<std::string>{"BEGIN", "SELECT set_config($1, $2, false)", "ROLLBACK"});
    }
    SECTION("an exception rolls back and is rethrown") {
        replyTransaction();
        REQUIRE_THROWS_WITH(storage.transaction([&]() -> bool {
            storage.set_config("search_path", "app");
            throw std::runtime_error("import failed");
        }),
                            "import failed");
        REQUIRE(sentStatements() ==
                std::vector<std::string>{"BEGIN", "SELECT set_config($1, $2, false)", "ROLLBACK"});
    }
    REQUIRE(LibpqFake::transactionStatus == PQTRANS_IDLE);
    REQUIRE(LibpqFake::liveResults == 0);
}

TEST_CASE("transaction: isolation, access and deferrable are the modes of BEGIN, in one order") {
    LibpqFake::reset();
    auto storage = makeTransactionStorage();
    auto beginOf = [&storage](auto... options) {
        LibpqProxy::calls.clear();
        LibpqFake::replies = {statusReply(PQTRANS_INTRANS), statusReply(PQTRANS_IDLE)};
        storage.transaction(options..., [] {
            return true;
        });
        const std::vector<std::string> statements = sentStatements();
        REQUIRE(statements.size() == 2);
        REQUIRE(statements[1] == "COMMIT");
        return statements[0];
    };
    REQUIRE(beginOf() == "BEGIN");
    REQUIRE(beginOf(isolation::read_uncommitted) == "BEGIN ISOLATION LEVEL READ UNCOMMITTED");
    REQUIRE(beginOf(isolation::read_committed) == "BEGIN ISOLATION LEVEL READ COMMITTED");
    REQUIRE(beginOf(isolation::repeatable_read) == "BEGIN ISOLATION LEVEL REPEATABLE READ");
    REQUIRE(beginOf(isolation::serializable) == "BEGIN ISOLATION LEVEL SERIALIZABLE");
    REQUIRE(beginOf(access::read_only) == "BEGIN READ ONLY");
    REQUIRE(beginOf(access::read_write) == "BEGIN READ WRITE");
    REQUIRE(beginOf(deferrable()) == "BEGIN DEFERRABLE");
    REQUIRE(beginOf(deferrable(false)) == "BEGIN NOT DEFERRABLE");
    REQUIRE(beginOf(isolation::serializable, access::read_only, deferrable()) ==
            "BEGIN ISOLATION LEVEL SERIALIZABLE, READ ONLY, DEFERRABLE");
    REQUIRE(beginOf(deferrable(), access::read_only, isolation::serializable) ==
            "BEGIN ISOLATION LEVEL SERIALIZABLE, READ ONLY, DEFERRABLE");
    REQUIRE(beginOf(access::read_write, isolation::repeatable_read) ==
            "BEGIN ISOLATION LEVEL REPEATABLE READ, READ WRITE");
    REQUIRE(beginOf(deferrable(false), access::read_only) == "BEGIN READ ONLY, NOT DEFERRABLE");
    REQUIRE(LibpqFake::liveResults == 0);
}

TEST_CASE("transaction in a transaction is a savepoint of it") {
    LibpqFake::reset();
    auto storage = makeTransactionStorage();
    SECTION("true keeps what the inner function did for the outer transaction") {
        LibpqFake::replies = {statusReply(PQTRANS_INTRANS), LibpqFake::Reply{}, tuplesReply()};
        REQUIRE(storage.transaction([&] {
            REQUIRE(storage.transaction([&] {
                storage.set_config("search_path", "app");
                return true;
            }));
            LibpqFake::replies = {statusReply(PQTRANS_IDLE)};
            return true;
        }));
        REQUIRE(sentStatements() == std::vector<std::string>{"BEGIN",
                                                             "SAVEPOINT \"psql_orm_transaction\"",
                                                             "SELECT set_config($1, $2, false)",
                                                             "RELEASE SAVEPOINT \"psql_orm_transaction\"",
                                                             "COMMIT"});
    }
    SECTION("false and an exception roll back to the savepoint; the outer transaction goes on") {
        LibpqFake::replies = {statusReply(PQTRANS_INTRANS)};
        REQUIRE(storage.transaction([&] {
            REQUIRE_FALSE(storage.transaction([] {
                return false;
            }));
            REQUIRE_THROWS_WITH(storage.transaction([]() -> bool {
                throw std::runtime_error("inner");
            }),
                                "inner");
            LibpqFake::replies = {statusReply(PQTRANS_IDLE)};
            return true;
        }));
        REQUIRE(sentStatements() == std::vector<std::string>{"BEGIN",
                                                             "SAVEPOINT \"psql_orm_transaction\"",
                                                             "ROLLBACK TO SAVEPOINT \"psql_orm_transaction\"",
                                                             "RELEASE SAVEPOINT \"psql_orm_transaction\"",
                                                             "SAVEPOINT \"psql_orm_transaction\"",
                                                             "ROLLBACK TO SAVEPOINT \"psql_orm_transaction\"",
                                                             "RELEASE SAVEPOINT \"psql_orm_transaction\"",
                                                             "COMMIT"});
    }
    SECTION("options of a nested transaction: nothing is sent, the outer transaction is rolled back") {
        LibpqFake::replies = {statusReply(PQTRANS_INTRANS)};
        REQUIRE_THROWS_MATCHES(storage.transaction([&] {
            LibpqFake::replies = {statusReply(PQTRANS_IDLE)};
            return storage.transaction(isolation::serializable, [] {
                return true;
            });
        }),
                               std::system_error,
                               isOrmError(orm_error_code::nested_transaction_options));
        REQUIRE(sentStatements() == std::vector<std::string>{"BEGIN", "ROLLBACK"});
    }
    REQUIRE(LibpqFake::transactionStatus == PQTRANS_IDLE);
    REQUIRE(LibpqFake::liveResults == 0);
}

TEST_CASE("transaction aborted by an error the function caught is rolled back, not committed") {
    LibpqFake::reset();
    auto storage = makeTransactionStorage();
    SECTION("transaction") {
        LibpqFake::replies = {statusReply(PQTRANS_INTRANS), errorReply("23505", PQTRANS_INERROR),
                              statusReply(PQTRANS_IDLE)};
        REQUIRE_THROWS_MATCHES(storage.transaction([&] {
            REQUIRE_THROWS_AS(storage.set_config("search_path", "app"), pg_error);
            return true;
        }),
                               std::system_error,
                               isOrmError(orm_error_code::transaction_aborted));
        REQUIRE(sentStatements() ==
                std::vector<std::string>{"BEGIN", "SELECT set_config($1, $2, false)", "ROLLBACK"});
        REQUIRE(LibpqFake::transactionStatus == PQTRANS_IDLE);
    }
    SECTION("savepoint: the outer transaction is back to the savepoint and goes on") {
        LibpqFake::transactionStatus = PQTRANS_INTRANS;
        LibpqFake::replies = {LibpqFake::Reply{}, errorReply("23505", PQTRANS_INERROR), statusReply(PQTRANS_INTRANS)};
        REQUIRE_THROWS_MATCHES(storage.savepoint("import", [&] {
            REQUIRE_THROWS_AS(storage.set_config("search_path", "app"), pg_error);
            return true;
        }),
                               std::system_error,
                               isOrmError(orm_error_code::transaction_aborted));
        REQUIRE(sentStatements() == std::vector<std::string>{"SAVEPOINT \"import\"",
                                                             "SELECT set_config($1, $2, false)",
                                                             "ROLLBACK TO SAVEPOINT \"import\"",
                                                             "RELEASE SAVEPOINT \"import\""});
        REQUIRE(LibpqFake::transactionStatus == PQTRANS_INTRANS);
    }
    SECTION("commit()") {
        LibpqFake::transactionStatus = PQTRANS_INERROR;
        LibpqFake::replies = {statusReply(PQTRANS_IDLE)};
        REQUIRE_THROWS_MATCHES(storage.commit(), std::system_error, isOrmError(orm_error_code::transaction_aborted));
        REQUIRE(sentStatements() == std::vector<std::string>{"ROLLBACK"});
    }
    REQUIRE(LibpqFake::liveResults == 0);
}

TEST_CASE("transaction: a failed COMMIT is rethrown; the server has ended the transaction") {
    LibpqFake::reset();
    auto storage = makeTransactionStorage();
    LibpqFake::replies = {statusReply(PQTRANS_INTRANS), errorReply("40001", PQTRANS_IDLE)};
    REQUIRE_THROWS_MATCHES(storage.transaction(isolation::serializable,
                                               [] {
                                                   return true;
                                               }),
                           pg_error,
                           Catch::Matchers::Predicate<pg_error>([](const pg_error &error) {
                               return error.is_serialization_failure();
                           }));
    REQUIRE(sentStatements() == std::vector<std::string>{"BEGIN ISOLATION LEVEL SERIALIZABLE", "COMMIT"});
    REQUIRE(LibpqFake::liveResults == 0);
}

TEST_CASE("savepoint: the name is quoted; release or roll back to it") {
    LibpqFake::reset();
    auto storage = makeTransactionStorage();
    LibpqFake::transactionStatus = PQTRANS_INTRANS;
    REQUIRE(storage.savepoint("before \"import\"", [] {
        return true;
    }));
    REQUIRE_FALSE(storage.savepoint("before_import", [] {
        return false;
    }));
    REQUIRE(sentStatements() == std::vector<std::string>{"SAVEPOINT \"before \"\"import\"\"\"",
                                                         "RELEASE SAVEPOINT \"before \"\"import\"\"\"",
                                                         "SAVEPOINT \"before_import\"",
                                                         "ROLLBACK TO SAVEPOINT \"before_import\"",
                                                         "RELEASE SAVEPOINT \"before_import\""});
    SECTION("outside a transaction the server refuses it, and nothing else is sent") {
        LibpqFake::transactionStatus = PQTRANS_IDLE;
        LibpqProxy::calls.clear();
        LibpqFake::replies = {errorReply("25P01", PQTRANS_IDLE)};
        bool called = false;
        REQUIRE_THROWS_MATCHES(storage.savepoint("before_import",
                                                 [&called] {
                                                     called = true;
                                                     return true;
                                                 }),
                               pg_error,
                               Catch::Matchers::Predicate<pg_error>([](const pg_error &error) {
                                   return error.code() == sqlstate::no_active_sql_transaction;
                               }));
        REQUIRE_FALSE(called);
        REQUIRE(sentStatements() == std::vector<std::string>{"SAVEPOINT \"before_import\""});
    }
    REQUIRE(LibpqFake::liveResults == 0);
}

TEST_CASE("transaction_guard: commit() explicitly, rollback in the destructor") {
    LibpqFake::reset();
    auto storage = makeTransactionStorage();
    SECTION("commit") {
        LibpqFake::replies = {statusReply(PQTRANS_INTRANS), statusReply(PQTRANS_IDLE)};
        auto guard = storage.transaction_guard(isolation::repeatable_read);
        REQUIRE(guard.is_active());
        guard.commit();
        REQUIRE_FALSE(guard.is_active());
        REQUIRE_THROWS_MATCHES(guard.commit(), std::system_error, isOrmError(orm_error_code::transaction_finished));
        REQUIRE_THROWS_MATCHES(guard.rollback(),
                               std::system_error,
                               isOrmError(orm_error_code::transaction_finished));
        REQUIRE(sentStatements() == std::vector<std::string>{"BEGIN ISOLATION LEVEL REPEATABLE READ", "COMMIT"});
    }
    SECTION("rollback") {
        LibpqFake::replies = {statusReply(PQTRANS_INTRANS), statusReply(PQTRANS_IDLE)};
        auto guard = storage.transaction_guard();
        guard.rollback();
        REQUIRE(sentStatements() == std::vector<std::string>{"BEGIN", "ROLLBACK"});
    }
    SECTION("the destructor rolls back; a moved-from guard does nothing") {
        LibpqFake::replies = {statusReply(PQTRANS_INTRANS), statusReply(PQTRANS_IDLE)};
        {
            auto guard = storage.transaction_guard();
            auto moved = std::move(guard);
            REQUIRE_FALSE(guard.is_active());
            REQUIRE(moved.is_active());
        }
        REQUIRE(sentStatements() == std::vector<std::string>{"BEGIN", "ROLLBACK"});
    }
    SECTION("the destructor does not throw if the rollback fails") {
        LibpqFake::replies = {statusReply(PQTRANS_INTRANS), errorReply("57P01", PQTRANS_IDLE)};
        { auto guard = storage.transaction_guard(); }
        REQUIRE(sentStatements() == std::vector<std::string>{"BEGIN", "ROLLBACK"});
    }
    SECTION("in a transaction: a savepoint") {
        LibpqFake::transactionStatus = PQTRANS_INTRANS;
        { auto guard = storage.transaction_guard(); }
        auto guard = storage.transaction_guard();
        guard.commit();
        REQUIRE(sentStatements() == std::vector<std::string>{"SAVEPOINT \"psql_orm_transaction\"",
                                                             "ROLLBACK TO SAVEPOINT \"psql_orm_transaction\"",
                                                             "RELEASE SAVEPOINT \"psql_orm_transaction\"",
                                                             "SAVEPOINT \"psql_orm_transaction\"",
                                                             "RELEASE SAVEPOINT \"psql_orm_transaction\""});
    }
    REQUIRE(LibpqFake::liveResults == 0);
}

TEST_CASE("begin_transaction, commit, rollback: the statements themselves") {
    LibpqFake::reset();
    auto storage = makeTransactionStorage();
    LibpqFake::replies = {statusReply(PQTRANS_INTRANS), statusReply(PQTRANS_IDLE), statusReply(PQTRANS_INTRANS),
                          statusReply(PQTRANS_IDLE)};
    storage.begin_transaction();
    storage.commit();
    storage.begin_transaction(access::read_only, isolation::serializable, deferrable());
    storage.rollback();
    REQUIRE(sentStatements() == std::vector<std::string>{"BEGIN",
                                                         "COMMIT",
                                                         "BEGIN ISOLATION LEVEL SERIALIZABLE, READ ONLY, DEFERRABLE",
                                                         "ROLLBACK"});
    REQUIRE(LibpqFake::liveResults == 0);
}
