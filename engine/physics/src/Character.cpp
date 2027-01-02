#include "ayana/physics/Character.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace ayana::physics {

using math::vec2;

namespace {

constexpr float kSkin = 0.01f;      // the gap kept to everything, so moving along a surface doesn't touch it
constexpr float kBack = 0.015f;     // from where a cast stops to that gap (a cast goes 0.005 into rounded shapes)
constexpr float kTooClose = 0.005f; // pushed out below this
constexpr float kStill = 1e-5f;
constexpr float kLedge = 0.2f;      // a corner holds it when the contact points at least this much up
constexpr int kSlides = 5;

bool finite(vec2 v) { return std::isfinite(v.x) && std::isfinite(v.y); }

class Mover {
public:
    Mover(World2D& world, const CharacterDef& def, CharacterState& state, float dt)
        : m_world(world), m_def(def), m_state(state), m_pos(state.position), m_dt(dt), m_filter(def.filter) {
        m_filter.oneWay = def.fallThrough ? OneWay::Skip : OneWay::FromAbove;
        m_minUp = std::cos(std::clamp(def.maxSlope, 0.0f, 89.0f) * std::numbers::pi_v<float> / 180.0f);
        m_gravity = world.gravity().y * def.gravityScale;
        float lowest = def.shape.points[0].y;
        for (int i = 1; i < def.shape.count; ++i) lowest = std::min(lowest, def.shape.points[static_cast<usize>(i)].y);
        m_feet = lowest - def.shape.radius;
    }

    void run() {
        const bool floating = m_gravity == 0.0f;
        vec2& v = m_state.velocity;
        const BodyId before = m_state.ground;
        bool grounded = !floating && m_state.onGround;
        m_state.onCeiling = false;
        m_state.onWall = 0;
        pushOut();
        if (grounded && v.y > 1e-3f) { // jumped: it keeps the speed of what it stood on
            grounded = false;
            if (m_world.isValid(before)) v = v + m_world.pointVelocity(before, feet());
        }
        vec2 motion;
        if (grounded) {
            v.y = 0.0f;
            motion = along(m_state.groundNormal) * (v.x * m_dt);
        } else {
            v.y += m_gravity * m_dt;
            motion = v * m_dt;
        }
        m_grounded = grounded;
        slide(motion, floating);

        m_state.onGround = false;
        m_state.ground = {};
        if (!floating && v.y <= 1e-3f) findGround(std::abs(motion.x));
        if (m_state.onGround) {
            v.y = 0.0f;
            ride();
        } else if (grounded && m_world.isValid(before)) { // walked off
            v = v + m_world.pointVelocity(before, feet());
        }
        m_state.position = m_pos;
    }

private:
    static vec2 along(vec2 up) { return {up.y, -up.x}; } // to the right
    vec2 feet() const { return {m_pos.x, m_pos.y + m_feet}; }

    // What stops it on the way along `move`, and how much of it it gets, keeping the gap.
    struct Stop {
        RayHit hit;
        float reached = 0.0f;
    };
    std::optional<Stop> cast(vec2 from, vec2 move) const { return cast(from, move, m_filter); }
    std::optional<Stop> cast(vec2 from, vec2 move, const QueryFilter& filter) const {
        constexpr float kAhead = 0.05f; // looks further than it goes: the gap has to be there at the end too
        const float len = length(move);
        if (len < kStill) return std::nullopt;
        const float ahead = len + kAhead;
        const auto hit = m_world.castShape(from, move * (ahead / len), m_def.shape, filter);
        if (!hit) return std::nullopt;
        const float into = std::max(0.05f, -dot(move, hit->normal) / len);
        const float reached = hit->fraction * ahead - kBack / into;
        if (reached >= len) return std::nullopt;
        return Stop{*hit, std::max(0.0f, reached / len)};
    }

    // Out of what moved into it, or what it was put in.
    void pushOut() {
        for (int i = 0; i < 4; ++i) {
            const Separation* worst = nullptr;
            const std::vector<Separation> all = m_world.separations(m_pos, m_def.shape, kTooClose, m_filter);
            for (const Separation& s : all) {
                if (m_world.type(s.body) == BodyType::Dynamic) continue; // those are pushed out of its way instead
                if (!worst || s.distance < worst->distance) worst = &s;
            }
            if (!worst) return;
            m_pos = m_pos + worst->normal * (kSkin - worst->distance);
        }
    }

