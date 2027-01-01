#include "Lamplight.h"

namespace ayana::render {

Lamplight::Lamplight(Context& ctx) : m_ctx(ctx) {
    using rhi::DescriptorType;
    constexpr auto kVertex = rhi::ShaderStage::Vertex;
    const rhi::DescriptorBinding bindings[] = {{0, DescriptorType::SampledTexture, kVertex}, {1, DescriptorType::Sampler, kVertex},        {2, DescriptorType::StorageBuffer, kVertex},
                                               {3, DescriptorType::StorageBuffer, kVertex},  {4, DescriptorType::SampledTexture, kVertex}, {5, DescriptorType::StorageBuffer, kVertex}};
    m_layout = ctx.device.createDescriptorSetLayout({bindings});
}

Lamplight::~Lamplight() {
    if (m_set) m_ctx.device.destroy(m_set);
    m_ctx.device.destroy(m_layout);
}

rhi::DescriptorSetHandle Lamplight::set(const Maps& maps) {
    const auto handle = [](auto h) { return u64{h.generation} << 32 | h.index; };
    const std::array<u64, 5> now = {handle(maps.sun), handle(maps.lamps), handle(maps.lights->buffer), handle(maps.cells->buffer), handle(maps.views->buffer)};
    if (m_set && now == m_for) return m_set;
    if (m_set) m_ctx.device.destroy(m_set); // deferred: draws already recorded keep it
    m_for = now;
    m_set = m_ctx.device.createDescriptorSet(m_layout);
    const auto bytes = [](const StorageRing& r) { return u64{r.perFrame} * r.stride * rhi::kMaxFramesInFlight; };
    const rhi::DescriptorWrite writes[] = {{.binding = 0, .texture = maps.sun},
                                           {.binding = 1, .sampler = maps.sampler},
                                           {.binding = 2, .buffer = maps.lights->buffer, .range = bytes(*maps.lights)},
                                           {.binding = 3, .buffer = maps.cells->buffer, .range = bytes(*maps.cells)},
                                           {.binding = 4, .texture = maps.lamps},
                                           {.binding = 5, .buffer = maps.views->buffer, .range = bytes(*maps.views)}};
    m_ctx.device.updateDescriptorSet(m_set, writes);
    return m_set;
}

} // namespace ayana::render
