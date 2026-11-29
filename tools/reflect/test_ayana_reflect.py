#!/usr/bin/env python3
"""Tests for ayana_reflect.py: parsing edge cases and error messages. Run directly or via ctest."""

import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ayana_reflect as ar  # noqa: E402


def parse(src: str):
    comments = []
    p = ar.Parser(ar.tokenize(src, "t.h", comments), "t.h", comments)
    p.parse()
    return p


def fields(src: str, struct: str = None):
    p = parse(src)
    s = p.structs[0] if struct is None else next(x for x in p.structs if x.name == struct)
    return [f.name for f in s.fields]


class ParseTests(unittest.TestCase):
    def test_basic_component(self):
        p = parse("""
            namespace a::b {
            AYANA_COMPONENT(Category = "Physics", Hidden)
            struct Body {
                float mass = 1.0f;
                int x{3};
                std::vector<std::pair<int, int>> pairs;
                std::string s = "};{";
            };
            }""")
        self.assertEqual(len(p.structs), 1)
        s = p.structs[0]
        self.assertEqual(s.qualified, "a::b::Body")
        self.assertTrue(s.component)
        self.assertEqual([f.name for f in s.fields], ["mass", "x", "pairs", "s"])
        self.assertEqual([(a.key, a.value) for a in s.attrs], [("Category", '"Physics"'), ("Hidden", None)])

    def test_skips_functions_statics_aliases_and_nested_types(self):
        src = """
            AYANA_STRUCT()
            struct S {
                int a = 0;
                S() = default;
                explicit S(int v) : a(v), b{v, 2}, c() { if (v) { a = 1; } }
                int get() const { return a; }
                void set(int v) noexcept;
                bool operator==(const S&) const = default;
                auto operator()(int x) -> int { return x; }
                static constexpr int kMax = 4;
                static int count;
                inline static int other = 1;
                using Alias = int;
                typedef int T;
                template <class U> U conv() const { return U{}; }
                friend bool operator<(const S&, const S&);
                static_assert(sizeof(int) == 4);
                struct Inner { int z; };
                enum class E { A, B };
                int b = 1;
                decltype(a) c = 2;
            };"""
        self.assertEqual(fields(src), ["a", "b", "c"])

    def test_access_specifiers(self):
        self.assertEqual(fields("AYANA_STRUCT() class C { public: int a; private: void f(); public: int b; };"),
                         ["a", "b"])
        with self.assertRaisesRegex(ar.ReflectError, "isn't public"):
            parse("AYANA_STRUCT() class C { int hidden; };")
        # Private members are fine when ignored.
        self.assertEqual(fields("AYANA_STRUCT() struct C { private: AYANA_IGNORE() int x; public: int y; };"), ["y"])

    def test_field_annotations(self):
        p = parse("""AYANA_STRUCT() struct S {
            AYANA_FIELD(Min = -1, Max = 2.5f, Tooltip = "a \\"b\\"") float v;
            AYANA_IGNORE() int skipped;
            AYANA_FIELD(DisplayName = "Nice") int n;
        };""")
        f = p.structs[0].fields
        self.assertEqual([x.name for x in f], ["v", "n"])
        self.assertEqual([(a.key, a.value) for a in f[0].attrs],
                         [("Min", '"-1"'), ("Max", '"2.5f"'), ("Tooltip", '"a \\"b\\""')])

    def test_enums(self):
        p = parse("""namespace n {
            AYANA_ENUM() enum class Shape : unsigned char { Box, Circle = 5, Mask = (1 << 3), Last };
            AYANA_ENUM() enum Plain { One, Two, };
        }""")
        self.assertEqual([e.qualified for e in p.enums], ["n::Shape", "n::Plain"])
        self.assertEqual(p.enums[0].values, ["Box", "Circle", "Mask", "Last"])
        self.assertEqual(p.enums[1].values, ["One", "Two"])

    def test_nested_reflected_types(self):
        p = parse("""namespace n { AYANA_COMPONENT() struct Outer {
            AYANA_STRUCT() struct Inner { int v; };
            AYANA_ENUM() enum class Mode { A };
            Inner inner;
            Mode mode;
        }; }""")
        self.assertEqual([s.qualified for s in p.structs], ["n::Outer", "n::Outer::Inner"])
        self.assertEqual(p.enums[0].qualified, "n::Outer::Mode")
        self.assertEqual([f.name for f in p.structs[0].fields], ["inner", "mode"])

    def test_ignores_unannotated_code(self):
        p = parse("""
            #include <x.h>
            #define MACRO(a) { a }
            /* AYANA_COMPONENT() struct Fake { int x; }; */
            // AYANA_COMPONENT() struct Fake2 {};
            struct Plain { AYANA_FIELD() int x; void f() { "}"; '}'; } };
            template <class T> struct Tpl { T t; };
            inline int func(int a) { return a > 1 ? a : 2; }
            extern "C" { int c_function(void); }
            namespace alias = std;
            namespace { int hidden; }
        """)
        self.assertEqual(p.structs, [])
        self.assertEqual(p.enums, [])

    def test_display_names(self):
        self.assertEqual(ar.display_name("pixelsPerUnit"), "Pixels Per Unit")
        self.assertEqual(ar.display_name("mass"), "Mass")
        self.assertEqual(ar.display_name("m_viewHeight"), "View Height")
        self.assertEqual(ar.display_name("is2D"), "Is 2D")
        self.assertEqual(ar.display_name("uvScale"), "Uv Scale")
        self.assertEqual(ar.display_name("HTTPServer"), "HTTP Server")
        self.assertEqual(ar.display_name("snake_case_name"), "Snake case name")


