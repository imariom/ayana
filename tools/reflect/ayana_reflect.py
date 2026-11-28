#!/usr/bin/env python3
"""ayana_reflect: writes reflection tables for annotated C++ types (D-028, D-032).

C++ is the source of truth. Types are marked with the macros from
<ayana/reflect/Annotations.h>, which expand to nothing:

    AYANA_ENUM()
    enum class Shape : u8 { Box, Circle };

    AYANA_COMPONENT(Category = "Physics", Icon = "box")
    struct Body {
        AYANA_FIELD(Min = 0, Tooltip = "Mass in kg")
        float mass = 1.0f;          // every data member is reflected...
        AYANA_IGNORE() int cache;   // ...unless it is ignored
    };

This script only has to find the types, their data member *names* and the
annotation arguments. It never interprets C++ type spellings: the generated
code asks the compiler (decltype + templates in <ayana/reflect/Type.h>), so an
unsupported field type is a compile error pointing at the field.

It parses a restricted subset of C++: namespaces, structs/classes without base
classes, one data member per declaration, no bit-fields or C arrays (ignore
those members). Member functions, static members, nested types, using/typedef
and templates are skipped.

Usage:
    ayana_reflect.py --name NAME --out-cpp FILE --out-header FILE HEADER...
"""

from __future__ import annotations

import argparse
import os
import re
import sys
from dataclasses import dataclass, field
from typing import List, Optional, Tuple

TYPE_KEYS = {"DisplayName", "Category", "Icon", "Hidden", "Tooltip", "Transient"}
FIELD_KEYS = {"DisplayName", "Tooltip", "Min", "Max", "Step", "Hidden", "ReadOnly", "Transient", "Color",
              "Multiline", "Category", "Asset"}
ENUM_KEYS = {"DisplayName"}
TYPE_MACROS = {"AYANA_COMPONENT", "AYANA_STRUCT", "AYANA_ENUM"}
MEMBER_MACROS = {"AYANA_FIELD", "AYANA_IGNORE"}
ACCESS = {"public", "private", "protected"}
SKIP_DECL = {"using", "typedef", "friend", "static_assert", "template"}


class ReflectError(Exception):
    pass


@dataclass
class Tok:
    kind: str  # id, num, str, chr, punct
    text: str
    line: int


@dataclass
class Attr:
    key: str
    value: Optional[str]  # a C++ string literal, ready to emit; None for flags


@dataclass
class Field:
    name: str
    attrs: List[Attr]
    line: int


@dataclass
class Struct:
    name: str
    qualified: str  # without leading ::
    component: bool
    attrs: List[Attr]
    fields: List[Field] = field(default_factory=list)
    path: str = ""
    line: int = 0


@dataclass
class Enum:
    name: str
    qualified: str
    attrs: List[Attr]
    values: List[str] = field(default_factory=list)
    path: str = ""
    line: int = 0


# ---------------------------------------------------------------------------
# Tokenizer

_NUMBER = re.compile(
    r"(?:0[xX][0-9a-fA-F']+|0[bB][01']+|[0-9][0-9']*\.?[0-9']*(?:[eE][+-]?[0-9]+)?|\.[0-9]+(?:[eE][+-]?[0-9]+)?)"
    r"[uUlLfF]*")


