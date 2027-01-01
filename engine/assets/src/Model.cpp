#include "ayana/assets/Model.h"

#include "ayana/core/Files.h"
#include <cstdlib>
#include <cgltf.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <memory>
#include <map>
#include <set>
#include <tuple>
#include <utility>

namespace ayana::assets {

using math::mat4;
using math::vec2;
using math::vec3;
using math::vec4;

usize ModelData::triangleCount() const {
    usize n = 0;
    for (const ModelMesh& m : meshes) n += m.indices.size() / 3;
    return n;
}

namespace {

const char* resultText(cgltf_result r) {
    switch (r) {
    case cgltf_result_data_too_short: return "file is truncated";
    case cgltf_result_unknown_format: return "not a glTF file";
    case cgltf_result_invalid_json: return "invalid JSON";
    case cgltf_result_invalid_gltf: return "invalid glTF";
    case cgltf_result_invalid_options: return "invalid options";
    case cgltf_result_file_not_found: return "file not found";
    case cgltf_result_io_error: return "read error";
    case cgltf_result_out_of_memory: return "out of memory";
    case cgltf_result_legacy_gltf: return "glTF 1.0 is not supported";
    default: return "error";
    }
}

struct DataDeleter {
    void operator()(cgltf_data* d) const { cgltf_free(d); }
};

const cgltf_accessor* findAttribute(const cgltf_primitive& p, cgltf_attribute_type type, int index = 0) {
    for (cgltf_size i = 0; i < p.attributes_count; ++i)
        if (p.attributes[i].type == type && p.attributes[i].index == index) return p.attributes[i].data;
    return nullptr;
}

mat4 toMat4(const float m[16]) {
    mat4 r;
    for (int c = 0; c < 4; ++c) r.cols[c] = vec4(m[c * 4 + 0], m[c * 4 + 1], m[c * 4 + 2], m[c * 4 + 3]);
    return r;
}

// Area-weighted smooth normals for meshes that don't provide them.
void computeNormals(std::vector<ModelVertex>& v, const std::vector<u32>& idx, usize firstVertex, usize firstIndex) {
    for (usize i = firstVertex; i < v.size(); ++i) v[i].normal = {};
    for (usize i = firstIndex; i + 2 < idx.size(); i += 3) {
        ModelVertex& a = v[idx[i]];
        ModelVertex& b = v[idx[i + 1]];
        ModelVertex& c = v[idx[i + 2]];
        const vec3 n = math::cross(b.position - a.position, c.position - a.position);
        a.normal += n;
        b.normal += n;
        c.normal += n;
    }
    for (usize i = firstVertex; i < v.size(); ++i)
        v[i].normal = math::length(v[i].normal) > 1e-12f ? math::normalize(v[i].normal) : vec3{0, 1, 0};
}

constexpr std::array<u16, 4> kWhite{65535, 65535, 65535, 65535};

class Importer {
public:
    Importer(const cgltf_data& data, ModelForm form, const ModelPick& pick) : m_data(data), m_pick(pick), m_parts(form != ModelForm::Whole), m_animated(form == ModelForm::Animated) {}

    ModelData run() {
        // Materials (index = position in the file; one extra default at the end when needed).
        for (cgltf_size i = 0; i < m_data.materials_count; ++i) m_out.materials.push_back(convert(m_data.materials[i]));
        const cgltf_scene* scene = m_data.scene ? m_data.scene : (m_data.scenes_count ? &m_data.scenes[0] : nullptr);
        if (scene) {
            for (cgltf_size i = 0; i < scene->nodes_count; ++i) visit(*scene->nodes[i], -1);
        } else {
            for (cgltf_size i = 0; i < m_data.nodes_count; ++i)
                if (!m_data.nodes[i].parent) visit(m_data.nodes[i], -1);
        }
        // Meshes in material order; bounds.
        vec3 lo{FLT_MAX, FLT_MAX, FLT_MAX}, hi{-FLT_MAX, -FLT_MAX, -FLT_MAX};
        for (auto& [key, mesh] : m_meshes) { // sorted by node, material, then skin
            if (mesh.indices.empty()) continue;
            if (!m_hasTangents.contains(key)) mesh.tangents.clear();
            if (mesh.skinIndex < 0 && !m_animated) mesh.skin.clear();
            for (const ModelVertex& v : mesh.vertices) {
                lo = math::min(lo, v.position);
                hi = math::max(hi, v.position);
            }
            m_out.meshes.push_back(std::move(mesh));
        }
        if (!m_out.meshes.empty()) {
            m_out.boundsMin = lo;
            m_out.boundsMax = hi;
        }
        if (m_animated) animate();
        return std::move(m_out);
    }

private:
    std::string imageOf(const cgltf_texture_view& view) const {
        const cgltf_texture* t = view.texture;
        // Formats we can't decode are named too, so that loading the image says what's wrong.
        const cgltf_image* image = !t ? nullptr : t->image ? t->image : t->webp_image ? t->webp_image : t->basisu_image;
        if (!image) return {};
        if (!image->uri || std::strncmp(image->uri, "data:", 5) == 0) return "#" + std::to_string(image - m_data.images);
        std::string name = image->uri; // "my%20bark.png"
        name.resize(cgltf_decode_uri(name.data()));
        return name;
    }

