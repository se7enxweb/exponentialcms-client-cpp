#!/usr/bin/env python3
"""Generates the C++ layer of the Exponential client from the kernel's contract.

    CONTRACT=core|extended python3 scripts/generate.py [schema] [output root]
    (default: schema/exponential-$CONTRACT.openapi.json with CONTRACT core, the repository root)

It runs on the development host (Python 3, no packages) and its output is committed, so building the client needs no
Python. It walks the contract the way the generators of the other C and C++ clients (C, Qt, C++/WinRT) do, so the
types have the same names and fields, and writes three files:

    include/exponential/types.hpp       a struct exponential::<Name> per object schema, with raw (the JSON object it
                                        was read from) and a field per property; enum class ProblemCode
    include/exponential/operations.hpp  a <OperationId>Params struct per operation with optional parameters, and
                                        a <OperationId>Body struct per request body, and detail::Operations, the
                                        base of Client: a member function per operation (GET, POST, PUT, PATCH,
                                        DELETE)
    src/api.cpp                         the decoders (detail::read) and the operations

The field types:

    string                    std::optional<std::string>       nullopt when null, absent or of another type
    integer                   std::optional<std::int64_t>
    number                    std::optional<double>
    boolean                   std::optional<bool>
    object schema ($ref)      std::shared_ptr<<Name>>          also oneOf [$ref, null]; nullptr when null or absent
    inline object             std::shared_ptr<<Owner><Field>>  a struct of its own
    array of strings/ints     std::vector<std::string> / std::vector<std::int64_t>
    array of object schemas   std::vector<<Name>>
    anything else             nlohmann::json                   (free objects, unions, lists of lists)

The operations: path parameters and required query parameters are arguments, then the request body (a
<OperationId>Body with a std::optional member per property and a chainable set_<name>(), sent as JSON; only the
members that are set are written); the optional query parameters and the header parameters (If-None-Match) are the
members of <OperationId>Params, each with a chainable set_<name>(). A list parameter is a std::vector, sent comma
separated. The answer is a Result<<Name>>, or a Result<nlohmann::json> when the contract gives no type.

Never edit the output: change this script and run it.
"""
import json
import os
import re
import sys

# CONTRACT=core|extended picks the kernel document (scripts/sync-contract.sh); default core
CONTRACT = os.environ.get("CONTRACT", "core")
SCHEMA = sys.argv[1] if len(sys.argv) > 1 else f"schema/exponential-{CONTRACT}.openapi.json"
ROOT = sys.argv[2] if len(sys.argv) > 2 else "."

doc = json.load(open(SCHEMA))
schemas = doc["components"]["schemas"]
parameters = doc["components"].get("parameters", {})
schema_hash = doc["info"].get("x-exponential-schema-hash", "")

# C++ keywords, and the names the generated structs and the client use themselves
RESERVED = {"alignas", "alignof", "and", "and_eq", "asm", "auto", "bitand", "bitor", "bool", "break", "case", "catch",
            "char", "char8_t", "char16_t", "char32_t", "class", "compl", "concept", "const", "consteval", "constexpr",
            "constinit", "const_cast", "continue", "co_await", "co_return", "co_yield", "decltype", "default", "delete",
            "do", "double", "dynamic_cast", "else", "enum", "explicit", "export", "extern", "false", "float", "for",
            "friend", "goto", "if", "inline", "int", "long", "mutable", "namespace", "new", "noexcept", "not",
            "not_eq", "nullptr", "operator", "or", "or_eq", "private", "protected", "public", "register",
            "reinterpret_cast", "requires", "return", "short", "signed", "sizeof", "static", "static_assert",
            "static_cast", "struct", "switch", "template", "this", "thread_local", "throw", "true", "try", "typedef",
            "typeid", "typename", "union", "unsigned", "using", "virtual", "void", "volatile", "wchar_t", "while",
            "xor", "xor_eq", "raw", "unknown"}
# the local names of a generated operation, which its arguments must not take
LOCALS = {"params", "call", "body"}

SPDX = ("// SPDX-FileCopyrightText: 2026 7x (se7enx.com), Exponential Foundation and 7x\n"
        "// SPDX-License-Identifier: MIT OR LGPL-2.1-or-later OR GPL-2.0-or-later")


