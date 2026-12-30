#include "BehaviorPanel.h"
#include "GraphParts.h"

#include "../app/Icons.h"

#include <ayana/core/Log.h>
#include <ayana/scripting/ScriptSystem.h>

#include <cmath>
#include <filesystem>
#include <format>

namespace ayana::editor {

using Node = scene::Behavior::Node;
using Kind = scene::BehaviorKind;
using Param = scene::BehaviorParam;
using scene::BehaviorSystem;

namespace {
constexpr float kSide = 290.0f, kWide = 720.0f;
constexpr float kBox = 172.0f, kTall = 48.0f, kAcross = 216.0f, kGap = 14.0f; // a step's size, from one column to the next, between steps
constexpr int kStart = 1000000;                                               // the start's box: a box's id is over 0

const Color& colorOf(Kind::Group g) {
    const ThemeColors& c = colors();
    switch (g) {
    case Kind::Group::Order: return c.wireFour;
    case Kind::Group::Change: return c.wirePair;
    case Kind::Group::Check: return c.wireColor;
    case Kind::Group::Action: break;
    }
    return c.wireNumber;
}
const char* groupName(Kind::Group g) {
    switch (g) {
    case Kind::Group::Order: return "Order";
    case Kind::Group::Change: return "How It Ends";
    case Kind::Group::Check: return "Checks";
    case Kind::Group::Action: break;
    }
    return "Actions";
}

// The list a slot is in, and the step with an id, in a tree whose `line`s are ids.
Node* find(std::vector<Node>& nodes, int id) {
    for (Node& n : nodes) {
        if (n.line == id) return &n;
        if (Node* in = find(n.children, id)) return in;
    }
    return nullptr;
}
int number(std::vector<Node>& nodes, int from = 0) { // gives each its id
    for (Node& n : nodes) {
        n.line = ++from;
        from = number(n.children, from);
    }
    return from;
}
} // namespace

BehaviorPanel::BehaviorPanel() : Panel("Behavior", "Behavior", icons::kNetwork) { open = false; }

bool BehaviorPanel::locked(const EditorContext& ctx) const { return m_unreadable || ctx.playing || !ctx.assetOps.writeText; }

void BehaviorPanel::tell(std::string notice) {
    m_notice = std::move(notice);
    m_noticeUntil = ImGui::GetTime() + 4.0;
}

void BehaviorPanel::follow(EditorContext& ctx) {
    std::string path;
    if (ctx.selectedAsset != m_lastAsset) path = m_lastAsset = ctx.selectedAsset;
    if (ctx.selected != m_lastObject) {
        m_lastObject = ctx.selected;
        if (ctx.scene && ctx.scene->exists(ctx.selected))
            if (const auto* t = ctx.scene->get<scene::BehaviorTree>(ctx.selected); t && !t->behavior.empty()) path = t->behavior;
    }
    if (path == m_path || !path.ends_with(".behavior")) return;
    flush(ctx);
    m_path = path;
    m_revision = ~0ull;
    m_canvas.selected.clear();
    m_canvas.showAll();
    if (m_view == View::Settings) m_view = View::Tree;
}

bool BehaviorPanel::reload(EditorContext& ctx) {
    const u64 revision = revisionOf(ctx, m_path);
    if (revision == m_revision) return true;
    const auto text = readAsset(ctx, m_path);
    if (!text) return false;
    m_revision = revision;
    m_text = *text;
    m_errors.clear();
    m_file = scene::parseBehavior(m_text, m_errors);
    number(m_file.nodes);
    // One that only has something left to fill in can be edited here; a line that couldn't be read would be gone.
    std::vector<std::string> again;
    scene::parseBehavior(scene::writeBehavior(m_file), again);
    m_unreadable = again.size() != m_errors.size();
    m_change.clear();
    place();
    return true;
}

void BehaviorPanel::save(EditorContext& ctx, const std::string& what) {
    m_change.clear();
    m_text = scene::writeBehavior(m_file);
    const std::string name = std::format("{} in {}", what, std::filesystem::path(m_path).filename().string());
    if (const std::string e = ctx.assetOps.writeText(m_path, m_text, name); !e.empty()) log::error("{}", e);
    m_revision = revisionOf(ctx, m_path);
    m_errors.clear();
    scene::parseBehavior(m_text, m_errors);
    number(m_file.nodes);
    place();
}

void BehaviorPanel::flush(EditorContext& ctx) {
    if (!m_change.empty() && !m_path.empty() && !locked(ctx)) save(ctx, std::string(m_change));
    m_change.clear();
}

// Where each step is: what it holds is to its right, from the top down in the order it's done.
void BehaviorPanel::place() {
    m_placed.clear();
    float y = 0.0f;
    const auto walk = [&](const auto& self, const std::vector<Node>& nodes, int parent, float x) -> void {
        for (usize i = 0; i < nodes.size(); ++i) {
            const usize at = m_placed.size();
            const int id = static_cast<int>(at) + 1;
            m_placed.push_back({&nodes[i], id, parent, static_cast<int>(i), id, {x, y}, 0.0f});
            if (nodes[i].children.empty()) y += kTall + kGap;
            else self(self, nodes[i].children, id, x + kAcross);
            m_placed[at].last = static_cast<int>(m_placed.size());
            m_placed[at].bottom = y - kGap;
        }
    };
    walk(walk, m_file.nodes, 0, kAcross);
}

scene::EntityId BehaviorPanel::object(const EditorContext& ctx) const {
    if (!ctx.scene) return scene::kNoEntity;
    const auto has = [&](scene::EntityId e) {
        const auto* t = ctx.scene->exists(e) ? ctx.scene->get<scene::BehaviorTree>(e) : nullptr;
        return t && t->behavior == m_path;
    };
    if (has(ctx.selected)) return ctx.selected;
    for (const scene::EntityId e : ctx.scene->all())
        if (has(e)) return e;
    return scene::kNoEntity;
}

std::vector<int> BehaviorPanel::chosen() const {
    std::vector<int> out;
    int under = 0; // up to this one they're under the last
    for (const int id : m_canvas.selected) {
        if (id <= under || id > static_cast<int>(m_placed.size())) continue;
        out.push_back(id);
        under = m_placed[static_cast<usize>(id) - 1].last;
    }
    return out;
}

// The place in the tree that's nearest to a box let go with its corner there, and a line that shows it.
std::optional<BehaviorPanel::Slot> BehaviorPanel::slotAt(ImVec2 corner, ImVec2& a, ImVec2& b) const {
    const std::vector<int> moved = chosen();
    const auto moves = [&](int id) { return std::ranges::any_of(moved, [&](int m) { return id >= m && id <= m_placed[static_cast<usize>(m) - 1].last; }); };
    std::optional<Slot> best;
    float nearest = FLT_MAX;
    const float middle = corner.y + kTall * 0.5f;
    for (int parent = 0; parent <= static_cast<int>(m_placed.size()); ++parent) {
        const Placed* p = parent ? &m_placed[static_cast<usize>(parent) - 1] : nullptr;
        if (p && (moves(parent) || !scene::behaviorKind(p->node->kind)->holds)) continue;
        const float x = (p ? p->at.x : 0.0f) + kAcross;
        const auto offer = [&](int index, float y) {
            const float far = std::abs(corner.x - x) + std::abs(middle - y);
            if (far >= nearest) return;
            nearest = far;
            best = Slot{parent, index};
            a = {x, y};
            b = {x + kBox, y};
        };
        const std::vector<Node>& children = p ? p->node->children : m_file.nodes;
        if (children.empty()) offer(0, (p ? p->at.y : 0.0f) + kTall * 0.5f);
        int child = parent + 1;
        for (int i = 0; i < static_cast<int>(children.size()); ++i) {
            const Placed& c = m_placed[static_cast<usize>(child) - 1];
            offer(i, c.at.y - kGap * 0.5f);
            if (i + 1 == static_cast<int>(children.size())) offer(i + 1, c.bottom + kGap * 0.5f);
            child = c.last + 1;
        }
    }
    return best;
}

void BehaviorPanel::move(EditorContext& ctx, Slot to, bool copy) {
    const std::vector<int> ids = chosen();
    if (ids.empty()) return;
    const std::vector<Node> before = m_file.nodes;
    std::vector<Node> taken;
    for (const int id : ids) taken.push_back(*find(m_file.nodes, id));
    if (!copy) {
        // The slot is counted without those that leave its list.
        const auto& list = to.parent ? find(m_file.nodes, to.parent)->children : m_file.nodes;
        int index = to.index;
        for (int i = 0; i < std::min(to.index, static_cast<int>(list.size())); ++i)
            if (std::ranges::find(ids, list[static_cast<usize>(i)].line) != ids.end()) --index;
        to.index = index;
        const auto drop = [&](const auto& self, std::vector<Node>& nodes) -> void {
            std::erase_if(nodes, [&](const Node& n) { return std::ranges::find(ids, n.line) != ids.end(); });
            for (Node& n : nodes) self(self, n.children);
        };
        drop(drop, m_file.nodes);
    }
    std::vector<Node>& list = to.parent ? find(m_file.nodes, to.parent)->children : m_file.nodes;
    to.index = std::clamp(to.index, 0, static_cast<int>(list.size()));
    constexpr int kTag = -1000; // to know them by once each has a new number
    for (usize i = 0; i < taken.size(); ++i) taken[i].line = kTag - static_cast<int>(i);
    const usize count = taken.size();
    list.insert(list.begin() + to.index, std::make_move_iterator(taken.begin()), std::make_move_iterator(taken.end()));
    if (!copy && m_file.nodes == before) {
        number(m_file.nodes);
        place();
        return;
    }
    m_canvas.selected.clear();
    int id = 0;
    const auto mark = [&](const auto& self, const std::vector<Node>& nodes) -> void {
        for (const Node& n : nodes) {
            ++id;
            if (n.line <= kTag) m_canvas.selected.insert(id);
            self(self, n.children);
        }
    };
    mark(mark, m_file.nodes);
    save(ctx, std::string(copy ? "Duplicate " : "Move ") + (count == 1 ? "Step" : "Steps"));
}

void BehaviorPanel::remove(EditorContext& ctx, bool keepUnder) {
    if (locked(ctx)) return;
    const std::vector<int> ids = chosen();
    if (ids.empty()) return;
    const auto drop = [&](const auto& self, std::vector<Node>& nodes) -> void {
        std::vector<Node> left;
        for (Node& n : nodes) {
            const bool goes = std::ranges::find(ids, n.line) != ids.end();
            self(self, n.children);
            if (!goes) left.push_back(std::move(n));
            else if (keepUnder) std::ranges::move(n.children, std::back_inserter(left));
        }
        nodes = std::move(left);
    };
    drop(drop, m_file.nodes);
    m_canvas.selected.clear();
    save(ctx, ids.size() == 1 ? "Delete Step" : "Delete Steps");
}

void BehaviorPanel::add(EditorContext& ctx, const Kind& kind) {
    std::vector<Node>& list = m_addAt.parent ? find(m_file.nodes, m_addAt.parent)->children : m_file.nodes;
    Node n = scene::makeBehaviorNode(kind);
    if (!m_file.values.empty())
        for (usize i = 0; i < kind.params.size(); ++i)
            if (kind.params[i].kind == Param::Kind::Value) n.args[i] = m_file.values.front().name;
    n.line = -1;
    list.insert(list.begin() + std::clamp(m_addAt.index, 0, static_cast<int>(list.size())), std::move(n));
    int id = 0, made = 0;
    const auto look = [&](const auto& self, const std::vector<Node>& nodes) -> void {
        for (const Node& o : nodes) {
            ++id;
            if (o.line == -1) made = id;
            self(self, o.children);
        }
    };
    look(look, m_file.nodes);
    m_canvas.selected = {made};
    save(ctx, std::string("Add ") + kind.title);
}

void BehaviorPanel::askAdd(Slot at) {
    m_addAt = at;
    m_search[0] = '\0';
    m_focusSearch = true;
}

// Under the selected step when it holds others, else after it; with none selected, at the end.
void BehaviorPanel::askAddThere() {
    const std::vector<int> ids = chosen();
    if (ids.empty()) return askAdd({0, static_cast<int>(m_file.nodes.size())});
    const Placed& p = m_placed[static_cast<usize>(ids.back()) - 1];
    if (scene::behaviorKind(p.node->kind)->holds) askAdd({p.id, static_cast<int>(p.node->children.size())});
    else askAdd({p.parent, p.index + 1});
}

void BehaviorPanel::draw(EditorContext& ctx) {
    if (!m_change.empty() && !ImGui::IsAnyItemActive()) flush(ctx);
    follow(ctx);
    if (m_path.empty() || !reload(ctx)) {
        const int pressed = ui::emptyState(icon(), m_path.empty() ? "No behavior open" : "This behavior is gone",
                                           "Select a behavior in Assets, or an object with a Behavior Tree.", {{"##newBehavior", icons::kPlus, "New Behavior"}});
        if (pressed == 0 && ctx.assetOps.newBehavior)
            if (std::string p = ctx.assetOps.newBehavior(ctx.currentAssetFolder); !p.empty()) ctx.selectedAsset = p;
        return;
    }
    const bool wide = ImGui::GetContentRegionAvail().x >= kWide;
    if (wide && m_view == View::Settings) m_view = View::Tree;
    drawTop(ctx, wide);
    if (m_unreadable) wrapped(std::format("Some of this file can't be read, so it isn't changed here: {}", m_errors.front()), colors().statusError);
    if (m_view == View::Text) return drawText(ctx);
    if (m_view == View::Tree) drawTree(ctx, {ImGui::GetContentRegionAvail().x - (wide ? kSide + 10.0f : 0.0f), ImGui::GetContentRegionAvail().y});
    if (wide) ImGui::SameLine(0.0f, 10.0f);
    if (wide || m_view == View::Settings) {
        ImGui::BeginChild("##side");
        drawSettings(ctx);
        ImGui::EndChild();
    }
}

void BehaviorPanel::drawTop(EditorContext& ctx, bool wide) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    static constexpr const char* kFew[] = {"Tree", "Text"};
    static constexpr const char* kAll[] = {"Tree", "Settings", "Text"};
    static constexpr View kFewViews[] = {View::Tree, View::Text};
    static constexpr View kAllViews[] = {View::Tree, View::Settings, View::Text};
    const std::span<const char* const> labels = wide ? std::span<const char* const>(kFew) : std::span<const char* const>(kAll);
    const std::span<const View> views = wide ? std::span<const View>(kFewViews) : std::span<const View>(kAllViews);
    int at = static_cast<int>(std::ranges::find(views, m_view) - views.begin());
    if (ui::segmented("##view", labels, at, m.inputHeight, 68.0f)) m_view = views[static_cast<usize>(at)];
    ui::debugRect("behavior.views");
    ImGui::SameLine(0.0f, 10.0f);
    if (m_view == View::Tree) {
        if (ui::secondaryButton("##add", icons::kPlus, "Step", {70.0f, m.inputHeight}, locked(ctx))) {
            askAddThere();
            ui::openMenu("##addStep");
        }
        ui::debugRect("behavior.add");
        ImGui::SameLine(0.0f, 4.0f);
        if (ui::iconButton("##fit", icons::kMaximize, m.inputHeight, "Show all of it", false, true)) m_canvas.showAll();
        ImGui::SameLine(0.0f, 10.0f);
    }
    ImGui::AlignTextToFramePadding();
    if (!m_notice.empty() && ImGui::GetTime() < m_noticeUntil) ImGui::TextColored(c.statusWarning.vec4(), "%s", m_notice.c_str());
    else {
        std::string name = std::filesystem::path(m_path).filename().string();
        if (ctx.playing)
            if (const scene::EntityId e = object(ctx); e != scene::kNoEntity) name += " on " + ctx.scene->name(e);
        ui::PathFont font;
        ImGui::TextColored(c.textMuted.vec4(), "%s", name.c_str());
    }
    drawAddMenu(ctx);
}