    ModelMaterial convert(const cgltf_material& m) const {
        ModelMaterial out;
        if (m.name) out.name = m.name;
        if (m.has_pbr_metallic_roughness) {
            const cgltf_pbr_metallic_roughness& pbr = m.pbr_metallic_roughness;
            out.baseColor = {pbr.base_color_factor[0], pbr.base_color_factor[1], pbr.base_color_factor[2],
                             pbr.base_color_factor[3]};
            out.metallic = pbr.metallic_factor;
            out.roughness = pbr.roughness_factor;
            out.baseColorTexture = imageOf(pbr.base_color_texture);
            out.metallicRoughnessTexture = imageOf(pbr.metallic_roughness_texture);
            if (pbr.base_color_texture.has_transform)
                out.tiling = {pbr.base_color_texture.transform.scale[0], pbr.base_color_texture.transform.scale[1]};
        }
        out.normalTexture = imageOf(m.normal_texture);
        if (m.normal_texture.texture) out.normalStrength = m.normal_texture.scale;
        out.occlusionTexture = imageOf(m.occlusion_texture);
        if (m.occlusion_texture.texture) out.occlusionStrength = std::clamp(m.occlusion_texture.scale, 0.0f, 1.0f);
        out.emissiveTexture = imageOf(m.emissive_texture);
        const float strength = m.has_emissive_strength ? m.emissive_strength.emissive_strength : 1.0f;
        out.emissive = vec3{m.emissive_factor[0], m.emissive_factor[1], m.emissive_factor[2]} * strength;
        out.alpha = m.alpha_mode == cgltf_alpha_mode_mask    ? ModelMaterial::Alpha::Mask
                    : m.alpha_mode == cgltf_alpha_mode_blend ? ModelMaterial::Alpha::Blend
                                                             : ModelMaterial::Alpha::Opaque;
        if (out.alpha == ModelMaterial::Alpha::Mask) out.cutoff = m.alpha_cutoff;
        out.doubleSided = m.double_sided;
        const auto part = [](float v) { return std::clamp(v, 0.0f, 1.0f); };
        if (m.has_clearcoat) {
            out.clearCoat = part(m.clearcoat.clearcoat_factor);
            out.coatRoughness = part(m.clearcoat.clearcoat_roughness_factor);
        }
        if (m.has_sheen) {
            const float* c = m.sheen.sheen_color_factor;
            out.sheen = {part(c[0]), part(c[1]), part(c[2])};
            out.sheenRoughness = part(m.sheen.sheen_roughness_factor);
        }
        if (m.has_diffuse_transmission) {
            const cgltf_diffuse_transmission& t = m.diffuse_transmission;
            out.lightThrough = part(t.diffuse_transmission_factor);
            const float* c = t.diffuse_transmission_color_factor;
            // glTF has it apart from the base color, here it's a tint of that. With a texture of its own, which is a leaf's color again, it's one already.
            const auto tint = [&](float color, float base) { return part(t.diffuse_transmission_color_texture.texture ? color : color / std::max(base, 0.01f)); };
            out.throughColor = {tint(c[0], out.baseColor.x), tint(c[1], out.baseColor.y), tint(c[2], out.baseColor.z)};
        }
        return out;
    }

    u32 defaultMaterial() {
        if (!m_default) {
            ModelMaterial d;
            d.name = "Default";
            m_out.materials.push_back(d);
            m_default = static_cast<u32>(m_out.materials.size() - 1);
        }
        return *m_default;
    }

