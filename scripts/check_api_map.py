#!/usr/bin/env python3
"""Checks that every public name of psql_orm has a row in docs/api-map.md.

psql_orm repeats the contract of sqlite_orm, so each public name is either the name of sqlite_orm with the file of
the dev/ branch of sqlite_orm where it is declared, or a new name with the date and the reference to the approval of
the owner. The script reads the public API from the amalgamation include/psql_orm/psql_orm.h and compares it with the
map. It fails when

  * a public name has no row in the map;
  * a row names something that is not in the public API (the map does not keep names that are gone);
  * the file of sqlite_orm in a row does not exist, or it does not declare the name of sqlite_orm where its user
    reaches it: in a namespace or in a public section of a class (a mention in a comment, a string, a call or a
    qualifier is not a declaration, nor is one in a function body or in a private or protected section);
  * a new name has no date or no reference to the approval;
  * a row waits for the owner (`pending`) and its name is not one of WAITING_NAMES, the names of the day the map was
    made, or its date is after that day: the list only shrinks;
  * a name has two rows;
  * a public name ends with one of REJECTED_NAMES, the names the owner rejected, whatever its row says.
The rows that wait for the owner and the classes named differently from sqlite_orm are printed on every run.

The public API is
  * every class, enum, alias, function, variable and constant declared in the namespace psql_orm and its namespaces,
    except `internal` and `detail`, and in the global namespace of the header, together with the public members of
    the public classes, at any depth;
  * the classes of `internal` the user works with through the objects the public functions return (the storage, a
    prepared statement, the methods of a column pointer and so on) and their public member functions. Such a class is
    listed in the section "Classes of internal the user works with" of the map; then it and every public member
    function of it need their own rows. Their member types are details of the implementation and are not listed.
Data members of classes are not names of the API, and so neither are their static constexpr data members.
Constructors, destructors, operators, friends and specializations of std:: are not names of their own and are not
listed. Overloads share one row: the map is about names, the signatures are in the code.

    python3 scripts/check_api_map.py --sqlite-orm ../sqlite_orm   checks the map against a checkout of sqlite_orm dev
    python3 scripts/check_api_map.py --list                       prints the public API the script sees
"""

import argparse
import copy
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
HEADER = ROOT / "include" / "psql_orm" / "psql_orm.h"
MAP = ROOT / "docs" / "api-map.md"

PRIVATE_NAMESPACES = {"internal", "detail"}
CLASS_KEYS = {"struct", "class", "union"}
NOT_NAMES = {"decltype", "noexcept", "alignas", "sizeof", "alignof", "static_assert", "requires", "__attribute__",
             "__declspec"}
SPECIFIERS = {"inline", "static", "constexpr", "consteval", "constinit", "extern", "virtual", "explicit", "mutable",
              "typename", "const", "volatile", "unsigned", "signed"}

IDENTIFIER = re.compile(r"[A-Za-z_]\w*")
TOKEN = re.compile(r"#\w+|[A-Za-z_]\w*|\d[\w.']*|::|->|\.\.\.|\S")


# the conditional directives tokenize() keeps with `directives`, by the token each of them leaves
CONDITIONALS = {"if": "#if", "ifdef": "#if", "ifndef": "#if", "elif": "#else", "elifdef": "#else",
                "elifndef": "#else", "else": "#else", "endif": "#endif"}
DIRECTIVES = set(CONDITIONALS.values())


