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

Free functions marked AYANA_FUNCTION(...) are described too (M3, D-053): the
script API in <ayana/scripting/Api.h>. They don't get C++ registration code;
they go into the JSON manifest, which the binding generator reads.

Doc comments: the comment lines directly above a declaration (or above its
annotation), or else a trailing comment on its line.

--out-json writes this module's part of the reflection manifest: types, fields
(with their type as written and default value), enums, functions, attributes
and doc comments. ayana_manifest.py merges the modules into ayana-manifest.json.

Usage:
    ayana_reflect.py --name NAME --out-cpp FILE --out-header FILE [--out-json FILE] HEADER...
"""

from __future__ import annotations

import argparse
import json
import os
import re
import sys
from dataclasses import dataclass, field
from typing import List, Optional, Tuple

# NoScript: the script bindings leave the type out (no wrapper, no stub).
TYPE_KEYS = {"DisplayName", "Category", "Icon", "Hidden", "Tooltip", "Transient", "NoScript"}
FIELD_KEYS = {"DisplayName", "Tooltip", "Min", "Max", "Step", "Hidden", "ReadOnly", "Transient", "Color",
              "Multiline", "Category", "Asset", "CollisionLayer", "PhysicsMaterial", "SortingLayer", "SpriteStyles", "ModelClip", "ModelJoint", "ClothPart", "SpriteBone",
              "Advanced"}  # Advanced: under More in the Inspector (D-323); PhysicsMaterial: a project physics material (D-187); SortingLayer: a project sorting layer (D-214)
ENUM_KEYS = {"DisplayName"}
FUNCTION_KEYS = {"Group", "Name", "Property", "Setter", "Step", "Method", "Hidden", "Tooltip", "DisplayName", "Category",
                 "Varargs", "Alias", "CustomLua", "NoLua", "NoCSharp", "Internal"}
TYPE_MACROS = {"AYANA_COMPONENT", "AYANA_STRUCT", "AYANA_ENUM"}
FUNCTION_MACRO = "AYANA_FUNCTION"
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
    word: bool = False    # written as a number or a word, not a string literal (JSON: number / bool / string)


@dataclass
class Field:
    name: str
    attrs: List[Attr]
    line: int
    type: str = ""                 # as written ("float", "std::vector<ScriptProperty>")
    default: Optional[str] = None  # the initializer as written ("1.0f"), if any
    doc: str = ""


@dataclass
class Comment:
    first: int       # line numbers
    last: int
    text: str
    standalone: bool  # nothing else on its first line


@dataclass
class Param:
    name: str
    type: str
    default: Optional[str] = None


@dataclass
class Function:
    name: str
    qualified: str
    attrs: List[Attr]
    returns: str
    params: List[Param] = field(default_factory=list)
    context: bool = False  # the first parameter is the API Context (not a script argument)
    doc: str = ""
    path: str = ""
    line: int = 0


@dataclass
class Struct:
    name: str
    qualified: str  # without leading ::
    component: bool
    attrs: List[Attr]
    fields: List[Field] = field(default_factory=list)
    path: str = ""
    line: int = 0
    doc: str = ""


@dataclass
class Enum:
    name: str
    qualified: str
    attrs: List[Attr]
    values: List[str] = field(default_factory=list)
    path: str = ""
    line: int = 0
    doc: str = ""
    value_docs: List[str] = field(default_factory=list)


# ---------------------------------------------------------------------------
# Tokenizer

_NUMBER = re.compile(
    r"(?:0[xX][0-9a-fA-F']+|0[bB][01']+|[0-9][0-9']*\.?[0-9']*(?:[eE][+-]?[0-9]+)?|\.[0-9]+(?:[eE][+-]?[0-9]+)?)"
    r"[uUlLfF]*")


def tokenize(src: str, path: str, comments: Optional[List[Comment]] = None) -> List[Tok]:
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
        standalone = at_line_start
        at_line_start = False
        if src.startswith("//", i):
            j = src.find("\n", i)
            end = n if j < 0 else j
            if comments is not None:
                comments.append(Comment(line, line, src[i + 2:end].lstrip("/!").strip(), standalone))
            i = end
            continue
        if src.startswith("/*", i):
            j = src.find("*/", i + 2)
            if j < 0:
                fail("unterminated comment")
            if comments is not None:
                body = src[i + 2:j].lstrip("*!")
                text = "\n".join(l.strip().lstrip("*").strip() for l in body.splitlines()).strip()
                comments.append(Comment(line, line + src.count("\n", i, j), text, standalone))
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
    def __init__(self, toks: List[Tok], path: str, comments: Optional[List[Comment]] = None):
        self.t = toks
        self.i = 0
        self.path = path
        self.ns: List[str] = []
        self.structs: List[Struct] = []
        self.enums: List[Enum] = []
        self.functions: List[Function] = []
        self.comments = comments or []
        self.token_lines = {tok.line for tok in toks}

    def doc_for(self, first_line: int, decl_line: int) -> str:
        """The comment lines directly above `first_line` (a block of comment-only lines), else a comment that
        trails the declaration on `decl_line`."""
        block: List[str] = []
        want = first_line - 1
        for c in reversed(self.comments):
            if c.last > want:
                continue
            if c.last < want or not c.standalone:
                break
            block.insert(0, c.text)
            want = c.first - 1
        text = "\n".join(l for l in block if not re.fullmatch(r"[-=*/ ]*", l)).strip()
        if text:
            return text
        for c in self.comments:
            if c.first == decl_line and not c.standalone:
                return c.text
        return ""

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
                attrs.append(Attr(key, value, word=True))
                continue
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
            if tok.kind == "id" and tok.text == FUNCTION_MACRO:
                if pending:
                    self.fail(f"{pending[0].text} isn't followed by a type", pending[0])
                self.i += 1
                self.parse_function(tok, self.parse_args(tok, FUNCTION_KEYS))
                continue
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
        e = Enum(name_tok.text, self.qualified(outer, name_tok.text), attrs, path=self.path, line=name_tok.line,
                 doc=self.doc_for(macro.line, name_tok.line))
        while not self.at("}"):
            item = self.next()
            if item.kind != "id":
                self.fail(f"expected an enumerator, found '{item.text}'", item)
            e.values.append(item.text)
            e.value_docs.append(self.doc_for(item.line, item.line))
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
                   path=self.path, line=name_tok.line, doc=self.doc_for(macro.line, name_tok.line))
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

            first_line = pending[0].line if pending else tok.line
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
            name, problem, line, type_text, default = member
            if problem:
                self.fail(f"member '{name}' of '{s.name}': {problem}; mark it AYANA_IGNORE() to skip it",
                          Tok("id", name, line))
            if not public:
                self.fail(f"member '{name}' of '{s.name}' isn't public; reflected members must be public "
                          f"(or AYANA_IGNORE())", Tok("id", name, line))
            s.fields.append(Field(name, pending[1] if pending else [], line, type_text, default,
                                  self.doc_for(first_line, line)))
            pending = None

    def parse_member(self) -> Optional[Tuple[str, Optional[str], int, str, Optional[str]]]:
        """Parses one member declaration. Returns (name, problem, line, type as written, default as written)
        for a data member, None for anything that isn't one (functions, static members, nested types,
        aliases)."""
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
        type_text = spell(decl[:decl.index(name_tok)])
        init_start = self.i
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
        init = self.t[init_start:self.i - 1]  # without the ';'
        if init and init[0].text == "=":
            init = init[1:]
        default = spell(init) if init else None
        return name_tok.text, problem, name_tok.line, type_text, default

    def parse_function(self, macro: Tok, attrs: List[Attr]) -> None:
        """After AYANA_FUNCTION(...): a free function declaration or definition."""
        if "" in self.ns:
            self.fail("AYANA_FUNCTION inside an anonymous namespace", macro)
        decl: List[Tok] = []
        angle = 0
        while True:
            tok = self.peek()
            if tok is None or tok.text in (";", "{"):
                self.fail("AYANA_FUNCTION must be followed by a function", macro)
            if tok.text == "<":
                angle += 1
            elif tok.text == ">":
                angle -= 1
            elif tok.text == "(" and angle == 0:
                break
            elif tok.text == "[" and self.at("[", 1):
                self.skip_balanced()  # [[nodiscard]]
                continue
            decl.append(self.next())
        specifiers = {"inline", "static", "constexpr", "extern", "AYANA_API"}
        decl = [d for d in decl if d.text not in specifiers]
        if len(decl) < 2 or decl[-1].kind != "id":
            self.fail("couldn't read the function's return type and name", macro)
        name_tok = decl[-1]
        fn = Function(name_tok.text, "::".join(self.ns + [name_tok.text]), attrs, spell(decl[:-1]),
                      path=self.path, line=name_tok.line, doc=self.doc_for(macro.line, name_tok.line))
        # Parameters: split the list at top-level commas.
        open_i = self.i
        self.skip_balanced()
        inner = self.t[open_i + 1:self.i - 1]
        parts: List[List[Tok]] = [[]]
        depth = 0
        for tok in inner:
            if tok.text in ("(", "[", "{", "<"):
                depth += 1
            elif tok.text in (")", "]", "}", ">"):
                depth -= 1
            if tok.text == "," and depth == 0:
                parts.append([])
            else:
                parts[-1].append(tok)
        if parts == [[]] or (len(parts) == 1 and len(parts[0]) == 1 and parts[0][0].text == "void"):
            parts = []
        for part in parts:
            eq = next((k for k, tok in enumerate(part) if tok.text == "="), len(part))
            head, default = part[:eq], part[eq + 1:]
            if len(head) < 2 or head[-1].kind != "id":
                self.fail(f"parameters of '{fn.name}' need names", head[0] if head else name_tok)
            fn.params.append(Param(head[-1].text, spell(head[:-1]), spell(default) if default else None))
        if fn.params and re.search(r"\bContext\s*&", fn.params[0].type):
            fn.context = True
            fn.params = fn.params[1:]
        # The rest: qualifiers, then ';' or a body.
        while True:
            tok = self.peek()
            if tok is None:
                self.fail("unexpected end of file in a function", name_tok)
            if tok.text == ";":
                self.i += 1
                break
            if tok.text == "{":
                self.skip_balanced()
                break
            self.i += 1
        self.functions.append(fn)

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

def spell(toks: List[Tok]) -> str:
    """Tokens back to text: a space only between two words ("const std::string&", "unsigned int")."""
    out = ""
    prev: Optional[Tok] = None
    for tok in toks:
        if prev is not None and prev.kind in ("id", "num") and tok.kind in ("id", "num"):
            out += " "
        elif prev is not None and prev.text == "," :
            out += " "
        out += tok.text
        prev = tok
    return out


def attr_value(a: Attr):
    """An attribute for JSON: true for flags, else the value (string literals decoded)."""
    if a.value is None:
        return True
    v = a.value
    try:
        text = json.loads(v)
    except ValueError:
        text = v[1:-1]
    if a.word:
        if text in ("true", "false"):
            return text == "true"
        number = text.replace("'", "").rstrip("fFuUlL") if not text.lower().startswith("0x") else text
        try:
            return int(number, 0)
        except ValueError:
            try:
                return float(number)
            except ValueError:
                return text  # a word (Asset = Texture)
    return text


def attrs_json(attrs: List[Attr]) -> dict:
    return {a.key: attr_value(a) for a in attrs}


def manifest_part(name: str, structs: List[Struct], enums: List[Enum], functions: List[Function]) -> dict:
    """This module's part of the reflection manifest (ayana_manifest.py merges and resolves the types)."""
    def where(path: str, line: int) -> str:
        return f"{path}:{line}"
    return {
        "module": name,
        "enums": [{
            "name": e.name, "qualified": e.qualified, "doc": e.doc, "attributes": attrs_json(e.attrs),
            "values": [{"name": v, "doc": d} for v, d in zip(e.values, e.value_docs)],
            "source": where(e.path, e.line),
        } for e in enums],
        "types": [{
            "name": s.name, "qualified": s.qualified, "kind": "component" if s.component else "struct",
            "displayName": attr_value(next(a for a in s.attrs if a.key == "DisplayName"))
            if any(a.key == "DisplayName" for a in s.attrs) else display_name(s.name),
            "doc": s.doc, "attributes": attrs_json(s.attrs),
            "fields": [{
                "name": f.name,
                "displayName": attr_value(next(a for a in f.attrs if a.key == "DisplayName"))
                if any(a.key == "DisplayName" for a in f.attrs) else display_name(f.name),
                "type": f.type, "default": f.default, "doc": f.doc, "attributes": attrs_json(f.attrs),
            } for f in s.fields],
            "source": where(s.path, s.line),
        } for s in structs],
        "functions": [{
            "name": fn.name, "qualified": fn.qualified, "doc": fn.doc, "attributes": attrs_json(fn.attrs),
            "returns": fn.returns, "context": fn.context,
            "params": [{"name": p.name, "type": p.type, "default": p.default} for p in fn.params],
            "source": where(fn.path, fn.line),
        } for fn in functions],
    }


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