class ErrorTests(unittest.TestCase):
    def check(self, src: str, message: str):
        with self.assertRaisesRegex(ar.ReflectError, message):
            parse(src)

    def test_errors(self):
        self.check("AYANA_STRUCT() struct S : Base { int a; };", "base classes")
        self.check("AYANA_STRUCT() struct S { int a : 3; };", "bit-fields")
        self.check("AYANA_STRUCT() struct S { int a[4]; };", "C arrays")
        self.check("AYANA_STRUCT() struct S { int a, b; };", "one member per line")
        self.check("AYANA_STRUCT() struct S { int a = 1, b = 2; };", "one member per line")
        self.check("AYANA_STRUCT() struct S { int& r; };", "references")
        self.check("AYANA_STRUCT() struct S { AYANA_FIELD(Mni = 0) int a; };", "unknown attribute 'Mni'")
        self.check("AYANA_STRUCT() struct S { AYANA_FIELD(Min = 0, Min = 1) int a; };", "given twice")
        self.check("AYANA_STRUCT() struct S { AYANA_FIELD(Min 0) int a; };", "expected 'Min = value'")
        self.check("AYANA_STRUCT() struct S { AYANA_FIELD() void f(); };", "isn't followed by a data member")
        self.check("AYANA_STRUCT() struct S { AYANA_FIELD() };", "isn't followed by a data member")
        self.check("AYANA_FIELD() int x;", "outside a reflected struct")
        self.check("AYANA_STRUCT() int x;", "must be followed by a struct")
        self.check("AYANA_STRUCT() struct S;", "not a declaration")
        self.check("AYANA_ENUM() struct S {};", "must be followed by an enum")
        self.check("AYANA_ENUM() enum class E {};", "no enumerators")
        self.check("namespace { AYANA_STRUCT() struct S { int a; }; }", "anonymous namespace")
        self.check("AYANA_STRUCT(Min = 1) struct S { int a; };", "unknown attribute 'Min'")
        self.check("AYANA_STRUCT() struct S { int a;", "end of file")
        self.check("AYANA_STRUCT()", "isn't followed by a type")
        self.check("/* unterminated", "unterminated comment")

    def test_error_has_file_and_line(self):
        with self.assertRaises(ar.ReflectError) as ctx:
            parse("\n\nAYANA_STRUCT() struct S {\n  int a[2];\n};")
        self.assertTrue(str(ctx.exception).startswith("t.h:4: error:"), str(ctx.exception))

    def test_duplicate_names_across_headers(self):
        import tempfile
        with tempfile.TemporaryDirectory() as d:
            a = os.path.join(d, "a.h")
            b = os.path.join(d, "b.h")
            with open(a, "w") as f:
                f.write("namespace x { AYANA_STRUCT() struct S { int a; }; }")
            with open(b, "w") as f:
                f.write("namespace y { AYANA_STRUCT() struct S { int b; }; }")
            with self.assertRaisesRegex(ar.ReflectError, "name 'S' is also used"):
                ar.parse_headers([a, b])


class GenerateTests(unittest.TestCase):
    def test_output(self):
        p = parse('namespace n { AYANA_ENUM() enum class E { A }; '
                  'AYANA_COMPONENT(Icon = "i") struct C { AYANA_FIELD(Color) float rgb; }; }')
        cpp, header = ar.generate("mod", ["/x/c.h"], p.structs, p.enums)
        self.assertIn('#include "/x/c.h"', cpp)
        self.assertIn("void register_mod(Registry& r) {", cpp)
        self.assertIn('if (!r.beginModule("mod")) return;', cpp)
        self.assertIn('r.addEnum<::n::E>("E", "n::E", {}, {', cpp)
        self.assertIn('{"A", ::n::E::A},', cpp)
        self.assertIn('TypeInfo& t = r.addStruct<T>("C", "n::C", "C", {{"Icon", "i"}}, true);', cpp)
        self.assertIn('r.addField<&T::rgb>(t, "rgb", "Rgb", {{"Color", ""}});', cpp)
        self.assertIn("void register_mod(Registry& r);", header)