def strip_source(text, directives=False):
    """Blanks out comments, string and character literals and preprocessor lines, keeping the line breaks.

    With `directives` a conditional directive leaves its token instead: #if (also #ifdef, #ifndef), #else (also
    #elif) or #endif.
    """
    out = []
    i = 0
    n = len(text)
    line_start = True
    while i < n:
        c = text[i]
        if line_start and c == "#":
            # a preprocessor directive with its continuation lines
            directive = re.match(r"#\s*(\w+)", text[i:i + 64])
            if directives and directive and directive.group(1) in CONDITIONALS:
                out.append(CONDITIONALS[directive.group(1)] + " ")
            while i < n and text[i] != "\n":
                if text[i] == "\\" and i + 1 < n and text[i + 1] == "\n":
                    out.append("\n")
                    i += 2
                    continue
                i += 1
            continue
        if c == "\n":
            out.append(c)
            line_start = True
            i += 1
            continue
        if c in " \t\r":
            out.append(c)
            i += 1
            continue
        line_start = False
        if text.startswith("//", i):
            while i < n and text[i] != "\n":
                i += 1
            continue
        if text.startswith("/*", i):
            end = text.find("*/", i + 2)
            end = n if end < 0 else end + 2
            out.append("\n" * text.count("\n", i, end) or " ")
            i = end
            continue
        raw = re.match(r'(?:u8|u|U|L)?R"([^(\s]*)\(', text[i:i + 24])
        if raw and (i == 0 or not (text[i - 1].isalnum() or text[i - 1] == "_")):
            close = ")" + raw.group(1) + '"'
            end = text.find(close, i + raw.end())
            end = n if end < 0 else end + len(close)
            out.append('""' + "\n" * text.count("\n", i, end))
            i = end
            continue
        if c in "\"'":
            if c == "'" and i > 0 and text[i - 1].isalnum():
                # a digit separator: 1'000'000
                out.append(c)
                i += 1
                continue
            j = i + 1
            while j < n and text[j] != c:
                j += 2 if text[j] == "\\" else 1
            out.append(c + c)
            i = j + 1
            continue
        out.append(c)
        i += 1
    return "".join(out)


def tokenize(text, directives=False):
    tokens = []
    for number, line in enumerate(strip_source(text, directives).split("\n"), start=1):
        for match in TOKEN.finditer(line):
            tokens.append((match.group(0), number))
    return tokens


class Scope:
    def __init__(self, kind, name, public, visible, access="public"):
        self.kind = kind  # "namespace" or "class"
        self.name = name
        self.public = public  # reachable from outside and outside of internal and detail
        self.visible = visible  # reachable from outside, maybe through internal
        self.access = access


class Declaration:
    def __init__(self, name, kind, line, owner, public, visible):
        self.name = name  # qualified, without psql_orm::
        self.kind = kind
        self.line = line
        self.owner = owner  # the qualified name of the class it is a member of, or None
        self.public = public
        self.visible = visible


def skip_balanced(tokens, i, open_, close):
    """tokens[i] is `open_`; returns the index after the matching `close`."""
    depth = 0
    while i < len(tokens):
        t = tokens[i][0]
        if t == open_:
            depth += 1
        elif t == close:
            depth -= 1
            if depth == 0:
                return i + 1
        i += 1
    return i


def skip_angles(tokens, i):
    """tokens[i] is `<`; returns the index after the matching `>`, ignoring the ones in parentheses."""
    depth = 0
    while i < len(tokens):
        t = tokens[i][0]
        if t in "([{":
            i = skip_balanced(tokens, i, t, {"(": ")", "[": "]", "{": "}"}[t])
            continue
        if t == "<":
            depth += 1
        elif t == ">":
            depth -= 1
            if depth == 0:
                return i + 1
        i += 1
    return i


def strip_prefix(decl):
    """Drops template<...> heads, attributes and the leading specifiers of a declaration."""
    i = 0
    while i < len(decl):
        t = decl[i][0]
        if t == "template" and i + 1 < len(decl) and decl[i + 1][0] == "<":
            i = skip_angles(decl, i + 1)
        elif t == "[" and i + 1 < len(decl) and decl[i + 1][0] == "[":
            i = skip_balanced(decl, i, "[", "]")
        elif t in ("alignas", "__declspec", "__attribute__") and i + 1 < len(decl) and decl[i + 1][0] == "(":
            i = skip_balanced(decl, i + 1, "(", ")")
        else:
            break
    return decl[i:]