    i32 addNode(const cgltf_node& node, i32 parent) {
        float local[16];
        cgltf_node_transform_local(&node, local);
        const mat4 m = toMat4(local);
        ModelNode out{.name = node.name && *node.name ? node.name : "Part " + std::to_string(m_out.nodes.size() + 1), .parent = parent};
        if (const std::string base = out.name; !m_names.insert(out.name).second)
            for (int i = 1; !m_names.insert(out.name = base + " (" + std::to_string(i) + ")").second;) ++i;
        out.position = m.cols[3].xyz();
        m_nodeAt[&node] = static_cast<i32>(m_out.nodes.size());
        if (!node.has_matrix) { // as it's written, so an animation's keys replace the same numbers
            if (node.has_scale) out.scale = {node.scale[0], node.scale[1], node.scale[2]};
            if (node.has_rotation) out.rotation = math::normalize(math::quat{node.rotation[0], node.rotation[1], node.rotation[2], node.rotation[3]});
            m_out.nodes.push_back(std::move(out));
            return static_cast<i32>(m_out.nodes.size()) - 1;
        }
        const vec3 x = m.cols[0].xyz(), y = m.cols[1].xyz(), z = m.cols[2].xyz();
        out.scale = {math::length(x), math::length(y), math::length(z)};
        if (math::dot(math::cross(x, y), z) < 0.0f) out.scale.x = -out.scale.x; // a mirror: a rotation can't be one
        if (out.scale.x != 0.0f && out.scale.y > 0.0f && out.scale.z > 0.0f)
            out.rotation = math::quat::fromBasis(x / out.scale.x, y / out.scale.y, z / out.scale.z);
        m_out.nodes.push_back(std::move(out));
        return static_cast<i32>(m_out.nodes.size()) - 1;
    }

    // Where a skin's joints start in ModelData::joints.
    u32 jointsOf(i32 skin) {
        const auto [it, isNew] = m_skinAt.try_emplace(skin, static_cast<u32>(m_out.joints.size()));
        if (!isNew) return it->second;
        const cgltf_skin& s = m_data.skins[skin];
        for (cgltf_size i = 0; i < s.joints_count; ++i) {
            ModelJoint joint;
            if (float f[16]; s.inverse_bind_matrices && cgltf_accessor_read_float(s.inverse_bind_matrices, i, f, 16)) joint.toJoint = toMat4(f);
            m_out.joints.push_back(joint);
            m_jointNodes.push_back(s.joints[i]);
        }
        return it->second;
    }