void BehaviorPanel::drawTree(EditorContext& ctx, ImVec2 size) {
    std::vector<BehaviorSystem::Shown> shown;
    if (ctx.playing && ctx.scripts && ctx.scripts->behaviors()) shown = ctx.scripts->behaviors()->shown(object(ctx));
    if (shown.size() != m_placed.size()) shown.clear();
    const std::vector<int> moving = m_canvas.dragging() ? chosen() : std::vector<int>{};
    const auto runs = [&](int id) {
        return id <= static_cast<int>(shown.size()) && shown[static_cast<usize>(id) - 1].result == BehaviorSystem::Result::Running && shown[static_cast<usize>(id) - 1].ago < 0.5f;
    };

    std::vector<NodeCanvas::Box> boxes;
    std::vector<NodeCanvas::Wire> wires;
    const auto pin = [](const Color& color) { return NodeCanvas::Pin{.label = {}, .color = color, .wired = true, .value = {}}; };
    boxes.push_back({.id = kStart, .title = "Start", .line = std::filesystem::path(m_path).stem().string(), .at = {0.0f, 0.0f}, .inputs = {}, .outputs = {pin(colors().textMuted)},
                     .accent = colors().textPrimary, .tip = "What's connected to it is done in order, from the top, and then again", .low = true});
    for (const Placed& p : m_placed) {
        const Kind& k = *scene::behaviorKind(p.node->kind);
        const std::string line = scene::writeBehaviorLine(*p.node);
        NodeCanvas::Box b{.id = p.id, .title = p.node->note.empty() ? k.title : p.node->note, .line = !p.node->note.empty() ? line : line.size() > p.node->kind.size() ? line.substr(p.node->kind.size() + 1) : std::string(),
                          .at = {p.at.x, p.at.y}, .accent = colorOf(k.group), .tip = k.tip, .low = true, .live = runs(p.id)};
        if (b.line.empty()) b.line = groupName(k.group);
        b.inputs.push_back(pin(p.parent ? colorOf(scene::behaviorKind(m_placed[static_cast<usize>(p.parent) - 1].node->kind)->group) : colors().textMuted));
        if (k.holds) b.outputs.push_back(pin(colorOf(k.group)));
        // What's under a step that's dragged goes along.
        if (!m_canvas.selected.contains(p.id) && std::ranges::any_of(moving, [&](int m) { return p.id > m && p.id <= m_placed[static_cast<usize>(m) - 1].last; }))
            b.at = {b.at.x + m_canvas.dragging()->x, b.at.y + m_canvas.dragging()->y};
        // What's wrong with it: asked about this step alone, as what's said of the file names lines of the text.
        scene::Behavior alone;
        alone.values = m_file.values;
        for (auto& v : alone.values) v.above.clear();
        alone.nodes = {*p.node};
        alone.nodes[0].above.clear();
        if (!alone.nodes[0].children.empty()) alone.nodes[0].children = {scene::makeBehaviorNode(*scene::behaviorKind("wait"))};
        std::vector<std::string> wrong;
        if (!m_errors.empty()) scene::parseBehavior(scene::writeBehavior(alone), wrong);
        if (!wrong.empty()) {
            b.wrong = true;
            const usize colon = wrong.front().find(": ");
            b.tip = colon == std::string::npos ? wrong.front() : wrong.front().substr(colon + 2);
        }
        boxes.push_back(std::move(b));
        wires.push_back({p.parent ? p.parent : kStart, 0, p.id, 0, runs(p.id)});
    }

    // Where a dragged one would go.
    m_canvas.mark.reset();
    std::optional<Slot> slot;
    if (!moving.empty()) {
        const Placed& p = m_placed[static_cast<usize>(moving.front()) - 1];
        ImVec2 a, b;
        slot = slotAt({p.at.x + m_canvas.dragging()->x, p.at.y + m_canvas.dragging()->y}, a, b);
        if (slot && !locked(ctx)) m_canvas.mark = std::pair(a, b);
    }
    const NodeCanvas::Happened did = m_canvas.draw("##canvas", size, boxes, wires, "behavior");
    if (did.opened && ImGui::GetWindowWidth() < kWide) m_view = View::Settings;
    if (locked(ctx)) return;

    if (!did.moved.empty() && slot) return move(ctx, *slot, false);
    if (did.wired && did.wired->to != kStart) { // to another step, as the last of what it holds
        const int to = did.wired->from == kStart ? 0 : did.wired->from;
        const Placed& p = m_placed[static_cast<usize>(did.wired->to) - 1];
        if (to >= p.id && to <= p.last) tell("A step can't be under itself");
        else {
            m_canvas.selected = {p.id};
            return move(ctx, {to, 1 << 20}, false);
        }
    } else if (did.unplugged) {
        tell("Every step is under another: let go of the wire on one, or drag the step");
    }
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    if (did.loose && did.loose->output) {
        const int parent = did.loose->node == kStart ? 0 : did.loose->node;
        askAdd({parent, 1 << 20});
        ui::openMenu("##addStep", mouse, mouse);
    }
    if (did.menu) {
        m_canvas.selected.erase(kStart);
        if (m_canvas.selected.empty()) {
            askAdd({0, 1 << 20});
            ui::openMenu("##addStep", mouse, mouse);
        } else {
            ui::openMenu("##stepMenu", mouse, mouse);
        }
    }
    bool ask = false;
    if (ui::beginPopup("##stepMenu")) {
        const std::vector<int> ids = chosen();
        const Placed* one = ids.size() == 1 ? &m_placed[static_cast<usize>(ids.front()) - 1] : nullptr;
        if (one && scene::behaviorKind(one->node->kind)->holds && ui::menuItem("Add Under It...")) {
            askAdd({one->id, 1 << 20});
            ask = true;
        }
        if (one && ui::menuItem("Add After It...")) {
            askAdd({one->parent, one->index + 1});
            ask = true;
        }
        if (one) ui::menuSeparator();
        const auto siblings = one ? (one->parent ? m_placed[static_cast<usize>(one->parent) - 1].node->children.size() : m_file.nodes.size()) : 0;
        const std::optional<Slot> before = one && one->index > 0 ? std::optional(Slot{one->parent, one->index - 1}) : std::nullopt;
        const std::optional<Slot> after = one && one->index + 1 < static_cast<int>(siblings) ? std::optional(Slot{one->parent, one->index + 2}) : std::nullopt;
        const Slot beside = one ? Slot{one->parent, one->index + 1} : Slot{0, 1 << 20};
        const bool under = one && !one->node->children.empty();
        if (one && ui::menuItem("Move Up", nullptr, false, before.has_value())) move(ctx, *before, false);
        else if (one && ui::menuItem("Move Down", nullptr, false, after.has_value())) move(ctx, *after, false);
        else if (ui::menuItem("Duplicate")) move(ctx, beside, true);
        else {
            ui::menuSeparator();
            if (ui::menuItem("Delete", "Del")) remove(ctx, false);
            else if (under && ui::menuItem("Delete, Keep What's Under It")) remove(ctx, true);
        }
        ui::endPopup();
    }
    if (ask) ui::openMenu("##addStep", mouse, mouse);
    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows)) {
        ctx.panelCommands.remove = [this, &ctx] { remove(ctx, false); };
        ctx.panelCommands.selectAll = [this] {
            for (const Placed& p : m_placed) m_canvas.selected.insert(p.id);
        };
    }
}