def declared_name(decl, class_name):
    """The kind and the name a declaration (without its body) introduces, or None."""
    decl = strip_prefix(decl)
    if not decl:
        return None
    words = [t for t, _ in decl]
    head = words[0]
    if head in ("friend", "static_assert", "public", "private", "protected", "operator"):
        return None
    if head == "using":
        if len(words) > 1 and words[1] == "namespace":
            return None
        if "=" in words:
            return "alias", words[1]
        names = [w for w in words[1:] if IDENTIFIER.fullmatch(w) and w != "typename"]
        if not names or names[-1] == class_name or names[-1] == "operator" or "operator" in words:
            return None
        return "using", names[-1]
    if head == "typedef":
        names = [w for w in words if IDENTIFIER.fullmatch(w)]
        return "alias", names[-1]
    if head in CLASS_KEYS or head == "enum":
        # a forward declaration: struct x;  enum class e : int;
        rest = [w for w in words[1:] if w not in ("class", "struct")]
        rest = strip_prefix([(w, 0) for w in rest])
        if rest and IDENTIFIER.fullmatch(rest[0][0]) and (len(rest) == 1 or rest[1][0] in (":", "<")):
            return ("enum" if head == "enum" else "class"), rest[0][0]
    # a function: the name is the identifier before the first parenthesis outside of <...>
    i = 0
    while i < len(decl):
        t = decl[i][0]
        if t == "operator":
            return None
        if t == "<" and i > 0 and IDENTIFIER.fullmatch(decl[i - 1][0]):
            i = skip_angles(decl, i)
            continue
        if t in ("=", "{", "["):
            break
        if t == "(":
            name = decl[i - 1][0] if i > 0 else ""
            if name in NOT_NAMES:
                i = skip_balanced(decl, i, "(", ")")
                continue
            if not IDENTIFIER.fullmatch(name) or name == class_name or (i > 1 and decl[i - 2][0] == "~"):
                return None
            if i > 1 and decl[i - 2][0] == "::":
                # an out-of-class definition: A::f(...) belongs to the class
                return None
            return "function", name
        i += 1
    # a variable or a data member: the identifier before =, {, [ or the end
    end = len(decl)
    for k, (t, _) in enumerate(decl):
        if t in ("=", "{", "[", ":") and k > 0:
            end = k
            break
    names = [t for t, _ in decl[:end] if IDENTIFIER.fullmatch(t) and t not in SPECIFIERS]
    if len(names) < 2:
        return None
    return "variable", names[-1]


def parse(tokens):
    """Every declaration of the header outside of function bodies, in the order of the header."""
    declarations = []
    stack = [Scope("namespace", "", True, True)]

    def path():
        names = [part for s in stack[1:] for part in s.name.split("::")]
        if names and names[0] == "psql_orm":
            names = names[1:]
        return names

    def outside_psql_orm():
        # std:: and the other libraries; the global namespace itself is part of what the header declares
        return len(stack) > 1 and stack[1].name.split("::")[0] != "psql_orm"

    def record(kind, name, line):
        scope = stack[-1]
        if outside_psql_orm():
            return
        if scope.kind == "class" and kind == "variable":
            return  # data members are not names of the API
        accessible = scope.access == "public"
        owner = "::".join(path()) if scope.kind == "class" else None
        declarations.append(Declaration("::".join(path() + [name]), kind, line, owner,
                                        scope.public and accessible, scope.visible and accessible))

    i = 0
    decl = []
    while i < len(tokens):
        t, line = tokens[i]
        scope = stack[-1]
        if t == "}":
            decl = []
            stack.pop()
            if not stack:
                raise SystemExit(f"{HEADER}: unbalanced braces at line {line}")
            i += 1
            if scope.kind == "class":
                # struct x {...} variable; -- the rest up to ; belongs to the closed class
                while i < len(tokens) and tokens[i][0] != ";":
                    i += 1
                i += 1
            continue
        if t == ";":
            if decl:
                found = declared_name(decl, scope.name)
                if found:
                    record(found[0], found[1], decl[0][1])
            decl = []
            i += 1
            continue
        if not decl and t in ("public", "private", "protected") and i + 1 < len(tokens) and tokens[i + 1][0] == ":":
            scope.access = t
            i += 2
            continue
        if t in ("(", "["):
            # parentheses can hold braces (default arguments, lambdas): they stay in the declaration
            end = skip_balanced(tokens, i, t, ")" if t == "(" else "]")
            decl.extend(tokens[i:end])
            i = end
            continue
        if t == "<" and decl and decl[-1][0] == "template":
            end = skip_angles(tokens, i)
            decl.extend(tokens[i:end])
            i = end
            continue
        if t != "{":
            decl.append((t, line))
            i += 1
            continue
        body = strip_prefix(decl)
        words = [w for w, _ in body]
        if "namespace" in words[:2] and "(" not in words:
            # namespace a::b { opens both with one brace: one scope named a::b
            parts = [w for w in words if IDENTIFIER.fullmatch(w) and w not in ("namespace", "inline")]
            name = "::".join(parts)
            public = scope.public and name != "" and not any(part in PRIVATE_NAMESPACES for part in parts)
            stack.append(Scope("namespace", name, public, True))
            decl = []
            i += 1
            continue
        if words and words[0] in CLASS_KEYS and "(" not in words:
            rest = strip_prefix(body[1:])
            name = rest[0][0] if rest and IDENTIFIER.fullmatch(rest[0][0]) else ""
            specialization = len(rest) > 1 and rest[1][0] == "<"
            if name and not specialization:
                record("class", name, body[0][1])
            accessible = scope.access == "public" and name != "" and not specialization
            stack.append(Scope("class", name or "<anonymous>", scope.public and accessible,
                               scope.visible and accessible, "private" if words[0] == "class" else "public"))
            decl = []
            i += 1
            continue
        if words and words[0] == "enum":
            rest = [w for w in words[1:] if w not in ("class", "struct")]
            if rest and IDENTIFIER.fullmatch(rest[0]):
                record("enum", rest[0], body[0][1])
            i = skip_balanced(tokens, i, "{", "}")
            while i < len(tokens) and tokens[i][0] != ";":
                i += 1
            decl = []
            i += 1
            continue
        paren = words.index("(") if "(" in words else -1
        is_function = paren > 0 and "=" not in words[:paren]
        if is_function:
            # a constructor with member initializers: x(a) : b(a), c{a} {; the brace of c{a} follows a name
            initializers = ":" in words[skip_balanced(body, paren, "(", ")"):]
            if initializers and decl and (IDENTIFIER.fullmatch(decl[-1][0]) or decl[-1][0] == ">") and \
                    decl[-1][0] not in ("const", "noexcept", "override", "final"):
                end = skip_balanced(tokens, i, "{", "}")
                decl.extend(tokens[i:end])
                i = end
                continue
            found = declared_name(decl, scope.name)
            if found:
                record(found[0], found[1], decl[0][1])
            i = skip_balanced(tokens, i, "{", "}")
            decl = []
            continue
        # a brace initializer: int x{1}; x = {...}; or a lambda in an initializer
        end = skip_balanced(tokens, i, "{", "}")
        decl.extend(tokens[i:end])
        i = end
    if len(stack) != 1:
        raise SystemExit(f"{HEADER}: unbalanced braces at the end")
    return declarations