def tokenize(src: str, path: str) -> List[Tok]:
    toks: List[Tok] = []
    i, n, line = 0, len(src), 1
    at_line_start = True

    def fail(msg: str) -> None:
        raise ReflectError(f"{path}:{line}: error: {msg}")

    while i < n:
        c = src[i]
        if c == "\n":
            line += 1
            i += 1
            at_line_start = True
            continue
        if c in " \t\r\f\v":
            i += 1
            continue
        if c == "#" and at_line_start:  # preprocessor line (with continuations)
            while i < n and src[i] != "\n":
                if src[i] == "\\" and i + 1 < n and src[i + 1] == "\n":
                    line += 1
                    i += 2
                    continue
                i += 1
            continue
        at_line_start = False
        if src.startswith("//", i):
            j = src.find("\n", i)
            i = n if j < 0 else j
            continue
        if src.startswith("/*", i):
            j = src.find("*/", i + 2)
            if j < 0:
                fail("unterminated comment")
            line += src.count("\n", i, j)
            i = j + 2
            continue
        if src.startswith('R"', i):  # raw string literal
            j = src.find("(", i + 2)
            if j < 0:
                fail("bad raw string literal")
            delim = ")" + src[i + 2:j] + '"'
            k = src.find(delim, j)
            if k < 0:
                fail("unterminated raw string literal")
            line += src.count("\n", i, k)
            toks.append(Tok("str", src[i:k + len(delim)], line))
            i = k + len(delim)
            continue
        if c.isalpha() or c == "_":
            j = i
            while j < n and (src[j].isalnum() or src[j] == "_"):
                j += 1
            toks.append(Tok("id", src[i:j], line))
            i = j
            continue
        if c.isdigit() or (c == "." and i + 1 < n and src[i + 1].isdigit()):
            m = _NUMBER.match(src, i)
            assert m
            toks.append(Tok("num", m.group(0), line))
            i = m.end()
            continue
        if c in "\"'":
            j = i + 1
            while j < n and src[j] != c:
                if src[j] == "\n":
                    fail("unterminated literal")
                j += 2 if src[j] == "\\" else 1
            if j >= n:
                fail("unterminated literal")
            toks.append(Tok("str" if c == '"' else "chr", src[i:j + 1], line))
            i = j + 1
            continue
        if src.startswith("::", i):
            toks.append(Tok("punct", "::", line))
            i += 2
            continue
        toks.append(Tok("punct", c, line))
        i += 1
    return toks


# ---------------------------------------------------------------------------
# Parser

_CLOSE = {"{": "}", "(": ")", "[": "]"}