    // The joints' nodes and boxes, and the clips.
    void animate() {
        for (usize i = 0; i < m_out.joints.size(); ++i) {
            ModelJoint& j = m_out.joints[i];
            if (const auto at = m_nodeAt.find(m_jointNodes[i]); at != m_nodeAt.end()) j.node = static_cast<u32>(at->second);
            j.boxMin = {FLT_MAX, FLT_MAX, FLT_MAX};
            j.boxMax = {-FLT_MAX, -FLT_MAX, -FLT_MAX};
        }
        for (ModelMesh& mesh : m_out.meshes) {
            // How far its shapes can take each vertex, all of them together.
            std::vector<std::pair<vec3, vec3>> reach(mesh.changes.empty() ? 0 : mesh.vertices.size());
            for (const ShapeChange& change : mesh.changes)
                for (const ShapeChange::Moved& moved : change.moved) {
                    reach[moved.vertex].first += math::min(moved.position, vec3{});
                    reach[moved.vertex].second += math::max(moved.position, vec3{});
                }
            for (usize i = 0; i < mesh.vertices.size(); ++i)
                for (usize k = 0; k < 4; ++k) {
                    SkinVertex& s = mesh.skin[i];
                    if (s.joints[k] >= m_out.joints.size()) s.joints[k] = 0; // a damaged file
                    if (s.weights[k] == 0) continue;
                    ModelJoint& j = m_out.joints[s.joints[k]];
                    const auto [low, high] = reach.empty() ? std::pair<vec3, vec3>{} : reach[i];
                    const vec3 p = math::transformPoint(j.toJoint, mesh.vertices[i].position + (low + high) * 0.5f), half = (high - low) * 0.5f;
                    vec3 around;
                    for (usize c = 0; c < 3; ++c) {
                        const vec3 axis = j.toJoint.cols[c].xyz() * half[static_cast<int>(c)];
                        around += vec3{std::abs(axis.x), std::abs(axis.y), std::abs(axis.z)};
                    }
                    j.boxMin = math::min(j.boxMin, p - around);
                    j.boxMax = math::max(j.boxMax, p + around);
                }
        }
        for (cgltf_size i = 0; i < m_data.animations_count; ++i) {
            const cgltf_animation& a = m_data.animations[i];
            ModelClip clip{.name = a.name && *a.name ? a.name : "Clip " + std::to_string(i + 1)};
            for (const std::string base = clip.name; std::ranges::any_of(m_out.clips, [&](const ModelClip& c) { return c.name == clip.name; });) clip.name = base + " (" + std::to_string(i + 1) + ")";
            for (cgltf_size c = 0; c < a.channels_count; ++c) {
                const cgltf_animation_channel& from = a.channels[c];
                if (from.target_path == cgltf_animation_path_type_weights) addShapeKeys(from, clip);
                const auto node = m_nodeAt.find(from.target_node);
                if (node == m_nodeAt.end() || !from.sampler || !from.sampler->input || !from.sampler->output || from.target_path == cgltf_animation_path_type_weights || from.target_path == cgltf_animation_path_type_invalid) continue;
                ModelClip::Channel out{.node = static_cast<u32>(node->second)};
                using Path = ModelClip::Path;
                using Between = ModelClip::Between;
                out.path = from.target_path == cgltf_animation_path_type_rotation ? Path::Rotation : from.target_path == cgltf_animation_path_type_scale ? Path::Scale : Path::Position;
                out.between = from.sampler->interpolation == cgltf_interpolation_type_step ? Between::Step : from.sampler->interpolation == cgltf_interpolation_type_cubic_spline ? Between::Cubic : Between::Linear;
                const cgltf_size keys = from.sampler->input->count, each = out.between == Between::Cubic ? 3 : 1;
                if (keys == 0 || from.sampler->output->count < keys * each) continue;
                for (cgltf_size k = 0; k < keys; ++k) {
                    float t = 0.0f;
                    cgltf_accessor_read_float(from.sampler->input, k, &t, 1);
                    if (!std::isfinite(t)) t = 0.0f;
                    out.times.push_back(out.times.empty() ? std::max(t, 0.0f) : std::max(t, out.times.back()));
                    for (cgltf_size e = 0; e < each; ++e) {
                        float v[4] = {0, 0, 0, 0};
                        cgltf_accessor_read_float(from.sampler->output, k * each + e, v, out.path == Path::Rotation ? 4 : 3);
                        out.values.push_back({v[0], v[1], v[2], v[3]});
                    }
                }
                clip.seconds = std::max(clip.seconds, out.times.back());
                clip.channels.push_back(std::move(out));
            }
            m_out.clips.push_back(std::move(clip));
        }
    }

    // Which of ModelData::shapes the n-th morph target of a node's mesh is.
    u32 shapeOf(const cgltf_node& node, cgltf_size n) {
        const cgltf_mesh& mesh = *node.mesh;
        std::string name = n < mesh.target_names_count && mesh.target_names[n] ? mesh.target_names[n] : "";
        if (name.empty()) {
            if (!m_nameless) m_nameless = &mesh;
            name = "Shape " + std::to_string(n + 1);
            if (m_nameless != &mesh) name = (mesh.name && *mesh.name ? std::string(mesh.name) : "Mesh " + std::to_string(&mesh - m_data.meshes + 1)) + " " + name; // another mesh's are others
        }
        const auto it = std::ranges::find(m_out.shapes, name, &ModelShape::name);
        if (it != m_out.shapes.end()) return static_cast<u32>(it - m_out.shapes.begin());
        float rest = n < node.weights_count ? node.weights[n] : n < mesh.weights_count ? mesh.weights[n] : 0.0f;
        if (!std::isfinite(rest)) rest = 0.0f;
        m_out.shapes.push_back({std::move(name), rest});
        return static_cast<u32>(m_out.shapes.size() - 1);
    }