void BehaviorPanel::drawAddMenu(EditorContext& ctx) {
    if (!ui::beginPopup("##addStep", 230.0f)) return;
    const auto item = [&](const Kind& k) {
        const bool picked = ui::menuItem(k.title);
        ui::debugRect(std::string("behavior.add.") + k.name);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", k.tip);
        return picked;
    };
    if (m_focusSearch) {
        ImGui::SetKeyboardFocusHere();
        m_focusSearch = false;
    }
    ui::searchField("##search", m_search, sizeof m_search, "Search steps", 218.0f, metrics().inputHeight);
    ui::debugRect("behavior.add-search");
    const std::string wanted = lower(m_search);
    const Kind* picked = nullptr;
    if (wanted.empty()) {
        for (const Kind::Group g : {Kind::Group::Action, Kind::Group::Check, Kind::Group::Order, Kind::Group::Change})
            if (ui::beginMenu(groupName(g))) {
                for (const Kind& k : scene::behaviorKinds())
                    if (k.group == g && item(k)) picked = &k;
                ui::endMenu();
            }
    } else {
        std::vector<std::pair<int, const Kind*>> found;
        for (const Kind& k : scene::behaviorKinds()) {
            const std::string title = lower(k.title);
            const int rank = title.starts_with(wanted) || std::string_view(k.name).starts_with(wanted) ? 0 : title.find(wanted) != std::string::npos ? 1 : lower(k.tip).find(wanted) != std::string::npos ? 2 : 3;
            if (rank < 3) found.emplace_back(rank, &k);
        }
        std::ranges::stable_sort(found, {}, &std::pair<int, const Kind*>::first);
        if (found.empty()) ImGui::TextColored(colors().textMuted.vec4(), "No step is called that");
        if ((ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) && !found.empty()) picked = found.front().second;
        for (usize i = 0; i < std::min<usize>(found.size(), 12); ++i)
            if (item(*found[i].second)) picked = found[i].second;
    }
    if (picked) {
        add(ctx, *picked);
        ImGui::CloseCurrentPopup();
    }
    ui::endPopup();
}