class Parser:
    def __init__(self, toks: List[Tok], path: str):
        self.t = toks
        self.i = 0
        self.path = path
        self.ns: List[str] = []
        self.structs: List[Struct] = []
        self.enums: List[Enum] = []

    # -- helpers --

    def peek(self, k: int = 0) -> Optional[Tok]:
        j = self.i + k
        return self.t[j] if j < len(self.t) else None

    def at(self, text: str, k: int = 0) -> bool:
        tok = self.peek(k)
        return tok is not None and tok.text == text

    def next(self) -> Tok:
        tok = self.peek()
        if tok is None:
            self.fail("unexpected end of file")
        self.i += 1
        return tok

    def expect(self, text: str) -> Tok:
        tok = self.next()
        if tok.text != text:
            self.fail(f"expected '{text}', found '{tok.text}'", tok)
        return tok

    def fail(self, msg: str, tok: Optional[Tok] = None) -> None:
        if tok is None:
            tok = self.peek() or (self.t[-1] if self.t else Tok("punct", "", 1))
        raise ReflectError(f"{self.path}:{tok.line}: error: {msg}")

    def skip_balanced(self) -> None:
        """At an opening bracket: skips through its matching close."""
        open_tok = self.next()
        close = _CLOSE[open_tok.text]
        depth = 1
        while depth:
            tok = self.peek()
            if tok is None:
                self.fail(f"unmatched '{open_tok.text}'", open_tok)
            self.i += 1
            if tok.text == open_tok.text:
                depth += 1
            elif tok.text == close:
                depth -= 1

    def skip_to_semicolon(self) -> None:
        while True:
            tok = self.peek()
            if tok is None:
                self.fail("expected ';'")
            if tok.text in _CLOSE:
                self.skip_balanced()
                continue
            self.i += 1
            if tok.text == ";":
                return

    def parse_args(self, macro: Tok, allowed: set) -> List[Attr]:
        """Parses `(Key, Key = value, ...)` after an annotation macro."""
        self.expect("(")
        items: List[List[Tok]] = []
        cur: List[Tok] = []
        depth = 0
        while True:
            tok = self.next()
            if tok.text in "([{":
                depth += 1
            elif tok.text in ")]}":
                if depth == 0:
                    if tok.text != ")":
                        self.fail(f"unbalanced '{tok.text}' in {macro.text}(...)", tok)
                    break
                depth -= 1
            if tok.text == "," and depth == 0:
                items.append(cur)
                cur = []
            else:
                cur.append(tok)
        if cur:
            items.append(cur)
        elif items:
            self.fail(f"trailing ',' in {macro.text}(...)", macro)

        attrs: List[Attr] = []
        seen = set()
        for item in items:
            if not item or item[0].kind != "id":
                self.fail(f"expected an attribute name in {macro.text}(...)", item[0] if item else macro)
            key = item[0].text
            if key not in allowed:
                self.fail(f"unknown attribute '{key}' in {macro.text}(...); allowed: {', '.join(sorted(allowed))}",
                          item[0])
            if key in seen:
                self.fail(f"attribute '{key}' given twice", item[0])
            seen.add(key)
            if len(item) == 1:
                attrs.append(Attr(key, None))
                continue
            if item[1].text != "=" or len(item) < 3:
                self.fail(f"expected '{key} = value' in {macro.text}(...)", item[1])
            rest = item[2:]
            if len(rest) == 1 and rest[0].kind == "str":
                if rest[0].text.startswith("R"):
                    self.fail("raw string literals aren't supported in annotations", rest[0])
                value = rest[0].text
            else:
                text = "".join(t.text for t in rest)
                if not re.fullmatch(r"[-+]?[0-9.eE+\-xXa-fA-F']+[uUlLfF]*|true|false|[A-Za-z_][A-Za-z_0-9]*", text):
                    self.fail(f"attribute values must be a number, a string literal or a word: '{text}'", rest[0])
                value = cpp_string(text)
            attrs.append(Attr(key, value))
        return attrs

    def qualified(self, outer: List[str], name: str) -> str:
        if "" in self.ns:
            self.fail(f"reflected type '{name}' is inside an anonymous namespace")
        return "::".join(self.ns + outer + [name])

    # -- scopes --

    def parse(self) -> None:
        self.parse_scope(inside_braces=False)

    def parse_scope(self, inside_braces: bool) -> None:
        pending: Optional[Tuple[Tok, List[Attr]]] = None
        while True:
            tok = self.peek()
            if tok is None:
                if inside_braces:
                    self.fail("unexpected end of file (missing '}')")
                if pending:
                    self.fail(f"{pending[0].text} isn't followed by a type", pending[0])
                return
            if tok.text == "}":
                if not inside_braces:
                    self.fail("unmatched '}'", tok)
                if pending:
                    self.fail(f"{pending[0].text} isn't followed by a type", pending[0])
                self.i += 1
                return
            if tok.kind == "id" and tok.text in TYPE_MACROS:
                if pending:
                    self.fail(f"two type annotations in a row", tok)
                self.i += 1
                allowed = ENUM_KEYS if tok.text == "AYANA_ENUM" else TYPE_KEYS
                pending = (tok, self.parse_args(tok, allowed))
                continue
            if tok.kind == "id" and tok.text in MEMBER_MACROS:
                self.fail(f"{tok.text} outside a reflected struct", tok)
            if pending:
                macro, attrs = pending
                pending = None
                if macro.text == "AYANA_ENUM":
                    self.parse_enum(macro, attrs, [])
                else:
                    self.parse_struct(macro, attrs, [])
                continue
            if tok.text == "namespace":
                self.parse_namespace()
                continue
            if tok.text == "{":
                self.skip_balanced()  # function bodies, unannotated types, extern "C" blocks, ...
                continue
            self.i += 1

    def parse_namespace(self) -> None:
        self.expect("namespace")
        names: List[str] = []
        while self.peek() is not None and self.peek().kind == "id":
            if self.peek().text == "inline":
                self.i += 1
                continue
            names.append(self.next().text)
            if self.at("::"):
                self.i += 1
        if self.at("="):  # namespace alias
            self.skip_to_semicolon()
            return
        self.expect("{")
        pushed = names or [""]
        self.ns.extend(pushed)
        self.parse_scope(inside_braces=True)
        del self.ns[len(self.ns) - len(pushed):]

    def parse_enum(self, macro: Tok, attrs: List[Attr], outer: List[str]) -> None:
        kw = self.next()
        if kw.text != "enum":
            self.fail(f"AYANA_ENUM must be followed by an enum, found '{kw.text}'", kw)
        if self.at("class") or self.at("struct"):
            self.i += 1
        name_tok = self.next()
        if name_tok.kind != "id":
            self.fail("expected the enum's name", name_tok)
        while not self.at("{"):
            if self.at(";"):
                self.fail("AYANA_ENUM needs the enum's definition, not a declaration", name_tok)
            self.next()  # underlying type
        self.expect("{")
        e = Enum(name_tok.text, self.qualified(outer, name_tok.text), attrs, path=self.path, line=name_tok.line)
        while not self.at("}"):
            item = self.next()
            if item.kind != "id":
                self.fail(f"expected an enumerator, found '{item.text}'", item)
            e.values.append(item.text)
            while not (self.at(",") or self.at("}")):
                if self.peek().text in _CLOSE:
                    self.skip_balanced()
                else:
                    self.next()
            if self.at(","):
                self.i += 1
        self.expect("}")
        self.expect(";")
        if not e.values:
            self.fail(f"enum '{e.name}' has no enumerators", name_tok)
        self.enums.append(e)

    def parse_struct(self, macro: Tok, attrs: List[Attr], outer: List[str]) -> None:
        kw = self.next()
        if kw.text not in ("struct", "class"):
            self.fail(f"{macro.text} must be followed by a struct, found '{kw.text}'", kw)
        while self.at("[") or self.at("alignas"):  # [[attributes]], alignas(N)
            if self.at("alignas"):
                self.i += 1
            self.skip_balanced()
        name_tok = self.next()
        if name_tok.kind != "id":
            self.fail("expected the struct's name", name_tok)
        if self.at("final"):
            self.i += 1
        if self.at(":"):
            self.fail(f"reflected type '{name_tok.text}' has base classes; that isn't supported", name_tok)
        if self.at(";"):
            self.fail(f"{macro.text} needs the struct's definition, not a declaration", name_tok)
        self.expect("{")

        s = Struct(name_tok.text, self.qualified(outer, name_tok.text), macro.text == "AYANA_COMPONENT", attrs,
                   path=self.path, line=name_tok.line)
        self.structs.append(s)
        inner = outer + [name_tok.text]
        public = kw.text == "struct"
        pending: Optional[Tuple[Tok, List[Attr]]] = None

        while True:
            tok = self.peek()
            if tok is None:
                self.fail(f"unexpected end of file in struct '{s.name}'", name_tok)
            if tok.text == "}":
                if pending:
                    self.fail(f"{pending[0].text} isn't followed by a data member", pending[0])
                self.i += 1
                self.expect(";")
                return
            if tok.text in ACCESS and self.at(":", 1):
                public = tok.text == "public"
                self.i += 2
                continue
            if tok.kind == "id" and tok.text in MEMBER_MACROS:
                if pending:
                    self.fail("two member annotations in a row", tok)
                self.i += 1
                pending = (tok, self.parse_args(tok, FIELD_KEYS if tok.text == "AYANA_FIELD" else set()))
                continue
            if tok.kind == "id" and tok.text in TYPE_MACROS:  # annotated nested type
                if pending:
                    self.fail(f"{pending[0].text} isn't followed by a data member", pending[0])
                self.i += 1
                nested_attrs = self.parse_args(tok, ENUM_KEYS if tok.text == "AYANA_ENUM" else TYPE_KEYS)
                if tok.text == "AYANA_ENUM":
                    self.parse_enum(tok, nested_attrs, inner)
                else:
                    self.parse_struct(tok, nested_attrs, inner)
                continue
            if tok.text == ";":
                self.i += 1
                continue

            member = self.parse_member()
            if pending and pending[0].text == "AYANA_IGNORE":
                if member is None:
                    self.fail("AYANA_IGNORE() isn't followed by a data member", pending[0])
                pending = None
                continue
            if member is None:  # function, static member, nested type, using, ...
                if pending:
                    self.fail("AYANA_FIELD(...) isn't followed by a data member", pending[0])
                continue
            name, problem, line = member
            if problem:
                self.fail(f"member '{name}' of '{s.name}': {problem}; mark it AYANA_IGNORE() to skip it",
                          Tok("id", name, line))
            if not public:
                self.fail(f"member '{name}' of '{s.name}' isn't public; reflected members must be public "
                          f"(or AYANA_IGNORE())", Tok("id", name, line))
            s.fields.append(Field(name, pending[1] if pending else [], line))
            pending = None

    def parse_member(self) -> Optional[Tuple[str, Optional[str], int]]:
        """Parses one member declaration. Returns (name, problem, line) for a data member, None for anything
        that isn't one (functions, static members, nested types, aliases)."""
        first = self.peek()
        if first.text in SKIP_DECL:
            self.skip_declaration()
            return None
        if first.text in ("struct", "class", "union", "enum"):
            # A nested type definition (skipped) or an elaborated type specifier in a member.
            j = self.i
            while j < len(self.t) and self.t[j].text not in ("{", ";"):
                j += 1
            if j < len(self.t) and self.t[j].text == "{":
                self.i = j
                self.skip_balanced()
                if not self.at(";"):
                    self.fail("members declared together with a nested type aren't supported", first)
                self.i += 1
                return None

        decl: List[Tok] = []
        angle = 0
        while True:
            tok = self.peek()
            if tok is None:
                self.fail("unexpected end of file in a member declaration", first)
            t = tok.text
            if t == "<":
                angle += 1
            elif t == ">":
                angle -= 1
            elif angle == 0 and t == "(":
                if decl and decl[-1].text in ("decltype", "alignas"):
                    j = self.i
                    self.skip_balanced()
                    decl.extend(self.t[j:self.i])
                    continue
                self.skip_function()
                return None
            elif angle == 0 and t in ("=", "{", ";", ":", "[", ","):
                break
            decl.append(self.next())

        if any(d.text == "static" for d in decl):
            self.skip_declaration()
            return None
        if any(d.text == "operator" for d in decl):
            self.skip_function()
            return None
        names = [d for d in decl if d.kind == "id"]
        if not names:
            self.fail("couldn't parse a member declaration", first)
        name_tok = names[-1]

        problem = None
        stop = self.peek().text
        if stop == ":":
            problem = "bit-fields aren't supported"
        elif stop == "[":
            problem = "C arrays aren't supported (use std::vector)"
        elif stop == ",":
            problem = "declare one member per line"
        elif any(d.text == "&" or d.text == "&&" for d in decl):
            problem = "references aren't supported"

        # Skip the initializer / rest of the declaration.
        if stop == "{":
            self.skip_balanced()
            if self.at(","):
                problem = problem or "declare one member per line"
            self.skip_to_semicolon()
        else:
            while True:
                tok = self.next()
                if tok.text in _CLOSE:
                    self.i -= 1
                    self.skip_balanced()
                    continue
                if tok.text == "," and problem is None:
                    problem = "declare one member per line"
                if tok.text == ";":
                    break
        return name_tok.text, problem, name_tok.line

    def skip_function(self) -> None:
        """At or before a function's parameter list: skips the declaration or definition."""
        while not self.at("("):
            self.next()
        self.skip_balanced()
        in_init_list = False
        prev: Optional[Tok] = None
        while True:
            tok = self.peek()
            if tok is None:
                self.fail("unexpected end of file in a function")
            if tok.text == ";":
                self.i += 1
                return
            if tok.text == ":" and not in_init_list:
                in_init_list = True
            elif tok.text == "{":
                if in_init_list and prev is not None and (prev.kind == "id" or prev.text == ">"):
                    self.skip_balanced()  # brace member initializer
                    prev = self.t[self.i - 1]
                    continue
                self.skip_balanced()  # body
                return
            elif tok.text in ("(", "["):
                self.skip_balanced()
                prev = self.t[self.i - 1]
                continue
            prev = tok
            self.i += 1

    def skip_declaration(self) -> None:
        """Skips a declaration that may contain a body (templates, static members, aliases)."""
        while True:
            tok = self.peek()
            if tok is None:
                self.fail("unexpected end of file")
            if tok.text == ";":
                self.i += 1
                return
            if tok.text == "{":
                self.skip_balanced()
                if self.at(";"):
                    self.i += 1
                # A template function body ends the declaration; a braced initializer is followed by ';'.
                return
            if tok.text in ("(", "["):
                self.skip_balanced()
                continue
            self.i += 1