ROW = re.compile(r"^\|(.*)\|\s*$")
NEW = re.compile(r"^new, (\d{4}-\d{2}-\d{2}), (\S.*)$")
PENDING = re.compile(r"^pending, (\d{4}-\d{2}-\d{2}), (\S.*)$")
# the day the map was made: the names of the code of that day that wait for the owner; no later ones
GATE_DATE = "2026-12-19"
# the names of that day that wait for the owner: a name leaves the list when the owner approves it (the row becomes
# `new`) or it leaves the code; no name joins it, whatever date its row carries
WAITING_NAMES = frozenset({
    "get_sqlstate_category",
    "internal::condition_methods::between",
    "internal::condition_methods::iregex_match",
    "internal::condition_methods::is_distinct_from",
    "internal::condition_methods::is_not_distinct_from",
    "internal::condition_methods::is_not_null",
    "internal::condition_methods::is_null",
    "internal::condition_methods::like",
    "internal::condition_methods::not_between",
    "internal::condition_methods::not_ilike",
    "internal::condition_methods::not_like",
    "internal::condition_methods::regex_match",
    "internal::on_conflict_t::where",
    "internal::prepared_statement_t::name",
    "internal::transaction_guard_t::is_active",
    "iregex_match",
    "not_between",
    "not_ilike",
    "not_like",
    "numeric::is_infinite",
    "numeric::is_nan",
    "numeric::str",
    "on_constraint",
    "pg_error_fields",
    "regex_match",
    "uuid::bytes",
    "uuid::bytes_type",
    "uuid::str",
})
# the names the owner rejected: a public name of psql_orm whose last word is one of them fails with any row and any
# status, since the reference to an approval is written by the author of the row; the list only grows
REJECTED_NAMES = frozenset({
    "create_table",  # the owner, 2026-12-19: tables are made by sync_schema only, as in sqlite_orm
    "execute_sql",   # the owner, 2026-12-22: no raw SQL, sqlite_orm has none; everything through the DSL
    "select_sql",    # the owner, 2026-12-22: same
})
CLASS_ITEM = re.compile(r"^- `([^`]+)`")
CLASSES_HEADING = "## Classes of internal the user works with"