void BehaviorPanel::drawSettings(EditorContext& ctx) {
    const std::vector<int> ids = chosen();
    ImGui::BeginDisabled(locked(ctx));
    if (m_canvas.selected.size() == 1 && ids.size() == 1) {
        if (Node* n = find(m_file.nodes, ids.front())) {
            ImGui::PushID(ids.front());
            drawNode(ctx, *n);
            ImGui::PopID();
        }
    } else if (ids.size() > 1) {
        heading(std::format("{} steps", m_canvas.selected.size()).c_str());
    }
    ImGui::EndDisabled();
    if (ids.empty()) drawWhole(ctx);
    ImGui::Dummy({0.0f, 8.0f});
}

// The selected step: what it does, its note, and its settings.
void BehaviorPanel::drawNode(EditorContext& ctx, Node& n) {
    const ThemeColors& c = colors();
    const Kind& k = *scene::behaviorKind(n.kind);
    heading(k.title);
    wrapped(k.tip, c.textMuted);
    ImGui::Dummy({0.0f, 2.0f});
    if (textRow("Note", n.note, "none", "What it's for. It's shown on the step, and ai.step gives it to scripts")) {
        std::ranges::replace(n.note, '\n', ' ');
        m_change = "Change Note";
    }
    ui::debugRect("behavior.note");
    for (usize i = 0; i < k.params.size(); ++i) {
        const Param& p = k.params[i];
        std::string& v = n.args[i];
        std::string label(p.name);
        label[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(label[0])));
        const std::string old = v;
        ImGui::PushID(static_cast<int>(i));
        switch (p.kind) {
        case Param::Kind::Switch: {
            bool on = v == "true";
            if (switchRow(label.c_str(), on, p.tip)) v = on ? "true" : "false";
            break;
        }
        case Param::Kind::Choice:
        case Param::Kind::Value: {
            std::vector<std::string> names;
            if (p.kind == Param::Kind::Choice) names.assign(p.choices.begin(), p.choices.end());
            else
                for (const auto& value : m_file.values) names.push_back(value.name);
            inspector::propertyLabel(label.c_str(), p.tip);
            if (names.empty()) ImGui::TextColored(c.textMuted.vec4(), "Click beside the steps to add one");
            else nameCombo("##choice", v, names, nullptr, ImGui::GetContentRegionAvail().x);
            break;
        }
        case Param::Kind::Clip: {
            const scene::EntityId e = object(ctx);
            inspector::propertyLabel(label.c_str(), p.tip);
            nameCombo("##clip", v, ctx.clipsOf && e != scene::kNoEntity ? ctx.clipsOf(e) : std::vector<std::string>{}, nullptr, ImGui::GetContentRegionAvail().x);
            break;
        }
        case Param::Kind::Place:
        case Param::Kind::Literal: { // typed, or one of those it knows
            inspector::propertyLabel(label.c_str(), p.tip);
            const float h = metrics().inputHeight;
            const bool done = textField("##text", v, ImGui::GetContentRegionAvail().x - h - 4.0f, p.fallback);
            ImGui::SameLine(0.0f, 4.0f);
            if (ui::iconButton("##known", icons::kChevronDown, h, "The places it knows", false, true)) ui::openMenu("##places");
            if (ui::beginPopup("##places")) {
                for (const char* name : {"target", "clue", "home", "self"})
                    if (ui::menuItem(name)) v = name;
                if (!m_file.values.empty()) ui::menuSeparator();
                for (const auto& value : m_file.values)
                    if (ui::menuItem(value.name.c_str())) v = value.name;
                ui::endPopup();
            }
            if (p.kind == Param::Kind::Literal && done) {
                const bool known = v == "target" || v == "clue" || v == "home" || v == "self" || std::ranges::any_of(m_file.values, [&](const auto& o) { return o.name == v; });
                if (!known && !scene::parseBehaviorValue(v)) v = // a text without its quotes
                    scene::writeBehaviorValue(v);
            }
            break;
        }
        case Param::Kind::Object: textRow(label.c_str(), v, std::string_view(p.name) == "map" ? "the scene's" : "an object's name", p.tip); break;
        default: textRow(label.c_str(), v, p.fallback, p.tip); break;
        }
        ui::debugRect("behavior.param." + std::string(p.name));
        ImGui::PopID();
        if (v != old) m_change = "Change " + label;
    }
}