    // The slope of the surface beside a contact: a rounded shape on a corner is pushed at an angle that isn't the
    // ground's.
    std::optional<vec2> surfaceAt(const RayHit& hit) const {
        constexpr float kBeside = 0.02f, kAbove = 0.05f;
        std::optional<vec2> best;
        QueryFilter filter = m_filter;
        filter.oneWay = OneWay::Solid; // the shape cast has decided already
        for (const float side : {-kBeside, kBeside}) {
            const vec2 from{hit.point.x + side, hit.point.y + kAbove};
            const auto ray = m_world.raycast(from, {from.x, hit.point.y - kAbove}, filter);
            if (ray && ray->body == hit.body && (!best || ray->normal.y > best->y)) best = ray->normal;
        }
        return best;
    }
    // The ground's normal when the contact can be stood on.
    std::optional<vec2> standable(const RayHit& hit) const {
        if (hit.normal.y >= m_minUp) return hit.normal;
        if (hit.normal.y < kLedge) return std::nullopt;
        const auto surface = surfaceAt(hit);
        return surface && surface->y >= m_minUp ? surface : std::nullopt;
    }

    void push(const RayHit& hit, vec2 velocity) {
        if (m_def.pushForce <= 0.0f || m_world.type(hit.body) != BodyType::Dynamic) return;
        const vec2 into = hit.normal * -1.0f;
        const float faster = dot(velocity - m_world.pointVelocity(hit.body, hit.point), into);
        if (faster <= 0.0f) return;
        m_world.applyImpulse(hit.body, into * std::min(m_def.pushForce * m_dt, faster * m_world.mass(hit.body)));
    }

    void slide(vec2 left, bool floating) {
        vec2& v = m_state.velocity;
        vec2 planes[kSlides];
        int count = 0;
        for (int i = 0; i < kSlides && length(left) > kStill; ++i) {
            const auto stop = cast(m_pos, left);
            if (!stop) {
                m_pos = m_pos + left;
                return;
            }
            const RayHit& hit = stop->hit;
            m_pos = m_pos + left * stop->reached;
            left = left * (1.0f - stop->reached);
            push(hit, v);
            vec2 n = hit.normal;
            if (!floating) {
                if (n.y >= m_minUp || (!m_grounded && standable(hit))) {
                    // Ground. On it already: the same speed along the new slope. Landing: what's left along it.
                    if (m_grounded) left = along(n) * left.x;
                    else {
                        left = left - n * std::min(0.0f, dot(left, n));
                        v.y = std::min(v.y, 0.0f);
                        if (v.y <= 0.0f) {
                            v.y = 0.0f;
                            m_grounded = true;
                        }
                    }
                    continue;
                }
                if (n.y < -0.7f) m_state.onCeiling = true;
                else if (m_grounded && n.y > -0.1f && stepUp(left)) return;
                if (std::abs(n.x) > 0.7f) m_state.onWall = n.x > 0.0f ? -1 : 1;
                if (m_grounded && n.x != 0.0f) n = {n.x > 0.0f ? 1.0f : -1.0f, 0.0f}; // too steep: as a wall
            } else if (std::abs(n.x) > 0.7f) {
                m_state.onWall = n.x > 0.0f ? -1 : 1;
            }
            // In the air against a corner or a steep slope: the push into it ends there, as at a wall. Turned along the surface it would hold
            // up what should fall, as long as someone pushes.
            if (!floating && !m_grounded && n.y > 0.0f) {
                if (left.x * n.x < 0.0f) left.x = 0.0f;
                if (v.x * n.x < 0.0f) v.x = 0.0f;
            }
            const float rising = std::max(0.0f, left.y), risingSpeed = std::max(0.0f, v.y);
            left = left - n * std::min(0.0f, dot(left, n));
            v = v - n * std::min(0.0f, dot(v, n));
            if (!floating) { // running into a steep slope in the air doesn't lift it
                left.y = std::min(left.y, rising);
                v.y = std::min(v.y, risingSpeed);
            }
            planes[count++] = n;
            for (int k = 0; k + 1 < count; ++k)
                if (dot(left, planes[k]) < -kStill) return; // in a corner
        }
    }