def cell(text):
    text = text.strip()
    if text.startswith("`") and text.endswith("`") and len(text) > 1:
        text = text[1:-1]
    return text.strip()


def bare_name(name):
    """internal::storage_t::get<T>(id) -> internal::storage_t::get: the key of a row."""
    out = []
    depth = 0
    for c in name:
        if c in "<(":
            depth += 1
        elif c in ">)":
            depth -= 1
        elif depth == 0:
            out.append(c)
    return "".join(out).strip()


class Row:
    def __init__(self, line, name, sqlite_name, sqlite_file, status, notes):
        self.line = line
        self.name = name
        self.sqlite_name = sqlite_name
        self.sqlite_file = sqlite_file
        self.status = status
        self.notes = notes


def read_map(text):
    """The rows of the tables and the list of the classes of internal; errors of the form."""
    rows = []
    classes = []
    errors = []
    in_classes = False
    for number, line in enumerate(text.split("\n"), start=1):
        if line.startswith("## "):
            in_classes = line.strip() == CLASSES_HEADING
            continue
        if in_classes:
            match = CLASS_ITEM.match(line)
            if match:
                classes.append((number, match.group(1)))
            continue
        match = ROW.match(line)
        if not match:
            continue
        cells = [cell(c) for c in match.group(1).split("|")]
        if not cells[0] or cells[0] == "psql_orm" or set(cells[0]) <= set("-: "):
            continue  # the head of a table and its separator
        if len(cells) != 5:
            errors.append(f"{MAP.name}:{number}: a row has five cells: psql_orm | sqlite_orm | file | status | notes")
            continue
        rows.append(Row(number, *cells))
    return rows, classes, errors


def public_api(declarations, classes):
    """Qualified name -> declaration: the public names and the public members of the given classes of internal."""
    api = {}
    for d in declarations:
        member = d.visible and d.owner in classes and d.kind in ("function", "using")
        if d.public or member or (d.kind == "class" and d.name in classes):
            api.setdefault(d.name, d)
    return api


# the words after which a name followed by ( or = is used, not declared: return f(x); throw e(x); a = new b(x)
NOT_TYPES = {"return", "co_return", "co_yield", "throw", "new", "delete", "else", "case", "do", "sizeof", "alignof",
             "decltype", "noexcept", "typeid", "and", "or", "not", "if", "while", "for", "switch", "using", "typedef"}


def enumerators(tokens):
    """The indices of the tokens that name the enumerators: enum class e : int { a = 1, b };"""
    found = set()
    for i, (t, _) in enumerate(tokens):
        if t != "enum":
            continue
        j = i + 1
        while j < len(tokens) and tokens[j][0] not in ("{", ";"):
            j += 1
        if j >= len(tokens) or tokens[j][0] != "{":
            continue
        end = skip_balanced(tokens, j, "{", "}")
        k = j + 1
        while k < end - 1:
            if IDENTIFIER.fullmatch(tokens[k][0]):
                found.add(k)
            # the rest of the enumerator up to the next comma of this level
            while k < end - 1 and tokens[k][0] != ",":
                if tokens[k][0] in "([{":
                    k = skip_balanced(tokens, k, tokens[k][0], {"(": ")", "[": "]", "{": "}"}[tokens[k][0]])
                else:
                    k += 1
            k += 1
    return found