// Nothing selected: the tree's values, as they are in the game while it plays.
void BehaviorPanel::drawWhole(EditorContext& ctx) {
    const ThemeColors& c = colors();
    const float h = metrics().inputHeight;
    heading("Values");
    if (ctx.playing && ctx.scripts && ctx.scripts->behaviors()) {
        const auto values = ctx.scripts->behaviors()->values(object(ctx));
        if (values.empty()) wrapped("No object in the scene does this now.", c.textMuted);
        for (const auto& [name, value] : values) {
            const auto* e = std::get_if<scene::EntityId>(&value);
            const std::string text = e ? (ctx.scene->exists(*e) ? ctx.scene->name(*e) : "gone") : scene::writeBehaviorValue(value);
            inspector::readonlyRow(name.c_str(), nullptr, text.c_str());
        }
        return;
    }
    ImGui::BeginDisabled(locked(ctx));
    std::optional<usize> gone;
    for (usize i = 0; i < m_file.values.size(); ++i) {
        auto& v = m_file.values[i];
        ImGui::PushID(static_cast<int>(i));
        const float width = ImGui::GetContentRegionAvail().x - h - 8.0f;
        std::string name = v.name;
        if (textField("##name", name, std::floor(width * 0.45f)) && name != v.name) {
            if (!scene::behaviorName(name)) tell("Letters, digits and _, and not a place's name");
            else if (std::ranges::any_of(m_file.values, [&](const auto& o) { return o.name == name; })) tell("There's one with that name");
            else { // what uses it follows
                const auto rename = [&](const auto& self, std::vector<Node>& nodes) -> void {
                    for (Node& n : nodes) {
                        const Kind& k = *scene::behaviorKind(n.kind);
                        for (usize a = 0; a < k.params.size(); ++a)
                            if (const auto p = k.params[a].kind; n.args[a] == v.name && (p == Param::Kind::Value || p == Param::Kind::Number || p == Param::Kind::Place || p == Param::Kind::Literal)) n.args[a] = name;
                        self(self, n.children);
                    }
                };
                rename(rename, m_file.nodes);
                v.name = name;
                m_change = "Rename Value";
            }
        }
        ui::debugRect(std::format("behavior.value-name.{}", i));
        ImGui::SameLine(0.0f, 4.0f);
        std::string text = scene::writeBehaviorValue(v.value);
        const std::string old = text;
        if (textField("##value", text, width - std::floor(width * 0.45f), "true, 3, a text, (1 2 3) or none") && text != old) {
            const auto read = scene::parseBehaviorValue(text);
            v.value = read ? *read : scene::BehaviorValue(text);
            m_change = "Change Value";
        }
        ui::debugRect(std::format("behavior.value.{}", i));
        ImGui::SameLine(0.0f, 4.0f);
        if (ui::iconButton("##remove", icons::kX, h, "Remove this value")) gone = i;
        ImGui::PopID();
    }
    if (gone) {
        m_file.values.erase(m_file.values.begin() + static_cast<std::ptrdiff_t>(*gone));
        save(ctx, "Remove Value");
    }
    if (ui::secondaryButton("##addValue", icons::kPlus, "Value", {ImGui::GetContentRegionAvail().x, h}, locked(ctx))) {
        std::string name = "value";
        for (int n = 2; std::ranges::any_of(m_file.values, [&](const auto& o) { return o.name == name; }); ++n) name = std::format("value{}", n);
        m_file.values.push_back({name, false, {}, {}});
        save(ctx, "Add Value");
    }
    ui::debugRect("behavior.add-value");
    ImGui::EndDisabled();
    ImGui::Dummy({0.0f, 6.0f});
    wrapped("Scripts read and set these with ai.get and ai.set, and the steps use them by name.", c.textMuted);
    ImGui::Dummy({0.0f, 6.0f});
    wrapped("Select a step to change it. Drag it to another place in the tree, what's under it goes along. Let go of a wire over nothing to add a step there.", c.textMuted);
}

void BehaviorPanel::drawText(EditorContext& ctx) {
    const ThemeMetrics& m = metrics();
    if (ui::secondaryButton("##openText", icons::kExternalLink, "Open in Code Editor", {176.0f, m.inputHeight}, !ctx.assetOps.openExternally)) ctx.assetOps.openExternally(m_path);
    ImGui::SameLine(0.0f, 6.0f);
    if (ui::secondaryButton("##copyText", icons::kCopy, "Copy", {76.0f, m.inputHeight})) ImGui::SetClipboardText(m_text.c_str());
    for (const std::string& e : m_errors) wrapped(e, colors().statusError);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, colors().bgInput.vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, m.radiusButton);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {10.0f, 8.0f});
    ImGui::BeginChild("##text", {0.0f, 0.0f}, ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_HorizontalScrollbar);
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
    ImGui::PushFont(fonts().mono, m.fontCaption);
    ImGui::TextUnformatted(m_text.c_str(), m_text.c_str() + m_text.size());
    ImGui::PopFont();
    ImGui::EndChild();
    ui::debugRect("behavior.text");
}

} // namespace ayana::editor