    // A clip's channel for a mesh's morph targets holds them all, one after another: here each has its own.
    void addShapeKeys(const cgltf_animation_channel& from, ModelClip& clip) {
        using Between = ModelClip::Between;
        if (!from.target_node || !from.target_node->mesh || !m_nodeAt.contains(from.target_node) || !from.sampler || !from.sampler->input || !from.sampler->output) return;
        const cgltf_mesh& mesh = *from.target_node->mesh;
        const cgltf_size targets = mesh.primitives_count ? mesh.primitives[0].targets_count : 0, keys = from.sampler->input->count;
        const Between between = from.sampler->interpolation == cgltf_interpolation_type_step ? Between::Step : from.sampler->interpolation == cgltf_interpolation_type_cubic_spline ? Between::Cubic : Between::Linear;
        const cgltf_size each = between == Between::Cubic ? 3 : 1;
        if (targets == 0 || keys == 0 || from.sampler->output->count / targets / each < keys) return;
        for (cgltf_size n = 0; n < targets; ++n) {
            ModelClip::Channel out{.node = shapeOf(*from.target_node, n), .path = ModelClip::Path::Position, .between = between, .times = {}, .values = {}};
            if (std::ranges::any_of(clip.shapes, [&](const ModelClip::Channel& c) { return c.node == out.node; })) continue; // another mesh's by the same name had it
            for (cgltf_size k = 0; k < keys; ++k) {
                float t = 0.0f;
                cgltf_accessor_read_float(from.sampler->input, k, &t, 1);
                if (!std::isfinite(t)) t = 0.0f;
                out.times.push_back(out.times.empty() ? std::max(t, 0.0f) : std::max(t, out.times.back()));
                for (cgltf_size e = 0; e < each; ++e) {
                    float v = 0.0f;
                    cgltf_accessor_read_float(from.sampler->output, (k * each + e) * targets + n, &v, 1);
                    out.values.push_back({std::isfinite(v) ? v : 0.0f, 0, 0, 0});
                }
            }
            clip.seconds = std::max(clip.seconds, out.times.back());
            clip.shapes.push_back(std::move(out));
        }
    }

    // The vertices that a primitive's morph targets move. Its own start at `base`, its indices at `firstIndex`.
    void addShapes(ModelMesh& mesh, const cgltf_primitive& p, const mat4& world, const mat4& normalMatrix, usize base, usize firstIndex, const cgltf_node& of) {
        const usize count = mesh.vertices.size() - base;
        const mat4 toFile = math::inverse(normalMatrix);
        for (cgltf_size n = 0; n < p.targets_count; ++n) {
            const auto read = [&](cgltf_attribute_type type) { // whole: many keep only the vertices that differ (sparse)
                std::vector<float> out;
                for (cgltf_size a = 0; a < p.targets[n].attributes_count; ++a)
                    if (const cgltf_attribute& at = p.targets[n].attributes[a]; at.type == type && at.data && at.data->type == cgltf_type_vec3 && at.data->count >= count) {
                        out.resize(at.data->count * 3);
                        if (cgltf_accessor_unpack_floats(at.data, out.data(), out.size()) != out.size()) out.clear();
                    }
                return out;
            };
            const std::vector<float> places = read(cgltf_attribute_type_position), normals = read(cgltf_attribute_type_normal);
            const u32 shape = shapeOf(of, n);
            if (places.empty() && normals.empty()) continue;
            const auto at = [](const std::vector<float>& from, usize i) { return from.empty() ? vec3{} : vec3{from[i * 3], from[i * 3 + 1], from[i * 3 + 2]}; };
            std::vector<ModelVertex> there;
            if (!findAttribute(p, cgltf_attribute_type_normal)) { // no normals in the file: worked out for this shape too
                there = mesh.vertices;
                for (usize i = 0; i < count; ++i) there[base + i].position += math::transformDir(world, at(places, i));
                computeNormals(there, mesh.indices, base, firstIndex);
            }
            auto change = std::ranges::find(mesh.changes, shape, &ShapeChange::shape);
            if (change == mesh.changes.end()) change = mesh.changes.insert(mesh.changes.end(), ShapeChange{.shape = shape, .moved = {}});
            for (usize i = 0; i < count; ++i) {
                ShapeChange::Moved moved{.vertex = static_cast<u32>(base + i), .position = math::transformDir(world, at(places, i)), .normal = {}};
                const vec3 normal = mesh.vertices[base + i].normal;
                if (!there.empty()) {
                    moved.normal = there[base + i].normal - normal;
                } else if (!normals.empty()) {
                    const vec3 turned = math::transformDir(toFile, normal); // as the file has it, but for its length
                    const float length = math::length(turned);
                    const vec3 to = math::transformDir(normalMatrix, (length > 1e-12f ? turned / length : vec3{0, 1, 0}) + at(normals, i));
                    if (math::length(to) > 1e-12f) moved.normal = math::normalize(to) - normal;
                }
                const auto finite = [](vec3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); };
                if (!finite(moved.position) || !finite(moved.normal)) continue; // a damaged file
                if (math::dot(moved.position, moved.position) > 1e-16f || math::dot(moved.normal, moved.normal) > 1e-8f) change->moved.push_back(moved);
            }
            if (change->moved.empty()) mesh.changes.erase(change);
        }
    }