# ---------------------------------------------------------------------------
# Output

def cpp_string(s: str) -> str:
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'


def display_name(name: str) -> str:
    n = name[2:] if name.startswith("m_") else name
    n = n.strip("_").replace("_", " ")
    n = re.sub(r"(?<=[a-z])(?=[A-Z])|(?<=[A-Z])(?=[A-Z][a-z])|(?<=[A-Za-z])(?=[0-9])", " ", n)
    return (n[:1].upper() + n[1:]) if n else name


def attrs_cpp(attrs: List[Attr]) -> str:
    if not attrs:
        return "{}"
    parts = []
    for a in attrs:
        parts.append("{" + cpp_string(a.key) + ", " + (a.value if a.value is not None else '""') + "}")
    return "{" + ", ".join(parts) + "}"


def generate(name: str, headers: List[str], structs: List[Struct], enums: List[Enum]) -> Tuple[str, str]:
    lines = [
        "// Generated by tools/reflect/ayana_reflect.py. Do not edit.",
        "// Sources:",
    ]
    lines += [f"//   {h}" for h in headers]
    lines += ["", "#include <ayana/reflect/Registry.h>", ""]
    lines += [f'#include "{h}"' for h in headers]
    lines += ["", "namespace ayana::reflect::generated {", "", f"void register_{name}(Registry& r) {{",
              f"    if (!r.beginModule({cpp_string(name)})) return;"]
    for e in enums:
        q = "::" + e.qualified
        lines.append(f"    r.addEnum<{q}>({cpp_string(e.name)}, {cpp_string(e.qualified)}, {attrs_cpp(e.attrs)}, {{")
        for v in e.values:
            lines.append(f"        {{{cpp_string(v)}, {q}::{v}}},")
        lines.append("    });")
    for s in structs:
        q = "::" + s.qualified
        type_display = next((a.value for a in s.attrs if a.key == "DisplayName"), None) or cpp_string(
            display_name(s.name))
        lines.append("    {")
        lines.append(f"        using T = {q};")
        lines.append(f"        TypeInfo& t = r.addStruct<T>({cpp_string(s.name)}, {cpp_string(s.qualified)}, "
                     f"{type_display}, {attrs_cpp(s.attrs)}, {'true' if s.component else 'false'});")
        for f in s.fields:
            fd = next((a.value for a in f.attrs if a.key == "DisplayName"), None) or cpp_string(display_name(f.name))
            lines.append(f"        r.addField<&T::{f.name}>(t, {cpp_string(f.name)}, {fd}, {attrs_cpp(f.attrs)});")
        lines.append("    }")
    lines += ["}", "", "} // namespace ayana::reflect::generated", ""]

    header = "\n".join([
        "// Generated by tools/reflect/ayana_reflect.py. Do not edit.",
        "#pragma once",
        "",
        "namespace ayana::reflect {",
        "class Registry;",
        "}",
        "",
        "namespace ayana::reflect::generated {",
        f"// Registers the reflected types of {name}. Safe to call more than once.",
        f"void register_{name}(Registry& r);",
        "}",
        "",
    ])
    return "\n".join(lines), header


