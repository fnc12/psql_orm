#include <catch2/catch_all.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <system_error>
#include <variant>
#include <vector>

#include "LibpqFake.hpp"
#include "LibpqProxy.hpp"
#include "psql_orm.hpp"
#include "../tests_common.hpp"

using namespace psql_orm;

namespace {
    enum class Mood { calm, angry };

    struct Note {
        int32_t id = 0;
        Mood mood = Mood::calm;
        std::vector<Mood> history;
        std::vector<int32_t> scores;
    };

    struct Plain {
        int32_t id = 0;
    };

    auto makeNotesStorage() {
        return make_storage("dbname=app",
                            LibpqFake::make(),
                            make_table<Note>("notes",
                                             make_column("id", &Note::id, primary_key()),
                                             make_column("mood", &Note::mood),
                                             make_column("history", &Note::history),
                                             make_column("scores", &Note::scores)),
                            make_enum<Mood>("mood", {{Mood::calm, "calm"}, {Mood::angry, "angry"}}));
    }

    LibpqFake::Reply rows(std::vector<Oid> columnTypes, std::vector<std::vector<std::optional<std::string>>> values) {
        LibpqFake::Reply reply;
        reply.status = PGRES_TUPLES_OK;
        reply.columnTypes = std::move(columnTypes);
        reply.rows = std::move(values);
        return reply;
    }

    LibpqProxy::PQexecParamsCall statement(std::string sql,
                                           std::vector<Oid> types = {},
                                           std::vector<std::optional<std::string>> values = {}) {
        std::vector<int> formats(values.size(), 1);
        return {LibpqFake::connection(), std::move(sql), std::move(types), std::move(values), std::move(formats), 1};
    }

    //  every PQexec, PQexecParams and PQprepare, in order
    std::vector<LibpqProxy::Call> sentCalls() {
        std::vector<LibpqProxy::Call> result;
        for (const LibpqProxy::Call &call: LibpqProxy::calls) {
            if (std::holds_alternative<LibpqProxy::PQexecParamsCall>(call) ||
                std::holds_alternative<LibpqProxy::PQexecCall>(call) ||
                std::holds_alternative<LibpqProxy::PQprepareCall>(call)) {
                result.push_back(call);
            }
        }
        return result;
    }

    std::string int32(char last) {
        return std::string(3, '\0') + last;
    }

    std::string bigint(std::uint32_t value) {
        std::string result(4, '\0');
        for (int shift = 24; shift >= 0; shift -= 8) {
            result.push_back(char((value >> shift) & 0xFF));
        }
        return result;
    }

    const std::string lookUpSql = "SELECT to_regtype(\"name\")::oid::bigint FROM unnest($1) WITH ORDINALITY AS "
                                  "\"names\"(\"name\", \"position\") ORDER BY \"position\"";

    //  text[] {"mood", "mood"[]}, the names of the types of the storage
    const std::string lookUpNames = binary("\0\0\0\1\0\0\0\0\0\0\0\x19\0\0\0\2\0\0\0\1"
                                           "\0\0\0\6\"mood\"\0\0\0\x08\"mood\"[]");

    LibpqProxy::PQexecParamsCall lookUp() {
        return statement(lookUpSql, {1009}, {lookUpNames});
    }

    //  "mood" is 16385 and "mood"[] 16384 in the database
    LibpqFake::Reply foundTypes() {
        return rows({20}, {{bigint(16385)}, {bigint(16384)}});
    }

    //  {angry} of "mood"[], the element type written in
    const std::string angryHistory = binary("\0\0\0\1\0\0\0\0\0\0\x40\x01\0\0\0\1\0\0\0\1\0\0\0\5angry");

    //  {} of integer[]
    const std::string noScores = binary("\0\0\0\0\0\0\0\0\0\0\0\x17");

    auto isTypeMismatch(std::string message) {
        return Catch::Matchers::Predicate<std::system_error>([message](const std::system_error &error) {
            return error.code() == orm_error_code::type_mismatch && std::string(error.what()) == message;
        });
    }
}