    bool wanted(i32 node) const {
        if (node < 0 || m_pick.names.empty()) return true;
        return (std::ranges::find(m_pick.names, m_out.nodes[static_cast<usize>(node)].name) != m_pick.names.end()) != m_pick.without;
    }

    void visit(const cgltf_node& node, i32 parent) {
        const i32 index = m_parts ? addNode(node, parent) : -1;
        if (node.mesh) {
            mat4 m = mat4::identity();
            if (!m_parts) {
                float world[16];
                cgltf_node_transform_world(&node, world);
                m = toMat4(world);
            }
            const i32 skin = node.skin ? static_cast<i32>(node.skin - m_data.skins) : -1;
            for (cgltf_size i = 0; i < node.mesh->primitives_count; ++i) addPrimitive(node.mesh->primitives[i], m, skin, index, &node);
        }
        for (cgltf_size i = 0; i < node.children_count; ++i) visit(*node.children[i], index);
    }

    // Four joints a vertex: glTF's first set, which holds the strongest ones.
    static SkinVertex skinOf(const cgltf_accessor& joints, const cgltf_accessor& weights, cgltf_size i) {
        SkinVertex out;
        cgltf_uint j[4] = {};
        float w[4] = {};
        cgltf_accessor_read_uint(&joints, i, j, 4);
        cgltf_accessor_read_float(&weights, i, w, 4);
        float total = 0.0f;
        for (float& x : w) total += (x = x > 0.0f ? x : 0.0f);
        if (!(total > 0.0f)) w[0] = total = 1.0f;
        usize strongest = 0;
        u32 left = 65535;
        for (usize k = 0; k < 4; ++k) {
            out.joints[k] = static_cast<u16>(j[k]);
            out.weights[k] = static_cast<u16>(w[k] / total * 65535.0f);
            left -= out.weights[k];
            if (w[k] > w[strongest]) strongest = k;
        }
        out.weights[strongest] = static_cast<u16>(out.weights[strongest] + left); // what rounding lost
        return out;
    }

