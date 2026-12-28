#pragma once

#include "ayana/core/Types.h"

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// What the Direct3D 12 backend reads out of compiled shaders. Plain bytes in, no Windows headers: the unit tests run everywhere.
//
// DXIL has one container for each entry point, where the other targets have one for a module. A module's code is therefore a pack
// (cmake/PackDxil.cmake and scripting::packDxil write it): "AYDX", how many, then for each its name (56 bytes, zeros after
// it), where it starts and its size, then the containers. All numbers are 32 bits, little endian.
namespace ayana::rhi::d3d12 {

inline constexpr usize kDxilNameBytes = 56;

// The container of an entry point in a pack; empty if it isn't there or the pack is damaged.
std::span<const u8> findEntry(std::span<const u8> pack, std::string_view entry);

// A value a vertex shader takes from vertex buffers.
struct DxilInput {
    std::string semantic;
    u32 index = 0;
    u32 row = 0; // in the shader's order
};

enum class DxilRegister : u8 { Constant, Texture, Write, Sampler }; // b, t, u and s

struct DxilResource {
    DxilRegister kind = DxilRegister::Constant;
    u32 number = 0;
    bool operator==(const DxilResource&) const = default;
};

struct DxilInfo {
    std::vector<DxilInput> inputs;       // by row, without the system's own (SV_...)
    std::vector<DxilResource> resources; // only those the shader uses
};

// Reads a container's input signature and its table of resources. Nothing when it's damaged.
std::optional<DxilInfo> inspect(std::span<const u8> container);

} // namespace ayana::rhi::d3d12