def snake(name, argument=False):
    s = re.sub(r"(?<=[a-z0-9])([A-Z])", r"_\1", name)
    s = re.sub(r"(?<=[A-Z])([A-Z][a-z])", r"_\1", s).replace("-", "_").lower()
    s = re.sub(r"[^a-z0-9_]", "_", s)
    if s[0].isdigit():
        s = "_" + s
    return s + "_" if s in RESERVED or (argument and s in LOCALS) else s


def pascal(name):
    parts = re.split(r"[^A-Za-z0-9]+", name)
    return "".join(p[:1].upper() + p[1:] for p in parts if p)


def ref_name(ref):
    return ref.rsplit("/", 1)[-1]


def target(name):
    """The schema a name maps to: an allOf of one reference is that reference's struct."""
    s = schemas.get(name, {})
    if "properties" in s:
        return name
    for part in s.get("allOf", []):
        if "$ref" in part:
            return target(ref_name(part["$ref"]))
    return None


def types_of(p):
    t = p.get("type")
    return t if isinstance(t, list) else ([t] if t else [])


def comment(text):
    text = (text or "").strip().splitlines()[0] if text else ""
    return text[:110]


def literal(text):
    return json.dumps(text)


structs = []
struct_names = set()


def single_ref(p):
    """The schema a property refers to when it is a $ref or a oneOf/anyOf of one $ref and null."""
    if "$ref" in p:
        return target(ref_name(p["$ref"]))
    alts = p.get("oneOf") or p.get("anyOf")
    if alts:
        refs = [a for a in alts if "$ref" in a]
        rest = [a for a in alts if "$ref" not in a and types_of(a) != ["null"]]
        if len(refs) == 1 and not rest:
            return target(ref_name(refs[0]["$ref"]))
    return None


def field(owner, prop, p):
    """(C++ declaration, decode statement) for one property; o is the JSON object, s the struct."""
    name = snake(prop)
    key = literal(prop)
    ref = single_ref(p)
    if ref:
        return (f"std::shared_ptr<{ref}> {name};", f"s.{name} = one<{ref}>(o, {key});")
    t = [x for x in types_of(p) if x != "null"]
    if "oneOf" in p or "anyOf" in p or len(t) != 1:
        return (f"nlohmann::json {name};", f"s.{name} = node(o, {key});")
    t = t[0]
    if t == "string":
        return (f"std::optional<std::string> {name};", f"s.{name} = str(o, {key});")
    if t == "integer":
        return (f"std::optional<std::int64_t> {name};", f"s.{name} = integer(o, {key});")
    if t == "number":
        return (f"std::optional<double> {name};", f"s.{name} = number(o, {key});")
    if t == "boolean":
        return (f"std::optional<bool> {name};", f"s.{name} = boolean(o, {key});")
    if t == "object" and "properties" in p:
        cname = owner + pascal(prop)
        add_struct(cname, p)
        return (f"std::shared_ptr<{cname}> {name};", f"s.{name} = one<{cname}>(o, {key});")
    if t == "array":
        items = p.get("items", {})
        iref = single_ref(items)
        if iref:
            return (f"std::vector<{iref}> {name};", f"s.{name} = list<{iref}>(o, {key});")
        it = [x for x in types_of(items) if x != "null"]
        if it == ["string"]:
            return (f"std::vector<std::string> {name};", f"s.{name} = strings(o, {key});")
        if it == ["integer"]:
            return (f"std::vector<std::int64_t> {name};", f"s.{name} = integers(o, {key});")
    return (f"nlohmann::json {name};", f"s.{name} = node(o, {key});")


def add_struct(cname, s):
    if cname in struct_names:
        return
    struct_names.add(cname)
    entry = {"name": cname, "description": s.get("description") or cname, "fields": []}
    structs.append(entry)
    for prop, p in s["properties"].items():
        entry["fields"].append((prop, p.get("description"), field(cname, prop, p)))


for name, s in schemas.items():
    if "properties" in s:
        add_struct(name, s)

aliases = [(name, target(name)) for name, s in schemas.items() if "properties" not in s and target(name)]

# The codes of an RFC 9457 problem (Problem.code), as an enum class
problem_codes = schemas.get("Problem", {}).get("properties", {}).get("code", {}).get("enum", [])