    void addPrimitive(const cgltf_primitive& p, const mat4& world, i32 skin, i32 node, const cgltf_node* of) {
        if (p.type != cgltf_primitive_type_triangles) return; // points / lines / strips are skipped
        const cgltf_accessor* pos = findAttribute(p, cgltf_attribute_type_position);
        if (!pos || pos->count == 0) return;
        const cgltf_accessor* nrm = findAttribute(p, cgltf_attribute_type_normal);
        const cgltf_accessor* uv = findAttribute(p, cgltf_attribute_type_texcoord);
        const u32 material = p.material ? static_cast<u32>(p.material - m_data.materials) : defaultMaterial();
        const cgltf_accessor* joints = findAttribute(p, cgltf_attribute_type_joints);
        const cgltf_accessor* weights = findAttribute(p, cgltf_attribute_type_weights);
        if (!joints || !weights || joints->count < pos->count || weights->count < pos->count) skin = -1;
        const cgltf_accessor* color = findAttribute(p, cgltf_attribute_type_color);
        if (color && color->count < pos->count) color = nullptr;
        // Tangents belong to the file's normals and UVs: without those they mean nothing.
        const cgltf_accessor* tan = nrm && uv ? findAttribute(p, cgltf_attribute_type_tangent) : nullptr;
        SkinVertex rigid; // Animated: a mesh without a skin follows its node
        u32 firstJoint = 0;
        if (m_animated) {
            if (skin >= 0) {
                firstJoint = jointsOf(skin);
            } else {
                const auto [it, isNew] = m_rigidAt.try_emplace(of, static_cast<u32>(m_out.joints.size()));
                if (isNew) {
                    m_out.joints.emplace_back();
                    m_jointNodes.push_back(of);
                }
                rigid = {{static_cast<u16>(it->second), 0, 0, 0}, {65535, 0, 0, 0}};
            }
            if (!wanted(node)) return; // (its joints are there all the same)
            node = -1; // one mesh for each material
        } else if (!wanted(node)) {
            return;
        }
        const Key key{node, material, m_animated ? -1 : skin};
        ModelMesh& mesh = m_meshes[key];
        mesh.material = material;
        mesh.skinIndex = m_animated ? -1 : skin;
        mesh.node = node;

        const mat4 normalMatrix = math::transpose(math::inverse(world));
        const bool flip = math::dot(math::cross(world.cols[0].xyz(), world.cols[1].xyz()), world.cols[2].xyz()) < 0.0f;
        const usize base = mesh.vertices.size();
        const usize firstIndex = mesh.indices.size();
        for (cgltf_size i = 0; i < pos->count; ++i) {
            ModelVertex v{};
            float f[4] = {};
            cgltf_accessor_read_float(pos, i, f, 3);
            v.position = math::transformPoint(world, {f[0], f[1], f[2]});
            if (nrm) {
                cgltf_accessor_read_float(nrm, i, f, 3);
                const vec3 n = math::transformDir(normalMatrix, {f[0], f[1], f[2]});
                v.normal = math::length(n) > 1e-12f ? math::normalize(n) : vec3{0, 1, 0};
            }
            if (uv) {
                cgltf_accessor_read_float(uv, i, f, 2);
                v.uv = {f[0], f[1]};
            }
            mesh.vertices.push_back(v);
            if (skin >= 0) {
                mesh.skin.push_back(skinOf(*joints, *weights, i));
                for (u16& j : mesh.skin.back().joints) j = static_cast<u16>(j + firstJoint);
            } else if (m_animated) {
                mesh.skin.push_back(rigid);
            }
            if (color) {
                float c[4] = {1, 1, 1, 1}; // an RGB one leaves the alpha
                cgltf_accessor_read_float(color, i, c, cgltf_num_components(color->type));
                std::array<u16, 4> out{};
                for (usize k = 0; k < 4; ++k) out[k] = static_cast<u16>(std::lround(std::clamp(c[k], 0.0f, 1.0f) * 65535.0f));
                mesh.colors.resize(mesh.vertices.size() - 1, kWhite); // the parts before it may have none
                mesh.colors.push_back(out);
            }
            if (tan) {
                cgltf_accessor_read_float(tan, i, f, 4);
                const vec3 t = math::transformDir(world, {f[0], f[1], f[2]});
                mesh.tangents.resize(mesh.vertices.size());
                mesh.tangents.back() = vec4(math::length(t) > 1e-12f ? math::normalize(t) : vec3{1, 0, 0}, flip ? -f[3] : f[3]);
            }
        }
        if (!mesh.colors.empty()) mesh.colors.resize(mesh.vertices.size(), kWhite);
        const usize count = p.indices ? p.indices->count : pos->count;
        bool malformed = false;
        for (usize i = 0; i + 2 < count; i += 3) {
            u32 tri[3];
            for (int k = 0; k < 3; ++k)
                tri[k] = static_cast<u32>(base + (p.indices ? cgltf_accessor_read_index(p.indices, i + static_cast<usize>(k))
                                                            : i + static_cast<usize>(k)));
            if (flip) std::swap(tri[1], tri[2]); // mirrored transform: keep counter-clockwise front faces
            for (u32 t : tri)
                if (t >= mesh.vertices.size()) malformed = true;
            if (malformed) break; // drop the rest of this primitive
            mesh.indices.insert(mesh.indices.end(), tri, tri + 3);
        }
        if (!nrm) computeNormals(mesh.vertices, mesh.indices, base, firstIndex);
        if (p.targets_count > 0) addShapes(mesh, p, world, normalMatrix, base, firstIndex, *of);
        if (uv) m_hasTangents.insert(key);
        if (uv && !tan) generateTangents(mesh, firstIndex);
        for (usize i = mesh.tangents.size(); i < mesh.vertices.size(); ++i) // the mesh's other parts may have UVs
            mesh.tangents.push_back(anyTangent(mesh.vertices[i].normal));
    }

    using Key = std::tuple<i32, u32, i32>; // node, material and skin
    const cgltf_data& m_data;
    const ModelPick& m_pick;
    bool m_parts, m_animated; // m_parts: the nodes are wanted, with the vertices in their spaces
    std::map<const cgltf_node*, i32> m_nodeAt;
    std::map<i32, u32> m_skinAt;
    std::map<const cgltf_node*, u32> m_rigidAt;
    std::vector<const cgltf_node*> m_jointNodes; // of ModelData::joints
    ModelData m_out;
    std::map<Key, ModelMesh> m_meshes;
    std::set<Key> m_hasTangents; // those with UVs
    std::set<std::string> m_names;
    std::optional<u32> m_default;
    const cgltf_mesh* m_nameless = nullptr; // the first whose morph targets have no names
};

} // namespace