class ManifestTests(unittest.TestCase):
    """Doc comments, field types and defaults, functions, and the JSON part (D-053)."""

    def test_doc_comments(self):
        p = parse("""
            // Unrelated comment.

            /// A body.
            /// Two lines.
            AYANA_COMPONENT()
            struct Body {
                // Mass in kg.
                AYANA_FIELD(Min = 0) float mass = 1.0f;
                int count = 0;  // how many
                // -----------
                bool flag;
            };
            AYANA_ENUM() enum class Shape {
                Box,  // square
                // Round.
                Circle,
                Capsule,
            };
        """)
        s = p.structs[0]
        self.assertEqual(s.doc, "A body.\nTwo lines.")
        self.assertEqual([f.doc for f in s.fields], ["Mass in kg.", "how many", ""])
        self.assertEqual(p.enums[0].value_docs, ["square", "Round.", ""])

    def test_field_types_and_defaults(self):
        p = parse("""AYANA_STRUCT() struct S {
            const char* a = "x";
            std::vector<std::pair<int, float>> b;
            math::vec3 c{1.0f, 2.0f, 3.0f};
            unsigned int d = 0u;
        };""")
        got = [(f.name, f.type, f.default) for f in p.structs[0].fields]
        self.assertEqual(got, [("a", "const char*", '"x"'), ("b", "std::vector<std::pair<int, float>>", None),
                               ("c", "math::vec3", "{1.0f, 2.0f, 3.0f}"), ("d", "unsigned int", "0u")])

    def test_functions(self):
        p = parse("""namespace a::api {
            struct Context;
            /// Finds things.
            AYANA_FUNCTION(Group = scene, Name = find)
            std::optional<EntityId> scene_find(Context& ctx, std::string_view name);

            AYANA_FUNCTION(Group = Entity, Method = play)
            [[nodiscard]] inline void entity_play(Context& ctx, EntityId e, i32 count = 1,
                                                  std::optional<float> fps = std::nullopt) { body(); }

            AYANA_FUNCTION() int plain(void);
        }""")
        f, g, h = p.functions
        self.assertEqual((f.name, f.qualified, f.returns, f.context, f.doc),
                         ("scene_find", "a::api::scene_find", "std::optional<EntityId>", True, "Finds things."))
        self.assertEqual([(x.name, x.type, x.default) for x in f.params], [("name", "std::string_view", None)])
        self.assertEqual([(x.name, x.type, x.default) for x in g.params],
                         [("e", "EntityId", None), ("count", "i32", "1"), ("fps", "std::optional<float>", "std::nullopt")])
        self.assertEqual((h.returns, h.params, h.context), ("int", [], False))
        with self.assertRaisesRegex(ar.ReflectError, "need names"):
            parse("AYANA_FUNCTION() void f(int);")
        with self.assertRaisesRegex(ar.ReflectError, "unknown attribute 'Nope'"):
            parse("AYANA_FUNCTION(Nope) void f();")

    def test_json_part(self):
        p = parse("""namespace n {
            AYANA_ENUM() enum class E { A };
            AYANA_COMPONENT(Category = "Physics") struct C { AYANA_FIELD(Min = 0, Max = 2.5f, Color, Asset = Texture,
                Tooltip = "t") float v = 1; };
            AYANA_FUNCTION(Group = g) void f(int x = 3);
        }""")
        part = ar.manifest_part("mod", p.structs, p.enums, p.functions)
        self.assertEqual(part["module"], "mod")
        field = part["types"][0]["fields"][0]
        self.assertEqual(field["attributes"], {"Min": 0, "Max": 2.5, "Color": True, "Asset": "Texture", "Tooltip": "t"})
        self.assertEqual((field["type"], field["default"]), ("float", "1"))
        self.assertEqual(part["types"][0]["attributes"], {"Category": "Physics"})
        self.assertEqual(part["functions"][0]["params"], [{"name": "x", "type": "int", "default": "3"}])
        self.assertEqual(part["enums"][0]["values"], [{"name": "A", "doc": ""}])


if __name__ == "__main__":
    unittest.main(verbosity=1)