def param(p):
    if "$ref" in p:
        p = parameters[ref_name(p["$ref"])]
    return p


def scalar_type(sch):
    t = [x for x in types_of(sch) if x != "null"]
    if t == ["integer"]:
        return "std::int64_t"
    if t == ["boolean"]:
        return "bool"
    if t == ["number"]:
        return "double"
    if t == ["array"]:
        return f"std::vector<{scalar_type(sch.get('items', {}))}>"
    if t == ["string"]:
        return "std::string"
    return "nlohmann::json"


def ctype_of(p):
    return scalar_type(p.get("schema", {}))


def arg_type(ctype):
    return ctype if ctype in ("std::int64_t", "bool", "double") else f"const {ctype}&"


METHODS = ("get", "post", "put", "patch", "delete")
bodies = []   # (struct name, [(json name, member, c++ type, description)])


operations = []
for path, ops in doc["paths"].items():
    shared = ops.get("parameters", [])
    for method, o in ops.items():
        if method not in METHODS:
            continue
        op_name = pascal(o["operationId"])
        fn = snake(o["operationId"])
        every = [param(x) for x in shared + o.get("parameters", [])]
        args, code = [], [f"call.method({literal(method.upper())});"]
        pending = ""
        for piece in re.split(r"(\{[^}]+\})", path):
            if not piece:
                continue
            if piece.startswith("{"):
                pname = piece[1:-1]
                p = next(x for x in every if x["name"] == pname and x["in"] == "path")
                if pending:
                    code.append(f"call.add({literal(pending)});")
                    pending = ""
                args.append((ctype_of(p), snake(pname, True)))
                code.append(f"call.segment({snake(pname, True)});")
            else:
                pending += piece
        if pending:
            code.append(f"call.add({literal(pending)});")
        optional = []
        for p in every:
            if p["in"] == "query":
                if p.get("required"):
                    args.append((ctype_of(p), snake(p["name"], True)))
                    code.append(f"call.query({literal(p['name'])}, {snake(p['name'], True)});")
                else:
                    optional.append((ctype_of(p), snake(p["name"]), p))
                    code.append(f"call.query({literal(p['name'])}, params.{snake(p['name'])});")
            elif p["in"] == "header":
                optional.append((ctype_of(p), snake(p["name"]), p))
                code.append(f"call.header({literal(p['name'])}, params.{snake(p['name'])});")
        body = None
        if "requestBody" in o:
            bschema = o["requestBody"].get("content", {}).get("application/json", {}).get("schema", {})
            if "$ref" in bschema:
                bschema = schemas[ref_name(bschema["$ref"])]
            members = []
            for prop, ps in bschema.get("properties", {}).items():
                members.append((prop, snake(prop), scalar_type(ps), comment(ps.get("description"))))
            body = {"name": op_name + "Body", "members": members, "required": o["requestBody"].get("required", False),
                    "free": not members}
            bodies.append(body)
            code.append("call.body(body.to_json().dump());")
        resp = o["responses"].get("200", {}).get("content", {}).get("application/json", {}).get("schema", {})
        cls = target(ref_name(resp["$ref"])) if "$ref" in resp else None
        rname = ref_name(resp["$ref"]) if cls else None
        operations.append({"fn": fn, "params": op_name + "Params" if optional else None, "optional": optional,
                           "path": path, "args": args, "code": code, "cls": cls, "rname": rname, "body": body,
                           "method": method.upper(),
                           "summary": comment(o.get("summary") or o["operationId"]), "id": o["operationId"]})

HEAD = f"(OpenAPI {doc['openapi']}, schema {schema_hash}); do not edit."

# ---------------------------------------------------------------------------------------------------- types.hpp
T = ["// types.hpp - the value types of the Exponential content REST API (/api/content/v1).",
     "//",
     f"// Generated by scripts/generate.py from {SCHEMA}",
     f"// {HEAD} Include exponential/client.hpp, which includes this file.",
     "//",
     SPDX,
     "#pragma once",
     "",
     "#include <cstdint>",
     "#include <memory>",
     "#include <optional>",
     "#include <string>",
     "#include <string_view>",
     "#include <vector>",
     "",
     "#include <nlohmann/json.hpp>",
     "",
     "namespace exponential",
     "{",
     "    // The schema hash of the contract this client was generated from (compare Client::served_schema()).",
     f"    inline constexpr char schema_hash[] = {literal(schema_hash)};",
     ""]