def parse_headers(headers: List[str]) -> Tuple[List[Struct], List[Enum]]:
    structs: List[Struct] = []
    enums: List[Enum] = []
    for h in headers:
        with open(h, encoding="utf-8") as f:
            src = f.read()
        p = Parser(tokenize(src, h), h)
        p.parse()
        structs += p.structs
        enums += p.enums
    # Short names must be unique: they're what files and scripts refer to.
    seen = {}
    for item in [*structs, *enums]:
        if item.name in seen:
            other = seen[item.name]
            raise ReflectError(f"{item.path}:{item.line}: error: reflected type name '{item.name}' is also used at "
                               f"{other.path}:{other.line}")
        seen[item.name] = item
    for s in structs:
        names = set()
        for f in s.fields:
            if f.name in names:
                raise ReflectError(f"{s.path}:{f.line}: error: duplicate member '{f.name}'")
            names.add(f.name)
    return structs, enums


def write(path: str, text: str) -> None:
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


def main(argv: List[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--name", required=True, help="module name; the function is register_<name>()")
    ap.add_argument("--out-cpp", required=True)
    ap.add_argument("--out-header", required=True)
    ap.add_argument("headers", nargs="+")
    args = ap.parse_args(argv)
    if not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", args.name):
        print(f"error: --name must be a C identifier: {args.name}", file=sys.stderr)
        return 2
    headers = [os.path.abspath(h).replace("\\", "/") for h in args.headers]
    try:
        structs, enums = parse_headers(headers)
    except ReflectError as e:
        print(e, file=sys.stderr)
        return 1
    cpp, header = generate(args.name, headers, structs, enums)
    write(args.out_cpp, cpp)
    write(args.out_header, header)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