TEST_CASE("named types: the storage looks up its enums when it connects, after on_open") {
    LibpqFake::reset();
    auto storage = makeNotesStorage();
    bool opened = false;
    storage.on_open = [&opened](PGconn *) {
        opened = true;
    };
    LibpqFake::replies.push_back(foundTypes());
    storage.open();
    REQUIRE(opened);
    REQUIRE(sentCalls() == std::vector<LibpqProxy::Call>{lookUp()});
    REQUIRE(LibpqFake::liveResults == 0);

    SECTION("parameters carry the OIDs found, an array of an enum its element type") {
        LibpqProxy::calls.clear();
        LibpqFake::replies.push_back(rows({23}, {{int32('\7')}}));
        storage.insert(Note{7, Mood::calm, {Mood::angry}, {}});
        REQUIRE(sentCalls() ==
                std::vector<LibpqProxy::Call>{
                    statement("INSERT INTO \"notes\" (\"id\", \"mood\", \"history\", \"scores\") VALUES ($1, $2, $3, "
                              "$4) RETURNING \"id\"",
                              {23, 16385, 16384, 1007},
                              {int32('\7'), std::string("calm"), angryHistory, noScores}),
                });
    }
    SECTION("result columns are checked against the OIDs found") {
        LibpqProxy::calls.clear();
        LibpqFake::replies.push_back(
            rows({23, 16385, 16384, 1007}, {{int32('\7'), std::string("angry"), angryHistory, noScores}}));
        const std::vector<Note> notes = storage.get_all<Note>();
        REQUIRE(notes.size() == 1);
        REQUIRE(notes[0].mood == Mood::angry);
        REQUIRE(notes[0].history == std::vector<Mood>{Mood::angry});
        REQUIRE(notes[0].scores.empty());

        LibpqFake::replies.push_back(rows({23, 25, 16384, 1007}, {}));
        REQUIRE_THROWS_MATCHES(storage.get_all<Note>(),
                               std::system_error,
                               isTypeMismatch("column \"mood\": type OID 25 received, 16385 (\"mood\") expected: "
                                              "Type of a result column does not match the C++ type"));
    }
    SECTION("a prepared statement is prepared with the OIDs found") {
        LibpqProxy::calls.clear();
        auto prepared = storage.prepare(get_all<Note>(where(c(&Note::mood) == Mood::angry)));
        REQUIRE(sentCalls() ==
                std::vector<LibpqProxy::Call>{LibpqProxy::PQprepareCall{
                    LibpqFake::connection(),
                    "psql_orm_1",
                    "SELECT \"id\", \"mood\", \"history\", \"scores\" FROM \"notes\" WHERE \"notes\".\"mood\" = $1",
                    {16385}}});
    }
    SECTION("iterate sends the OIDs found and checks the result columns against them") {
        LibpqProxy::calls.clear();
        LibpqFake::replies.push_back(
            rows({23, 16385, 16384, 1007}, {{int32('\7'), std::string("angry"), angryHistory, noScores}}));
        std::vector<Note> notes;
        for (const Note &note: storage.iterate<Note>(where(c(&Note::mood) == Mood::angry))) {
            notes.push_back(note);
        }
        REQUIRE(notes.size() == 1);
        REQUIRE(notes[0].mood == Mood::angry);
        REQUIRE(notes[0].history == std::vector<Mood>{Mood::angry});
        std::vector<LibpqProxy::Call> sent;
        for (const LibpqProxy::Call &call: LibpqProxy::calls) {
            if (std::holds_alternative<LibpqProxy::PQsendQueryParamsCall>(call)) {
                sent.push_back(call);
            }
        }
        REQUIRE(sent == std::vector<LibpqProxy::Call>{LibpqProxy::PQsendQueryParamsCall{
                            LibpqFake::connection(),
                            "SELECT \"id\", \"mood\", \"history\", \"scores\" FROM \"notes\" WHERE "
                            "\"notes\".\"mood\" = $1",
                            {16385},
                            {std::string("angry")},
                            {1},
                            1}});
        REQUIRE(LibpqFake::liveResults == 0);

        LibpqFake::replies.push_back(
            rows({23, 25, 16384, 1007}, {{int32('\7'), std::string("angry"), angryHistory, noScores}}));
        auto view = storage.iterate<Note>();
        REQUIRE_THROWS_MATCHES(view.begin(),
                               std::system_error,
                               isTypeMismatch("column \"mood\": type OID 25 received, 16385 (\"mood\") expected: "
                                              "Type of a result column does not match the C++ type"));
    }
    SECTION("reset looks them up again") {
        LibpqProxy::calls.clear();
        LibpqFake::replies.push_back(rows({20}, {{bigint(17001)}, {bigint(17000)}}));
        storage.reset();
        REQUIRE(sentCalls() == std::vector<LibpqProxy::Call>{lookUp()});
        LibpqProxy::calls.clear();
        storage.remove_all<Note>(where(c(&Note::mood) == Mood::calm));
        REQUIRE(sentCalls() ==
                std::vector<LibpqProxy::Call>{statement("DELETE FROM \"notes\" WHERE \"notes\".\"mood\" = $1",
                                                        {17001},
                                                        {std::string("calm")})});
    }
}

