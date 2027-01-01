#include "TimelinePreview.h"

#include "EditorContext.h"

#include <ayana/core/Files.h>
#include <ayana/reflect/Registry.h>

#include <algorithm>
#include <cstring>

namespace ayana::editor {

using Kind = scene::Timeline::Track::Kind;

void TimelinePreview::prepare(EditorContext& ctx) {
    m_animators2D.setTextures(ctx.textures);
    if (m_assets == ctx.assets) return;
    m_assets = ctx.assets;
    m_timelines.setQuiet(true); // the panel says what's missing
    m_animators3D.setAssets(m_assets);
    m_animators2D.setLoader([this](const std::string& path) -> std::optional<std::string> {
        return m_assets && m_assets->isOpen() ? readTextFile(m_assets->absolutePath(path)) : std::nullopt;
    });
}

void TimelinePreview::invalidate(const std::string& path) {
    m_animators3D.invalidate(path);
    m_animators2D.invalidate(path);
}

std::vector<std::string> TimelinePreview::clips(EditorContext& ctx, scene::EntityId e) {
    prepare(ctx);
    std::vector<std::string> out;
    if (!ctx.scene || !ctx.scene->exists(e)) return out;
    const scene::MeshRenderer* mesh = ctx.scene->get<scene::MeshRenderer>(e);
    if (ctx.scene->has<scene::Animator3D>(e) && mesh) {
        if (const scene::Rig* rig = m_animators3D.rig(mesh->model))
            for (const auto& c : rig->clips) out.push_back(c.name);
    } else if (const scene::Animator2D* a = ctx.scene->get<scene::Animator2D>(e)) {
        if (const auto* animator = m_animators2D.animator(a->animator))
            for (const auto& s : animator->states) out.push_back(s.name);
    }
    return out;
}

void TimelinePreview::begin(EditorContext& ctx, scene::Scene& scene) {
    const EditorContext::TimelineShown& shown = ctx.timeline;
    m_on = shown.timeline && !ctx.playing && ImGui::GetFrameCount() - shown.frame <= 1;
    if (!m_on) return;
    prepare(ctx);
    if (m_shown != shown.path) {
        m_shown = shown.path;
        m_timelines.forgetObjects();
    }
    const auto keep = [&](scene::EntityId e) {
        if (std::ranges::find(m_objects, e, &Kept::entity) != m_objects.end()) return;
        Kept k{.entity = e, .active = scene.info(e).active, .transform = scene.transform(e)};
        if (const auto* a = scene.get<scene::Animator3D>(e)) k.animator3D = *a;
        if (const auto* a = scene.get<scene::Animator2D>(e)) k.animator2D = *a;
        if (const auto* s = scene.get<scene::SpriteRenderer>(e)) k.sprite = *s;
        if (const auto* s = scene.get<scene::SpriteSkin>(e)) k.skin = *s;
        m_objects.push_back(std::move(k));
    };
    std::vector<scene::EntityId> animated;
    for (const auto& track : shown.timeline->tracks) {
        if (track.kind != Kind::Field && track.kind != Kind::Active && track.kind != Kind::Clip) continue;
        const scene::EntityId e = m_timelines.object(scene, shown.owner, track.object);
        if (!scene.exists(e)) continue;
        std::string ignored;
        const auto field = track.kind == Kind::Field ? scene::timelineField(scene, e, track.field, ignored) : std::nullopt;
        if (field && field->field) {
            KeptField k{.entity = e, .field = *field, .value = {}};
            reflect::copyValue(*field->field->type, k.value.data(), field->field->get(field->type->component->get(scene.world(), e)));
            m_fields.push_back(k);
        } else {
            keep(e);
        }
        if (track.kind == Kind::Clip && std::ranges::find(animated, e) == animated.end()) animated.push_back(e);
    }
    if (!animated.empty()) scene.world().view<scene::JointFollower>().each([&](scene::EntityId e, scene::JointFollower&) { keep(e); });
    if (!animated.empty()) m_animators3D.stickDecals(scene, false);
    m_timelines.show(scene, shown.owner, *shown.timeline, shown.seconds);
    for (const scene::EntityId e : animated) {
        m_animators3D.show(scene, e);
        m_animators2D.show(scene, e);
    }
    if (!animated.empty()) m_animators3D.followJoints(scene);
}

void TimelinePreview::end(scene::Scene& scene) {
    if (!m_on) return;
    m_on = false;
    scene.cameraEffects().shot = {};
    for (const KeptField& k : m_fields) reflect::copyValue(*k.field.field->type, k.field.field->get(k.field.type->component->get(scene.world(), k.entity)), k.value.data());
    for (Kept& k : m_objects) {
        scene.info(k.entity).active = k.active;
        scene.transform(k.entity) = k.transform;
        if (k.animator3D) *scene.get<scene::Animator3D>(k.entity) = std::move(*k.animator3D);
        if (k.animator2D) *scene.get<scene::Animator2D>(k.entity) = std::move(*k.animator2D);
        if (k.sprite) *scene.get<scene::SpriteRenderer>(k.entity) = std::move(*k.sprite);
        if (k.skin) *scene.get<scene::SpriteSkin>(k.entity) = std::move(*k.skin);
    }
    m_fields.clear();
    m_objects.clear();
}

} // namespace ayana::editor
