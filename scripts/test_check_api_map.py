#!/usr/bin/env python3
"""Tests of scripts/check_api_map.py: what it takes for the public API and what it reports about the map.

    python3 scripts/test_check_api_map.py
"""

import pathlib
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True  # no __pycache__ in the source tree
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))

import check_api_map  # noqa: E402

HEADER = '''
#include <string>
struct libpq_api {
    libpq_api();
    int (*PQstatus)(const void *conn);
};
namespace std {
    template<> struct hash<psql_orm::uuid> { std::size_t operator()(const psql_orm::uuid &) const; };
}
namespace psql_orm {
    enum class isolation { read_committed, serializable };
    using bytes = std::string;
    inline constexpr int version = 1;
    class uuid {
      public:
        using bytes_type = int;
        uuid() = default;
        explicit uuid(int value) : value(value), other{value} {}
        std::string str() const { return "{" + std::string(")") + "}"; }
        bool operator==(const uuid &other) const;
        friend bool operator<(const uuid &, const uuid &);
      private:
        int value;
        int other;
        void hidden();
    };
    namespace internal {
        struct helper { void detail(); };
        template<class ...Ts>
        struct storage_t {
            using tables_type = int;
            template<class O, std::enable_if_t<(sizeof(O) > 2), bool> = true>
            void insert(const O &object) {
                auto f = [](int x) { return x; };
                if (f(1)) { return; }
            }
            using base::drop_table;
          private:
            void insert_sql();
        };
        inline void storage_base_free(int) {}
    }
    template<class ...Ts>
    internal::storage_t<Ts...> make_storage(std::string conninfo, Ts ...tables) {
        return {};
    }
    template<class T>
    struct type_traits;
    template<>
    struct type_traits<int> { static int oid(); };
    /* struct commented_out { }; */
    // void commented();
    inline const char *text = R"(struct in_raw_string { };)";
}
'''

MAP_HEAD = "| psql_orm | sqlite_orm | file in sqlite_orm | status | notes |\n|---|---|---|---|---|\n"
CLASSES = "\n## Classes of internal the user works with\n\n- `internal::storage_t`\n"


def names(classes=()):
    declarations = check_api_map.parse(check_api_map.tokenize(HEADER))
    return set(check_api_map.public_api(declarations, set(classes)))


class PublicApi(unittest.TestCase):
    def test_public_names(self):
        self.assertEqual(names(), {"libpq_api", "isolation", "bytes", "version", "uuid", "uuid::bytes_type",
                                   "uuid::str", "make_storage", "type_traits", "text"})

    def test_classes_of_internal_add_their_member_functions(self):
        self.assertEqual(names({"internal::storage_t"}) - names(),
                         {"internal::storage_t", "internal::storage_t::insert", "internal::storage_t::drop_table"})

    def test_other_classes_of_internal_stay_out(self):
        self.assertNotIn("internal::helper::detail", names({"internal::storage_t"}))
        self.assertNotIn("internal::storage_base_free", names({"internal::storage_t"}))


def run_check(rows, classes="", files=None, header=HEADER):
    declarations = check_api_map.parse(check_api_map.tokenize(header))
    with tempfile.TemporaryDirectory() as directory:
        root = pathlib.Path(directory)
        for path, text in (files or {"dev/storage.h": "struct storage_t { void insert(); };"}).items():
            (root / path).parent.mkdir(parents=True, exist_ok=True)
            (root / path).write_text(text)
        pending = []
        errors = check_api_map.check(declarations, MAP_HEAD + "".join(rows) + classes, root, pending)
        return errors, pending


NEW = "new, 2026-12-17, the plan"
FULL = [f"| `{name}` |  |  | {NEW} |  |\n" for name in
        ("libpq_api", "isolation", "bytes", "version", "uuid", "uuid::bytes_type", "uuid::str", "type_traits", "text")]
STORAGE = "| `make_storage` | `make_storage` | `dev/storage.h` |  |  |\n"