def reachable(tokens):
    """The indices of the tokens a user of the file reaches: those of namespaces and of the public sections of classes.

    The tokens of a function body, of an initializer, of a lambda and of the private and protected sections of a
    class (the first section of a class is private, of a struct and a union public) are not reachable, and neither
    are the ones of a class nested in such a section. Each branch of #if/#else/#endif starts from the scopes of #if,
    and after #endif the scopes are the ones of the first branch: the branches open and close braces of their own
    (a lambda written twice for two compilers). A brace that closes more than was opened is ignored.
    `tokens` come from tokenize(text, directives=True).
    """
    def reaches(scope):
        kind, opened, public = scope
        return opened and kind != "body" and (kind != "class" or public)

    found = set()
    # each scope: [kind, opened where a user reaches it, the section of a class is public]; the kind is "namespace",
    # "class", "enum" or "body"
    stack = [["namespace", True, True]]
    # each open #if: the scopes where it began and where its first branch ended
    branches = []
    head = 0  # the first token of the current declaration
    for i, (t, _) in enumerate(tokens):
        if t == "#if":
            branches.append([copy.deepcopy(stack), None])
            continue
        if t == "#else":
            if branches:
                if branches[-1][1] is None:
                    branches[-1][1] = stack
                stack = copy.deepcopy(branches[-1][0])
            continue
        if t == "#endif":
            if branches:
                began, first = branches.pop()
                if first is not None:
                    stack = first
            continue
        scope = stack[-1]
        if t == "{":
            words = [w for w, _ in strip_prefix([x for x in tokens[head:i] if x[0] not in DIRECTIVES])]
            inside = reaches(scope) and words.count("(") <= words.count(")")
            if scope[0] == "body" or not words:
                stack.append(["body", False, False])
            elif words[0] in CLASS_KEYS and "=" not in words:
                stack.append(["class", inside, words[0] != "class"])
            elif "enum" in words[:2]:
                stack.append(["enum", inside, True])
            elif ("namespace" in words[:2] and "(" not in words) or words[0] == "extern":
                stack.append(["namespace", inside, True])
            else:
                stack.append(["body", False, False])
            head = i + 1
            continue
        if t == "}":
            if len(stack) > 1:
                stack.pop()
            head = i + 1
            continue
        if t == ";":
            head = i + 1
            continue
        if scope[0] == "class" and all(x[0] in DIRECTIVES for x in tokens[head:i]) and t in ("public", "private", "protected") and \
                i + 1 < len(tokens) and tokens[i + 1][0] == ":":
            scope[2] = t == "public"
            head = i + 2
            continue
        if reaches(scope):
            found.add(i)
    return found


def declared_in(name, text):
    """Whether `text` declares the last word of `name` where a user reaches it; a mention is not enough.

    A declaration is the word after struct/class/union/enum or using (using x = ..., using base::x;), the word of a
    function or of a variable after its type (auto x(...), std::string x(...), constexpr int x = 1, a::b x{}) or an
    enumerator, in a namespace or in a public section of a class (see reachable()). A mention in a comment, a string,
    a call or a qualifier (a::x) is not a declaration, a declaration in a function body or in a private or protected
    section is not public, and an out-of-class definition (void a::x(...) {}) is not one either: the access of a
    member is the one of its declaration in the class. The word is the last one of the name, so a public member of
    the same name in another class of that file also counts.
    """
    word = bare_name(name).split("::")[-1]
    tokens = tokenize(text, directives=True)
    listed = enumerators(tokens)
    public = reachable(tokens)
    for k, (t, _) in enumerate(tokens):
        if t != word or k not in public:
            continue
        if k in listed:
            return True
        following = tokens[k + 1][0] if k + 1 < len(tokens) else ""
        if following == "::":
            continue  # x::y names something in x
        prev = tokens[k - 1][0] if k > 0 else ""
        if prev in CLASS_KEYS or prev == "enum":
            return True
        # the start of the qualified name: a::b::x -> the token before a
        start = k
        while start >= 2 and tokens[start - 1][0] == "::" and IDENTIFIER.fullmatch(tokens[start - 2][0]):
            start -= 2
        before = tokens[start - 1][0] if start > 0 else ""
        if before == "using":
            return True
        if start != k:
            continue  # a::x(...) is a call or an out-of-class definition
        if following == "=" and k + 2 < len(tokens) and tokens[k + 2][0] == "=":
            continue  # x == y
        if following in ("(", "=", "{"):
            if before in (">", "&", "&&", "*") or (IDENTIFIER.fullmatch(before) and before not in NOT_TYPES):
                return True
    return False


