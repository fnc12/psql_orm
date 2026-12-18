# psql_orm

A header-only C++ ORM for PostgreSQL, built the way [sqlite_orm](https://github.com/fnc12/sqlite_orm) is built: the
schema is declared in C++ over plain structs, queries are C++ expressions serialized to SQL, results come back as
structs. It talks to the server through libpq. Site: [psqlorm.org](https://psqlorm.org).

**Status: early development.** The API is fixed in advance in [docs/api-plan.md](docs/api-plan.md) and implemented
one feature at a time in the order of its section 11. What works today is the 2023 core: `make_storage`,
`make_table`, `make_column`, `primary_key()`, `insert`, `update`, `get`, `get_all`, `remove`, `remove_all`, `begin`,
`end`. Until the parameters of item 3 land, values are still written into the SQL text without escaping: do not pass
untrusted input.

```cpp
#include <psql_orm/psql_orm.h>

struct User {
    int id = 0;
    std::string name;
};

int main() {
    using namespace psql_orm;
    auto storage = make_storage("host=localhost dbname=app",
                                make_table<User>("users",
                                                 make_column("id", &User::id, primary_key()),
                                                 make_column("name", &User::name)));
    storage.connect();
    storage.insert(User{1, "Ann"});
    User user = storage.get<User>(1);
    std::vector<User> users = storage.get_all<User>();
}
```

## Requirements

- C++17: GCC 9, Clang with libc++ 8 (Xcode 11), Visual Studio 2017 15.9 or newer (docs/api-plan.md, D1).
- libpq 14 or newer (D3): `libpq-dev` on Debian and Ubuntu, `libpq-devel` on Fedora, `brew install libpq` on macOS,
  the PostgreSQL installer on Windows.

## Using it

The library is one header, `include/psql_orm/psql_orm.h`. With CMake:

```cmake
add_subdirectory(psql_orm)  # or: find_package(psql_orm CONFIG REQUIRED) after `cmake --install`
target_link_libraries(app PRIVATE psql_orm::psql_orm)
```

`psql_orm::psql_orm` brings the include directory, C++17 and libpq (`PostgreSQL::PostgreSQL`, found by
`find_package(PostgreSQL)` or `pkg-config libpq`; point CMake at a non-standard libpq with `-DPostgreSQL_ROOT=...` or
`-DCMAKE_PREFIX_PATH=...`).

## Developing

The sources are the split headers under `dev/`; `include/psql_orm/psql_orm.h` is generated from them and committed.
After changing `dev/`, regenerate it:

```sh
python3 scripts/amalgamate.py
```

Build and run the tests (in one thread):

```sh
cmake -S . -B build
cmake --build build -j1
ctest --test-dir build --output-on-failure
```

ctest runs four tests:

| Test | What it checks | Needs |
| --- | --- | --- |
| `amalgamation_up_to_date` | `include/psql_orm/psql_orm.h` is what `scripts/amalgamate.py` generates | Python 3 |
| `header_check` | the amalgamated header compiles alone and its storage works without a connection | — |
| `unit` | Catch2 tests that need no server | Catch2 3 (fetched if not installed) |
| `integration` | Catch2 tests tagged `[integration]`, against a real server | PostgreSQL |

The integration tests connect with the libpq connection string in `PSQL_ORM_TEST_CONNINFO`; when it is not set, libpq
takes `PGHOST`, `PGPORT`, `PGUSER`, `PGPASSWORD`, `PGDATABASE` and its defaults. They drop and create a table `t`, so
give them a database of their own. A disposable server:

```sh
docker run -d --name psql_orm_test -e POSTGRES_PASSWORD=psql_orm -p 5432:5432 postgres:19
export PSQL_ORM_TEST_CONNINFO="host=localhost user=postgres password=psql_orm dbname=postgres"
```

Without a server, run `ctest --test-dir build -LE integration`.

CI (`.github/workflows/ci.yml`) builds every pull request with the compilers of D1 (the minimums, the minimums of the
asynchronous part and current versions) on Linux, macOS and Windows, and runs the integration tests against the oldest
and the newest supported PostgreSQL.

## License

psql_orm has two licenses, like sqlite_orm:

- [GNU AGPL-3.0](LICENSE) for open-source software;
- a commercial license ([COMM-LICENSE](COMM-LICENSE)) for closed-source software, after purchase: see
  [psqlorm.org/pricing-and-license](https://psqlorm.org/pricing-and-license/) or write to fnc12@me.com.