for st in structs:
    T.append(f"    struct {st['name']};")
for alias, tgt in aliases:
    T.append(f"    using {alias} = {tgt};   // {comment(schemas[alias].get('description'))}")
T.append("")
for st in structs:
    T.append(f"    // {comment(st['description'])}")
    T.append(f"    struct {st['name']}")
    T.append("    {")
    T.append("        nlohmann::json raw;   // the JSON object this was read from")
    for prop, desc, (decl, _) in st["fields"]:
        note = f"   // {comment(desc)}" if desc else ""
        T.append(f"        {decl}{note}")
    T.append("    };")
    T.append("")
T += ["    // The code of an RFC 9457 problem (Problem::code); unknown for a code this client does not know.",
      "    enum class ProblemCode",
      "    {"]
for c in problem_codes:
    T.append(f"        {snake(c)},")
T += ["        unknown",
      "    };",
      "",
      "    // The ProblemCode of a code (\"not_found\"), and the code of a ProblemCode.",
      "    ProblemCode problem_code(std::string_view code) noexcept;",
      "    const char* to_string(ProblemCode code) noexcept;",
      "",
      "    namespace detail",
      "    {"]
for st in structs:
    T.append(f"        void read(const nlohmann::json& o, {st['name']}& s);")
T += ["    }",
      "}",
      ""]

# ----------------------------------------------------------------------------------------------- operations.hpp
O = ["// operations.hpp - the operations of the Exponential content REST API (/api/content/v1).",
     "//",
     f"// Generated by scripts/generate.py from {SCHEMA}",
     f"// {HEAD} Include exponential/client.hpp, which includes this file.",
     "//",
     SPDX,
     "#pragma once",
     "",
     "#include <cstdint>",
     "#include <optional>",
     "#include <string>",
     "#include <utility>",
     "#include <vector>",
     "",
     "#include <nlohmann/json.hpp>",
     "",
     '#include "exponential/detail/call.hpp"',
     '#include "exponential/result.hpp"',
     '#include "exponential/types.hpp"',
     "",
     "namespace exponential",
     "{"]
for body in bodies:
    O.append(f"    // A request body, sent as JSON: only the members that are set are written.")
    O.append(f"    struct {body['name']}")
    O.append("    {")
    if body["free"]:
        O.append("        nlohmann::json value = nlohmann::json::object();   // the body as it is sent")
        O.append("")
        O.append("        nlohmann::json to_json() const { return value; }")
    for prop, member, ctype, desc in body["members"]:
        O.append(f"        std::optional<{ctype}> {member};" + (f"   // {desc}" if desc else ""))
    for prop, member, ctype, desc in body["members"]:
        O.append("")
        O.append(f"        {body['name']}& set_{member}({ctype} v)")
        O.append("        {")
        O.append(f"            {member} = std::move(v);")
        O.append("            return *this;")
        O.append("        }")
    if not body["free"]:
        O.append("")
        O.append("        nlohmann::json to_json() const")
        O.append("        {")
        O.append("            nlohmann::json o = nlohmann::json::object();")
        for prop, member, ctype, desc in body["members"]:
            O.append(f"            if ({member})")
            O.append("            {")
            O.append(f"                o[{literal(prop)}] = *{member};")
            O.append("            }")
        O.append("            return o;")
        O.append("        }")
    O.append("    };")
    O.append("")
for op in operations:
    if not op["params"]:
        continue
    O.append(f"    // The optional parameters of {op['fn']}().")
    O.append(f"    struct {op['params']}")
    O.append("    {")
    for ctype, vname, p in op["optional"]:
        desc = comment(p.get("description"))
        where = "header " + p["name"] if p["in"] == "header" else "query " + p["name"]
        O.append(f"        std::optional<{ctype}> {vname};   // {where}" + (f": {desc}" if desc else ""))
    for ctype, vname, p in op["optional"]:
        O.append("")
        O.append(f"        {op['params']}& set_{vname}({ctype} value)")
        O.append("        {")
        O.append(f"            {vname} = std::move(value);")
        O.append("            return *this;")
        O.append("        }")
    O.append("    };")
    O.append("")