def parse_headers(headers: List[str], functions: Optional[List[Function]] = None) -> Tuple[List[Struct], List[Enum]]:
    structs: List[Struct] = []
    enums: List[Enum] = []
    for h in headers:
        with open(h, encoding="utf-8") as f:
            src = f.read()
        comments: List[Comment] = []
        toks = tokenize(src, h, comments)
        p = Parser(toks, h, comments)
        p.parse()
        structs += p.structs
        enums += p.enums
        if functions is not None:
            functions += p.functions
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
    ap.add_argument("--out-json", help="this module's part of the reflection manifest")
    ap.add_argument("headers", nargs="+")
    args = ap.parse_args(argv)
    if not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", args.name):
        print(f"error: --name must be a C identifier: {args.name}", file=sys.stderr)
        return 2
    headers = [os.path.abspath(h).replace("\\", "/") for h in args.headers]
    functions: List[Function] = []
    try:
        structs, enums = parse_headers(headers, functions)
    except ReflectError as e:
        print(e, file=sys.stderr)
        return 1
    cpp, header = generate(args.name, headers, structs, enums)
    write(args.out_cpp, cpp)
    write(args.out_header, header)
    if args.out_json:
        write(args.out_json, json.dumps(manifest_part(args.name, structs, enums, functions), indent=1) + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
