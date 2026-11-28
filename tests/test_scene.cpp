#include <ayana/scene/Scene.h>
#include <doctest/doctest.h>

#include <string>
#include <vector>

using namespace ayana;
using namespace ayana::scene;

namespace {
std::vector<std::string> names(const Scene& s, EntityId parent) {
    std::vector<std::string> out;
    for (EntityId id : s.children(parent)) out.push_back(s.get(id)->name);
    return out;
}
} // namespace

TEST_CASE("destroy removes an entity and its descendants, other ids stay valid") {
    Scene s;
    const EntityId a = s.create("A");
    const EntityId b = s.create("B", a);
    s.create("C", b);
    const EntityId d = s.create("D");
    s.destroy(a);
    CHECK(s.size() == 1);
    CHECK(s.get(a) == nullptr);
    CHECK(s.get(b) == nullptr);
    REQUIRE(s.get(d) != nullptr);
    CHECK(s.get(d)->name == "D");
    // New ids are never reused.
    CHECK(s.create("E") > d);
}

TEST_CASE("setParent reorders siblings, keeps world transforms and rejects cycles") {
    Scene s;
    const EntityId a = s.create("A");
    const EntityId b = s.create("B");
    const EntityId c = s.create("C");
    CHECK(s.setParent(c, kNoEntity, a));
    CHECK(names(s, kNoEntity) == std::vector<std::string>{"C", "A", "B"});

    s.get(a)->transform.position = {10, 0, 0};
    s.get(a)->transform.scale = {2, 2, 2};
    s.get(a)->transform.rotation = math::quat::fromAxisAngle({0, 0, 1}, math::kHalfPi);
    s.get(b)->transform.position = {1, 2, 3};
    const math::mat4 before = s.worldMatrix(b);
    CHECK(s.setParent(b, a));
    CHECK(s.get(b)->parent == a);
    const math::mat4 after = s.worldMatrix(b);
    for (int col = 0; col < 4; ++col)
        CHECK(math::nearlyEqual(after.cols[col], before.cols[col], 1e-4f));

    CHECK_FALSE(s.setParent(a, b)); // b is a's child: a cycle
    CHECK_FALSE(s.setParent(a, a));
    CHECK(s.get(a)->parent == kNoEntity);
}

TEST_CASE("duplicate copies the subtree next to the original with a unique name") {
    Scene s;
    const EntityId a = s.create("Cube");
    s.create("Child", a);
    const EntityId z = s.create("Z");
    const EntityId copy = s.duplicate(a);
    REQUIRE(copy != kNoEntity);
    CHECK(names(s, kNoEntity) == std::vector<std::string>{"Cube", "Cube (1)", "Z"});
    CHECK(names(s, copy) == std::vector<std::string>{"Child"});
    CHECK(s.get(s.duplicate(copy))->name == "Cube (2)");
    CHECK(s.get(z)->name == "Z");
}

TEST_CASE("subtree + instantiate round trip (clipboard)") {
    Scene s;
    const EntityId a = s.create("A");
    const EntityId b = s.create("B", a);
    s.create("C", b);
    const std::vector<Entity> clip = s.subtree(a);
    CHECK(clip.size() == 3);
    s.destroy(a);
    const EntityId root = s.create("Root");
    const EntityId pasted = s.instantiate(clip, root);
    CHECK(s.get(pasted)->parent == root);
    CHECK(s.size() == 4);
    const std::vector<EntityId> kids = s.children(pasted);
    REQUIRE(kids.size() == 1);
    CHECK(names(s, kids[0]) == std::vector<std::string>{"C"});
}

TEST_CASE("a scene copy is an independent snapshot") {
    Scene s;
    const EntityId a = s.create("A");
    const Scene snapshot = s;
    s.get(a)->name = "Changed";
    s.create("B");
    CHECK(snapshot.size() == 1);
    CHECK(snapshot.get(a)->name == "A");
}