O += ["    namespace detail",
      "    {",
      "        // The operations of the contract; Client derives from this and does the request (perform()).",
      "        class Operations",
      "        {",
      "        public:",
      "            virtual ~Operations() = default;",
      ""]
for op in operations:
    sig = [f"{arg_type(t)} {n}" for t, n in op["args"]]
    if op["body"]:
        default = "" if op["body"]["required"] else " = {}"
        sig.append(f"const {op['body']['name']}& body{default}")
    if op["params"]:
        sig.append(f"const {op['params']}& params = {{}}")
    result = op["rname"] if op["cls"] else "nlohmann::json"
    O.append(f"            // {op['summary']} {op['method']} {op['path']} ({op['id']})")
    O.append(f"            Result<{result}> {op['fn']}({', '.join(sig)}) const;")
    O.append("")
O += ["        protected:",
      "            Operations() = default;",
      "            Operations(const Operations&) = default;",
      "            Operations(Operations&&) = default;",
      "            Operations& operator=(const Operations&) = default;",
      "            Operations& operator=(Operations&&) = default;",
      "",
      "            // The request of a call: the parsed JSON of a 2xx answer, or the error.",
      "            virtual Result<nlohmann::json> perform(const Call& call) const = 0;",
      "        };",
      "    }",
      "}",
      ""]

# ------------------------------------------------------------------------------------------------------ api.cpp
A = ["// api.cpp - the decoders and the operations of the Exponential content REST API (/api/content/v1).",
     "//",
     f"// Generated by scripts/generate.py from {SCHEMA}",
     f"// {HEAD}",
     "//",
     SPDX,
     '#include "exponential/operations.hpp"',
     "",
     '#include "json_read.hpp"',
     "",
     "namespace exponential",
     "{",
     "    ProblemCode problem_code(std::string_view code) noexcept",
     "    {"]
for c in problem_codes:
    A.append(f"        if (code == {literal(c)})")
    A.append("        {")
    A.append(f"            return ProblemCode::{snake(c)};")
    A.append("        }")
A += ["        return ProblemCode::unknown;",
      "    }",
      "",
      "    const char* to_string(ProblemCode code) noexcept",
      "    {",
      "        switch (code)",
      "        {"]
for c in problem_codes:
    A.append(f"        case ProblemCode::{snake(c)}:")
    A.append(f"            return {literal(c)};")
A += ["        case ProblemCode::unknown:",
      "            break;",
      "        }",
      "        return \"unknown\";",
      "    }",
      "",
      "    namespace detail",
      "    {"]
for st in structs:
    A.append(f"        void read(const nlohmann::json& o, {st['name']}& s)")
    A.append("        {")
    A.append("            s.raw = o;")
    for prop, desc, (_, stmt) in st["fields"]:
        A.append(f"            {stmt}")
    A.append("        }")
    A.append("")
for op in operations:
    sig = [f"{arg_type(t)} {n}" for t, n in op["args"]]
    if op["body"]:
        sig.append(f"const {op['body']['name']}& body")
    if op["params"]:
        sig.append(f"const {op['params']}& params")
    result = op["rname"] if op["cls"] else "nlohmann::json"
    A.append(f"        Result<{result}> Operations::{op['fn']}({', '.join(sig)}) const")
    A.append("        {")
    A.append("            Call call;")
    for line in op["code"]:
        A.append(f"            {line}")
    if op["cls"]:
        A.append(f"            return decode<{op['rname']}>(perform(call));")
    else:
        A.append("            return perform(call);")
    A.append("        }")
    A.append("")
A[-1:] = []
A += ["    }",
      "}",
      ""]


def write(relative, lines):
    path = os.path.join(ROOT, relative)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", newline="\n") as out:
        out.write("\n".join(lines))


write("include/exponential/types.hpp", T)
write("include/exponential/operations.hpp", O)
write("src/api.cpp", A)
print(f"wrote types.hpp, operations.hpp, api.cpp: {len(structs)} structs, {len(operations)} operations, "
      f"{len(bodies)} request bodies, "
      f"{len(problem_codes)} problem codes, schema {schema_hash}")