def check(declarations, map_text, sqlite_orm, pending=None, renamed=None):
    """The problems of the map; the rows that wait for the owner go to `pending`, the other names to `renamed`."""
    pending = [] if pending is None else pending
    renamed = [] if renamed is None else renamed
    rows, class_items, errors = read_map(map_text)
    classes = {name for _, name in class_items}
    api = public_api(declarations, classes)
    known_classes = {d.name for d in declarations if d.kind == "class"}
    for number, name in class_items:
        if name not in known_classes:
            errors.append(f"{MAP.name}:{number}: {name} is not a class of the header")
    seen = {}
    for row in rows:
        key = bare_name(row.name)
        where = f"{MAP.name}:{row.line}: {row.name}"
        if key in seen:
            errors.append(f"{where}: a second row of the name, the first is at line {seen[key]}")
            continue
        seen[key] = row.line
        if key not in api:
            errors.append(f"{where}: not in the public API of {HEADER.relative_to(ROOT).as_posix()}"
                          " (a name that is gone leaves the map)")
        from_sqlite = bool(row.sqlite_name or row.sqlite_file)
        if from_sqlite == bool(row.status):
            errors.append(f"{where}: either the name and the file of sqlite_orm or the status `new, YYYY-MM-DD, ...`")
            continue
        if row.status:
            waiting = PENDING.match(row.status)
            if waiting:
                if key not in WAITING_NAMES or waiting.group(1) > GATE_DATE:
                    errors.append(f"{where}: `pending` is only for the names of {GATE_DATE} listed in"
                                  " WAITING_NAMES of scripts/check_api_map.py; a new name is"
                                  " `new, YYYY-MM-DD, <where the owner approved it>`")
                else:
                    pending.append(row)
            elif not NEW.match(row.status):
                errors.append(f"{where}: a new name is `new, YYYY-MM-DD, <where the owner approved it>`")
            continue
        if bare_name(row.sqlite_name).split("::")[-1] != key.split("::")[-1]:
            renamed.append(row)
        if not row.sqlite_name or not row.sqlite_file:
            errors.append(f"{where}: the name of sqlite_orm and the file where it is declared go together")
            continue
        if not row.sqlite_file.startswith("dev/"):
            errors.append(f"{where}: the file of sqlite_orm is a path in its dev/, {row.sqlite_file} is not")
            continue
        if sqlite_orm is None:
            continue
        path = sqlite_orm / row.sqlite_file
        if not path.is_file():
            errors.append(f"{where}: {row.sqlite_file} does not exist in sqlite_orm")
        elif not declared_in(row.sqlite_name, path.read_text(encoding="utf-8", errors="replace")):
            errors.append(f"{where}: {bare_name(row.sqlite_name).split('::')[-1]} is not declared in"
                          f" {row.sqlite_file} of sqlite_orm")
    for name, d in sorted(api.items()):
        if name.split("::")[-1] in REJECTED_NAMES:
            errors.append(f"{HEADER.relative_to(ROOT).as_posix()}:{d.line}: {name} ({d.kind}) is a name the owner"
                          " rejected (REJECTED_NAMES of scripts/check_api_map.py): it is not in the public API,"
                          " whatever its row says")
        elif name not in seen:
            errors.append(f"{HEADER.relative_to(ROOT).as_posix()}:{d.line}: {name} ({d.kind}) has no row in"
                          f" {MAP.relative_to(ROOT).as_posix()}")
    return errors


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--sqlite-orm", type=pathlib.Path,
                        help="a checkout of the dev branch of sqlite_orm; without it the files are not checked")
    parser.add_argument("--list", action="store_true", help="print the public API and stop")
    args = parser.parse_args()
    declarations = parse(tokenize(HEADER.read_text(encoding="utf-8")))
    map_text = MAP.read_text(encoding="utf-8") if MAP.is_file() else ""
    if args.list:
        _, class_items, _ = read_map(map_text)
        for name, d in sorted(public_api(declarations, {n for _, n in class_items}).items()):
            print(f"{d.kind}\t{name}")
        return
    if args.sqlite_orm is not None and not (args.sqlite_orm / "dev").is_dir():
        sys.exit(f"{args.sqlite_orm} is not a checkout of sqlite_orm: there is no dev/ in it")
    pending = []
    renamed = []
    errors = check(declarations, map_text, args.sqlite_orm, pending, renamed)
    if args.sqlite_orm is None:
        errors.append("the files of sqlite_orm were not checked: pass --sqlite-orm")
    if renamed:
        print(f"{len(renamed)} name(s) of a class or a member differ from sqlite_orm:")
        for row in renamed:
            print(f"  {row.name} <- sqlite_orm {row.sqlite_name}")
    if pending:
        print(f"{len(pending)} name(s) wait for the word of the owner:")
        for row in pending:
            print(f"  {row.name}: {PENDING.match(row.status).group(2)}")
    for error in errors:
        print(error, file=sys.stderr)
    if errors:
        sys.exit(f"{len(errors)} problem(s) in {MAP.relative_to(ROOT).as_posix()}")
    print(f"{MAP.relative_to(ROOT).as_posix()}: every public name of psql_orm has its row")


if __name__ == "__main__":
    main()