namespace {

// cgltf's file access, so a model in a pack loads too (core/Files.h).
cgltf_result readForCgltf(const cgltf_memory_options*, const cgltf_file_options*, const char* path, cgltf_size* size, void** data) {
    const std::optional<std::vector<u8>> bytes = readFile(path);
    if (!bytes) return cgltf_result_file_not_found;
    if (*size != 0 && bytes->size() < *size) return cgltf_result_data_too_short; // a buffer, with the size it needs
    *size = *size != 0 ? *size : bytes->size();
    *data = std::malloc(std::max<usize>(1, bytes->size()));
    if (!*data) return cgltf_result_out_of_memory;
    std::copy(bytes->begin(), bytes->end(), static_cast<u8*>(*data));
    return cgltf_result_success;
}
void releaseForCgltf(const cgltf_memory_options*, const cgltf_file_options*, void* data) { std::free(data); }

} // namespace

namespace {

cgltf_options fileOptions() {
    cgltf_options options{};
    options.file.read = readForCgltf;
    options.file.release = releaseForCgltf;
    return options;
}

// The file with its buffers, checked; null, and what's wrong in `why`.
std::unique_ptr<cgltf_data, DataDeleter> open(const std::filesystem::path& path, std::string& why) {
    const cgltf_options options = fileOptions();
    cgltf_data* raw = nullptr;
    const std::string file = path.string();
    cgltf_result r = cgltf_parse_file(&options, file.c_str(), &raw);
    std::unique_ptr<cgltf_data, DataDeleter> data(raw);
    if (r != cgltf_result_success) {
        why = resultText(r);
        return nullptr;
    }
    r = cgltf_load_buffers(&options, data.get(), file.c_str());
    if (r != cgltf_result_success) {
        why = std::string("can't load buffers (") + resultText(r) + ")";
        return nullptr;
    }
    r = cgltf_validate(data.get());
    if (r == cgltf_result_success) return data;
    why = resultText(r);
    return nullptr;
}

} // namespace

std::optional<std::vector<u8>> loadModelImage(const std::filesystem::path& path, usize index, std::string* error) {
    std::string why;
    const auto data = open(path, why);
    std::optional<std::vector<u8>> out;
    if (data && index >= data->images_count) {
        why = "it has no image " + std::to_string(index);
    } else if (data) {
        const cgltf_image& image = data->images[index];
        if (const u8* bytes = image.buffer_view ? cgltf_buffer_view_data(image.buffer_view) : nullptr) {
            out.emplace(bytes, bytes + image.buffer_view->size);
        } else if (const char* comma = image.uri ? std::strstr(image.uri, ";base64,") : nullptr) {
            const std::string_view text = comma + 8;
            const usize padding = text.ends_with("==") ? 2 : text.ends_with('=') ? 1 : 0;
            const usize size = text.size() / 4 * 3 - std::min(padding, text.size() / 4 * 3);
            const cgltf_options options = fileOptions();
            void* decoded = nullptr;
            if (text.size() % 4 == 0 && size > 0 && cgltf_load_buffer_base64(&options, size, text.data(), &decoded) == cgltf_result_success) {
                out.emplace(static_cast<const u8*>(decoded), static_cast<const u8*>(decoded) + size);
                std::free(decoded);
            }
        }
        if (!out) why = "image " + std::to_string(index) + " can't be read";
    }
    if (!out && error) *error = path.filename().string() + ": " + why;
    return out;
}

std::optional<ModelData> loadModel(const std::filesystem::path& path, std::string* error, ModelForm form, const ModelPick& pick) {
    auto fail = [&](std::string msg) -> std::optional<ModelData> {
        if (error) *error = path.filename().string() + ": " + msg;
        return std::nullopt;
    };
    std::string why;
    const auto data = open(path, why);
    if (!data) return fail(why);
    ModelData model = Importer(*data, form, pick).run();
    if (model.meshes.empty() && !pick.without) return fail(pick.names.empty() ? "no triangle meshes" : "no part with triangles is called '" + pick.names[0] + "'");
    for (cgltf_size i = 0; i < data->buffers_count; ++i) {
        const char* uri = data->buffers[i].uri;
        if (!uri || std::strncmp(uri, "data:", 5) == 0) continue;
        std::string name = uri; // "my%20model.bin"
        name.resize(cgltf_decode_uri(name.data()));
        model.bufferFiles.push_back(std::move(name));
    }
    return model;
}

} // namespace ayana::assets