TEST_CASE("named types: a type not in the database is looked up again when it is used") {
    LibpqFake::reset();
    auto storage = makeNotesStorage();
    LibpqFake::replies.push_back(rows({20}, {{std::nullopt}, {std::nullopt}}));
    storage.open();
    LibpqProxy::calls.clear();

    SECTION("created since: found") {
        LibpqFake::replies.push_back(rows({20}, {{bigint(16385)}}));
        LibpqFake::replies.push_back(LibpqFake::Reply{});
        storage.remove_all<Note>(where(c(&Note::mood) == Mood::calm));
        REQUIRE(sentCalls() ==
                std::vector<LibpqProxy::Call>{
                    statement(lookUpSql, {1009}, {binary("\0\0\0\1\0\0\0\0\0\0\0\x19\0\0\0\1\0\0\0\1\0\0\0\6\"mood\"")}),
                    statement("DELETE FROM \"notes\" WHERE \"notes\".\"mood\" = $1", {16385}, {std::string("calm")}),
                });
    }
    SECTION("still missing: type_mismatch before the statement is sent") {
        LibpqFake::replies.push_back(rows({20}, {{std::nullopt}}));
        REQUIRE_THROWS_MATCHES(storage.remove_all<Note>(where(c(&Note::mood) == Mood::calm)),
                               std::system_error,
                               isTypeMismatch("type \"mood\" is not in the database: "
                                              "Type of a result column does not match the C++ type"));
        REQUIRE(sentCalls().size() == 1);
    }
    SECTION("a result column of the type") {
        LibpqFake::replies.push_back(rows({23, 16385, 16384, 1007}, {}));
        REQUIRE_THROWS_MATCHES(storage.get_all<Note>(),
                               std::system_error,
                               isTypeMismatch("column \"mood\": type OID 16385 received, type \"mood\" expected, it is "
                                              "not in the database: "
                                              "Type of a result column does not match the C++ type"));
    }
}

TEST_CASE("named types: a failed look-up closes the connection") {
    LibpqFake::reset();
    auto storage = makeNotesStorage();
    LibpqFake::Reply failure;
    failure.status = PGRES_FATAL_ERROR;
    failure.errorFields[PG_DIAG_MESSAGE_PRIMARY] = "out of memory";
    LibpqFake::replies.push_back(failure);
    REQUIRE_THROWS_AS(storage.open(), pg_error);
    REQUIRE_FALSE(storage.is_open());
}

TEST_CASE("named types: a storage without them sends nothing when it connects") {
    LibpqFake::reset();
    auto storage =
        make_storage("dbname=app", LibpqFake::make(), make_table<Plain>("plain", make_column("id", &Plain::id)));
    storage.open();
    REQUIRE(sentCalls().empty());
}
