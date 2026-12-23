#include "ayana/scripting/ScriptProperties.h"

#include <Luau/Allocator.h>
#include <Luau/Ast.h>
#include <Luau/Parser.h>

#include <format>
#include <optional>

namespace ayana::scripting {

namespace {

std::optional<double> number(Luau::AstExpr* e) {
    if (auto* n = e->as<Luau::AstExprConstantNumber>()) return n->value;
    if (auto* u = e->as<Luau::AstExprUnary>(); u && u->op == Luau::AstExprUnary::Op::Minus)
        if (const auto v = number(u->expr)) return -*v;
    if (auto* g = e->as<Luau::AstExprGroup>()) return number(g->expr);
    return std::nullopt;
}

// A literal property value, or nullopt.
std::optional<PropertyDecl> literal(Luau::AstExpr* e) {
    PropertyDecl p;
    if (const auto n = number(e)) {
        p.type = scene::ScriptValueType::Number;
        p.number = *n;
        return p;
    }
    if (auto* b = e->as<Luau::AstExprConstantBool>()) {
        p.type = scene::ScriptValueType::Bool;
        p.flag = b->value;
        return p;
    }
    if (auto* s = e->as<Luau::AstExprConstantString>()) {
        p.type = scene::ScriptValueType::String;
        p.text.assign(s->value.data, s->value.size);
        return p;
    }
    if (auto* c = e->as<Luau::AstExprCall>()) { // vec(x, y, z), range(value, min, max, step)
        auto* fn = c->func->as<Luau::AstExprGlobal>();
        if (fn && std::string_view(fn->name.value) == "range" && (c->args.size == 3 || c->args.size == 4)) {
            double v[4] = {0, 0, 0, 0};
            for (size_t i = 0; i < c->args.size; ++i) {
                const auto n = number(c->args.data[i]);
                if (!n) return std::nullopt;
                v[i] = *n;
            }
            p.type = scene::ScriptValueType::Number;
            p.number = v[0];
            p.min = v[1];
            p.max = v[2];
            p.step = v[3];
            return p;
        }
        if (!fn || std::string_view(fn->name.value) != "vec" || c->args.size > 3) return std::nullopt;
        float v[3] = {0, 0, 0};
        for (size_t i = 0; i < c->args.size; ++i) {
            const auto n = number(c->args.data[i]);
            if (!n) return std::nullopt;
            v[i] = static_cast<float>(*n);
        }
        p.type = scene::ScriptValueType::Vector;
        p.vector = {v[0], v[1], v[2]};
        return p;
    }
    return std::nullopt;
}

} // namespace

std::vector<PropertyDecl> parseScriptProperties(std::string_view source, std::vector<std::string>* problems) {
    std::vector<PropertyDecl> out;
    Luau::Allocator allocator;
    Luau::AstNameTable names(allocator);
    const Luau::ParseResult result = Luau::Parser::parse(source.data(), source.size(), names, allocator);
    if (!result.errors.empty()) {
        if (problems)
            problems->push_back(std::format("line {}: {}", result.errors.front().getLocation().begin.line + 1,
                                            result.errors.front().getMessage()));
        return out;
    }
    // The last top-level `properties = { ... }` (or `local properties = { ... }`) wins, like at run time.
    Luau::AstExprTable* table = nullptr;
    for (Luau::AstStat* stat : result.root->body) {
        if (auto* a = stat->as<Luau::AstStatAssign>()) {
            for (size_t i = 0; i < a->vars.size && i < a->values.size; ++i) {
                auto* g = a->vars.data[i]->as<Luau::AstExprGlobal>();
                if (g && std::string_view(g->name.value) == "properties")
                    if (auto* t = a->values.data[i]->as<Luau::AstExprTable>()) table = t;
            }
        } else if (auto* l = stat->as<Luau::AstStatLocal>()) {
            for (size_t i = 0; i < l->vars.size && i < l->values.size; ++i)
                if (std::string_view(l->vars.data[i]->name.value) == "properties")
                    if (auto* t = l->values.data[i]->as<Luau::AstExprTable>()) table = t;
        }
    }
    if (!table) return out;
    for (const Luau::AstExprTable::Item& item : table->items) {
        if (item.kind != Luau::AstExprTable::Item::Kind::Record) continue;
        auto* key = item.key->as<Luau::AstExprConstantString>();
        if (!key) continue;
        const std::string name(key->value.data, key->value.size);
        if (auto p = literal(item.value)) {
            p->name = name;
            out.push_back(std::move(*p));
        } else if (problems) {
            problems->push_back(std::format("line {}: property '{}' isn't a literal (number, boolean, string or "
                                            "vec(x, y, z), range(value, min, max)); it isn't shown in the Inspector",
                                            item.value->location.begin.line + 1, name));
        }
    }
    return out;
}

} // namespace ayana::scripting