    // Over a ledge: up, forward and down again, when that ends on ground.
    bool stepUp(vec2 left) {
        if (m_def.stepHeight <= 0.0f || std::abs(left.x) < kStill) return false;
        vec2 pos = m_pos;
        const vec2 up{0.0f, m_def.stepHeight + kSkin};
        const auto above = cast(pos, up);
        pos = pos + up * (above ? above->reached : 1.0f);
        // Far enough that a round shape rests on the ledge, however slowly it walks.
        const vec2 forward{std::copysign(std::max({std::abs(left.x), 0.02f, 0.05f * m_def.shape.radius}), left.x), 0.0f};
        if (const auto wall = cast(pos, forward)) {
            if (std::abs(forward.x * wall->reached) < 0.5f * kSkin) return false;
            pos = pos + forward * wall->reached;
        } else {
            pos = pos + forward;
        }
        const vec2 down{0.0f, m_pos.y - pos.y - kSkin};
        const auto ground = cast(pos, down);
        if (!ground || !standable(ground->hit)) return false;
        if (ground->hit.point.y - feet().y > m_def.stepHeight + 2.0f * kSkin) return false; // a round shape part of the way up
        pos = pos + down * ground->reached;
        if (pos.y < m_pos.y) return false; // not a ledge
        m_pos = pos;
        return true;
    }

    void findGround(float moved) {
        // Down a step, or down the steepest slope it can walk on.
        const float slope = moved * std::sqrt(1.0f - m_minUp * m_minUp) / std::max(m_minUp, 0.02f);
        const vec2 down{0.0f, -(m_grounded ? std::max(m_def.stepHeight, slope) : 0.0f) - 3.0f * kSkin};
        const auto stop = cast(m_pos, down);
        if (!stop) return;
        const RayHit& hit = stop->hit;
        const auto normal = standable(hit);
        if (!normal) return;
        m_pos = m_pos + down * stop->reached;
        m_state.onGround = true;
        m_state.groundNormal = *normal;
        m_state.ground = hit.body;
        m_contact = hit.point;
    }

    // With what it stands on, which moves during this step.
    void ride() {
        if (m_world.type(m_state.ground) == BodyType::Static) return;
        const vec2 carry = m_world.pointVelocity(m_state.ground, m_contact) * m_dt;
        QueryFilter others = m_filter;
        others.ignoreBody = m_state.ground;
        if (length(carry) < kStill) {
            m_pos = m_pos + carry;
            return;
        }
        const auto stop = cast(m_pos, carry, others);
        m_pos = m_pos + carry * (stop ? stop->reached : 1.0f);
    }

    World2D& m_world;
    const CharacterDef& m_def;
    CharacterState& m_state;
    vec2 m_pos;
    vec2 m_contact{};
    float m_dt;
    QueryFilter m_filter;
    float m_minUp = 0.0f, m_gravity = 0.0f, m_feet = 0.0f;
    bool m_grounded = false;
};

} // namespace

void moveCharacter(World2D& world, const CharacterDef& def, CharacterState& state, float dt) {
    if (!finite(state.position) || !std::isfinite(dt) || dt <= 0.0f || def.shape.count <= 0) return;
    if (!finite(state.velocity)) state.velocity = {};
    Mover(world, def, state, dt).run();
}

RoundShape roundBox(vec2 half, vec2 offset) {
    half = {std::max(0.01f, std::abs(half.x)), std::max(0.01f, std::abs(half.y))};
    const float r = 0.2f * std::min(half.x, half.y), x = half.x - r, y = half.y - r;
    return {{vec2{offset.x - x, offset.y - y}, vec2{offset.x + x, offset.y - y}, vec2{offset.x + x, offset.y + y},
             vec2{offset.x - x, offset.y + y}},
            4, r};
}

RoundShape roundCircle(float radius, vec2 offset) { return {{offset}, 1, std::max(0.01f, std::abs(radius))}; }

RoundShape roundCapsule(vec2 a, vec2 b, float radius) {
    if (length(a - b) < 0.01f) return roundCircle(radius, (a + b) * 0.5f);
    return {{a, b}, 2, std::max(0.01f, std::abs(radius))};
}

} // namespace ayana::physics