class Check(unittest.TestCase):
    def test_a_complete_map_passes(self):
        self.assertEqual(run_check(FULL + [STORAGE], files={"dev/storage.h": "auto make_storage();"}), ([], []))

    def test_a_name_without_a_row(self):
        errors, _ = run_check(FULL)
        self.assertEqual(len(errors), 1)
        self.assertIn("make_storage (function) has no row", errors[0])

    def test_a_row_of_a_name_that_is_not_in_the_api(self):
        errors, _ = run_check(FULL + [STORAGE, f"| `internal::storage_t::create_table` |  |  | {NEW} |  |\n"],
                              files={"dev/storage.h": "auto make_storage();"})
        self.assertEqual(len(errors), 1)
        self.assertIn("internal::storage_t::create_table: not in the public API", errors[0])

    def test_a_file_of_sqlite_orm_that_does_not_exist(self):
        errors, _ = run_check(FULL + ["| `make_storage` | `make_storage` | `dev/execution/storage.h` |  |  |\n"])
        self.assertEqual(len(errors), 1)
        self.assertIn("dev/execution/storage.h does not exist in sqlite_orm", errors[0])

    def test_a_name_that_is_not_in_the_file_of_sqlite_orm(self):
        errors, _ = run_check(FULL + [STORAGE], files={"dev/storage.h": "auto make_storages();"})
        self.assertEqual(len(errors), 1)
        self.assertIn("make_storage is not declared in dev/storage.h of sqlite_orm", errors[0])

    def test_a_name_the_file_of_sqlite_orm_only_mentions(self):
        for text in ("// auto make_storage();",
                     "/* struct make_storage {}; */",
                     'const char *s = "auto make_storage();";',
                     "auto storage = make_storage(\"db\");",
                     "void f() { return internal::make_storage(1, make_storage(2)); }",
                     "using make_storage_t = decltype(make_storage());",
                     "using make_storage::type;",
                     "if (make_storage == other) {}",
                     "void storage_t::make_storage() {}",
                     "void f() { int make_storage = 1; }",
                     "auto f = [] { auto make_storage(int); };"):
            with self.subTest(text=text):
                errors, _ = run_check(FULL + [STORAGE], files={"dev/storage.h": text})
                self.assertEqual(len(errors), 1)
                self.assertIn("make_storage is not declared in dev/storage.h of sqlite_orm", errors[0])

    def test_the_declarations_of_a_name(self):
        for text in ("struct make_storage {};",
                     "template<class T> class make_storage;",
                     "enum class make_storage : int { a };",
                     "enum class e { a, make_storage = 2, b };",
                     "enum e { make_storage };",
                     "using make_storage = int;",
                     "using base::make_storage;",
                     "template<class... T> auto make_storage(std::string f, T... t) -> storage_t<T...>;",
                     "template<class O, std::enable_if_t<(sizeof(O) > 2), bool> = true>\n"
                     "internal::storage_t<O> make_storage(O o) { return {o}; }",
                     "const std::string &make_storage() const;",
                     "SQLITE_ORM_INLINE_VAR constexpr int make_storage = 1;",
                     "inline constexpr internal::make_storage_t make_storage{};"):
            with self.subTest(text=text):
                errors, _ = run_check(FULL + [STORAGE], files={"dev/storage.h": text})
                self.assertEqual(errors, [])

    def test_a_name_sqlite_orm_declares_out_of_reach(self):
        for text in ("class s { void make_storage(); };",
                     "struct s { private: void make_storage(); };",
                     "struct s { protected: void make_storage(); };",
                     "union s { private: void make_storage(); };",
                     "struct s { public: void a() {} private: template<class O> void make_storage() {} };",
                     "struct s { private: struct n { void make_storage(); }; };",
                     "class s { enum e { make_storage }; };",
                     "struct s { private: using make_storage = int; };"):
            with self.subTest(text=text):
                errors, _ = run_check(FULL + [STORAGE], files={"dev/storage.h": text})
                self.assertEqual(len(errors), 1)
                self.assertIn("make_storage is not declared in dev/storage.h of sqlite_orm", errors[0])

    def test_a_name_sqlite_orm_declares_in_a_public_section(self):
        for text in ("struct s { private: int a; public: void make_storage(); };",
                     "class s { int a; public: void make_storage(); };",
                     "class s { public: struct n { void make_storage(); }; };",
                     "class s : public base { public:\n#if A\n  void f() { auto l = [](int) {\n#else\n"
                     "  void f() { auto l = [] {\n#endif\n  }; }\n  void make_storage();\n};",
                     "#ifdef A\nclass s {\n#else\nclass s : b {\n#endif\n public: void make_storage(); };",
                     "struct s {\n#if A\n public:\n#endif\n void make_storage(); };",
                     "class s { public: enum e { make_storage }; };"):
            with self.subTest(text=text):
                errors, _ = run_check(FULL + [STORAGE], files={"dev/storage.h": text})
                self.assertEqual(errors, [])

    def test_a_name_the_owner_rejected_fails_with_any_row(self):
        header = HEADER.replace("            using base::drop_table;\n",
                                "            using base::drop_table;\n            template<class O> void create_table() {}\n")
        storage = "| `internal::storage_t` | `storage_t` | `dev/storage.h` |  |  |\n"
        drop = "| `internal::storage_t::drop_table` | `storage_t::drop_table` | `dev/storage.h` |  |  |\n"
        insert = "| `internal::storage_t::insert` | `storage_t::insert` | `dev/storage.h` |  |  |\n"
        files = {"dev/storage.h": "auto make_storage(); struct storage_t { void insert(); void drop_table();"
                                  " void create_table(); };"}
        for row in ("| `internal::storage_t::create_table` |  |  | new, 2026-12-20, the owner on #1 |  |\n",
                    "| `internal::storage_t::create_table` | `storage_t::create_table` | `dev/storage.h` |  |  |\n",
                    "| `internal::storage_t::create_table` |  |  | pending, 2026-12-19, ask |  |\n",
                    ""):
            with self.subTest(row=row):
                errors, _ = run_check(FULL + [STORAGE, storage, drop, insert, row], CLASSES, files, header)
                rejected = [e for e in errors if "internal::storage_t::create_table (function) is a name the owner"
                            " rejected" in e]
                self.assertEqual(len(rejected), 1, errors)

    def test_a_new_name_needs_a_date_and_an_approval(self):
        rows = FULL[1:] + [STORAGE, "| `libpq_api` |  |  | new |  |\n"]
        errors, _ = run_check(rows, files={"dev/storage.h": "auto make_storage();"})
        self.assertEqual(len(errors), 1)
        self.assertIn("a new name is `new, YYYY-MM-DD, <where the owner approved it>`", errors[0])

    def test_a_row_is_either_sqlite_orm_or_new(self):
        rows = FULL[1:] + [STORAGE, f"| `libpq_api` | `libpq_api` | `dev/storage.h` | {NEW} |  |\n"]
        errors, _ = run_check(rows, files={"dev/storage.h": "auto make_storage(); struct libpq_api;"})
        self.assertEqual(len(errors), 1)
        self.assertIn("either the name and the file of sqlite_orm or the status", errors[0])

    def test_pending_rows_are_listed_and_only_of_the_day_of_the_map(self):
        rows = [row for row in FULL if not row.startswith("| `uuid::str`")] + [STORAGE]
        errors, pending = run_check(rows + ["| `uuid::str` |  |  | pending, 2026-12-19, ask |  |\n"],
                                    files={"dev/storage.h": "auto make_storage();"})
        self.assertEqual((errors, [row.name for row in pending]), ([], ["uuid::str"]))
        errors, _ = run_check(rows + ["| `uuid::str` |  |  | pending, 2026-12-20, ask |  |\n"],
                              files={"dev/storage.h": "auto make_storage();"})
        self.assertEqual(len(errors), 1)
        self.assertIn("`pending` is only for the names of 2026-12-19 listed in WAITING_NAMES", errors[0])

    def test_pending_is_closed_to_a_new_name_whatever_its_date(self):
        errors, pending = run_check(FULL[1:] + [STORAGE, "| `libpq_api` |  |  | pending, 2026-12-01, ask |  |\n"],
                                    files={"dev/storage.h": "auto make_storage();"})
        self.assertEqual(pending, [])
        self.assertEqual(len(errors), 1)
        self.assertIn("libpq_api: `pending` is only for the names of 2026-12-19 listed in WAITING_NAMES", errors[0])

    def test_the_waiting_names_are_the_pending_rows_of_the_map(self):
        rows, _, _ = check_api_map.read_map(check_api_map.MAP.read_text(encoding="utf-8"))
        waiting = {check_api_map.bare_name(row.name) for row in rows if row.status.startswith("pending")}
        self.assertEqual(waiting, check_api_map.WAITING_NAMES)

    def test_a_second_row_of_a_name(self):
        errors, _ = run_check(FULL + [STORAGE, STORAGE], files={"dev/storage.h": "auto make_storage();"})
        self.assertEqual(len(errors), 1)
        self.assertIn("a second row of the name", errors[0])

    def test_a_class_of_internal_needs_rows_of_its_own_and_of_its_members(self):
        errors, _ = run_check(FULL + [STORAGE], CLASSES, files={"dev/storage.h": "auto make_storage();"})
        self.assertEqual(sorted(e.split(": ", 1)[1] for e in errors), [
            "internal::storage_t (class) has no row in docs/api-map.md",
            "internal::storage_t::drop_table (using) has no row in docs/api-map.md",
            "internal::storage_t::insert (function) has no row in docs/api-map.md",
        ])

    def test_a_listed_class_that_is_not_in_the_header(self):
        errors, _ = run_check(FULL + [STORAGE], "\n## Classes of internal the user works with\n\n- `internal::nope`\n",
                              files={"dev/storage.h": "auto make_storage();"})
        self.assertEqual(len(errors), 1)
        self.assertIn("internal::nope is not a class of the header", errors[0])

    def test_the_map_of_the_repository_names_every_public_name(self):
        declarations = check_api_map.parse(check_api_map.tokenize(check_api_map.HEADER.read_text(encoding="utf-8")))
        errors = check_api_map.check(declarations, check_api_map.MAP.read_text(encoding="utf-8"), None)
        self.assertEqual(errors, [])


if __name__ == "__main__":
    unittest.main()
