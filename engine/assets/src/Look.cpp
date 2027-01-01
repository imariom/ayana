#include "ayana/assets/Look.h"

#include "ayana/math/Vec.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <format>
#include <vector>

namespace ayana::assets {

using math::vec3;

namespace {

float mix(float a, float b, float t) { return a + (b - a) * t; }
vec3 mix(vec3 a, vec3 b, float t) { return a + (b - a) * t; }

struct Table {
    vec3 low{0, 0, 0}, high{1, 1, 1};           // the colors that go in
    float curveLow = 0.0f, curveHigh = 1.0f;    // and what goes into the curve before it
    u32 size = 0, curveSize = 0;                // 0: it has none
    std::vector<vec3> colors, curve;            // red changes fastest, then green
};

// Where a value is between a table's entries.
struct Place {
    usize a, b;
    float t;
};
Place placeOf(float v, float low, float high, u32 size) {
    const float at = std::clamp((v - low) / (high - low), 0.0f, 1.0f) * static_cast<float>(size - 1);
    const usize a = static_cast<usize>(at);
    return {a, std::min<usize>(a + 1, size - 1), at - static_cast<float>(a)};
}

vec3 through(const Table& t, vec3 c) {
    if (t.curveSize > 0) {
        const Place r = placeOf(c.x, t.curveLow, t.curveHigh, t.curveSize), g = placeOf(c.y, t.curveLow, t.curveHigh, t.curveSize), b = placeOf(c.z, t.curveLow, t.curveHigh, t.curveSize);
        c = {mix(t.curve[r.a].x, t.curve[r.b].x, r.t), mix(t.curve[g.a].y, t.curve[g.b].y, g.t), mix(t.curve[b.a].z, t.curve[b.b].z, b.t)};
    }
    if (t.size == 0) return c;
    const Place r = placeOf(c.x, t.low.x, t.high.x, t.size), g = placeOf(c.y, t.low.y, t.high.y, t.size), b = placeOf(c.z, t.low.z, t.high.z, t.size);
    const auto at = [&](usize x, usize y, usize z) { return t.colors[(z * t.size + y) * t.size + x]; };
    const auto square = [&](usize z) { return mix(mix(at(r.a, g.a, z), at(r.b, g.a, z), r.t), mix(at(r.a, g.b, z), at(r.b, g.b, z), r.t), g.t); };
    return mix(square(b.a), square(b.b), b.t);
}

u8 toByte(float v) { return static_cast<u8>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); }

} // namespace

std::optional<ImageData> readCube(std::string_view text, std::string* error) {
    Table table;
    usize line = 0;
    const auto wrong = [&](std::string what) -> std::optional<ImageData> {
        if (error) *error = line > 0 ? std::format("line {}: {}", line, what) : std::move(what);
        return std::nullopt;
    };
    if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
    std::vector<vec3> values;
    while (!text.empty()) {
        ++line;
        const usize end = text.find_first_of("\r\n");
        std::string row(text.substr(0, end));
        text.remove_prefix(end == std::string_view::npos ? text.size() : text.substr(end).starts_with("\r\n") ? end + 2 : end + 1);
        const usize start = row.find_first_not_of(" \t");
        if (start == std::string::npos || row[start] == '#') continue;
        const bool named = (row[start] >= 'A' && row[start] <= 'Z') || (row[start] >= 'a' && row[start] <= 'z');
        const usize after = named ? std::min(row.find_first_of(" \t", start), row.size()) : start;
        const std::string_view name = std::string_view(row).substr(start, after - start);
        float n[3] = {};
        int count = 0;
        const char* at = row.c_str() + after;
        for (char* stop = nullptr; count < 3; ++count, at = stop) {
            n[count] = std::strtof(at, &stop);
            if (stop == at) break;
            if (!std::isfinite(n[count])) return wrong("a number that isn't one");
        }
        if (!named) {
            if (count < 3) return wrong("three numbers are needed: red, green and blue");
            values.push_back({n[0], n[1], n[2]});
        } else if (name == "LUT_3D_SIZE" || name == "LUT_1D_SIZE") {
            const bool cube = name == "LUT_3D_SIZE";
            const float most = cube ? 256.0f : 65536.0f;
            if (count < 1 || n[0] < 2.0f || n[0] > most || n[0] != std::floor(n[0])) return wrong(std::format("{} is a whole number from 2 to {}", name, most));
            (cube ? table.size : table.curveSize) = static_cast<u32>(n[0]);
        } else if (name == "DOMAIN_MIN" || name == "DOMAIN_MAX") {
            if (count < 3) return wrong(std::format("{} needs three numbers", name));
            (name == "DOMAIN_MIN" ? table.low : table.high) = {n[0], n[1], n[2]};
        } else if (name == "LUT_3D_INPUT_RANGE" || name == "LUT_1D_INPUT_RANGE") {
            if (count < 2) return wrong(std::format("{} needs two numbers", name));
            if (name == "LUT_1D_INPUT_RANGE") {
                table.curveLow = n[0];
                table.curveHigh = n[1];
            } else {
                table.low = {n[0], n[0], n[0]};
                table.high = {n[1], n[1], n[1]};
            }
        } // TITLE, and what other programs add
    }
    line = 0;
    if (table.size == 0 && table.curveSize == 0) return wrong("it has no LUT_3D_SIZE or LUT_1D_SIZE");
    if (table.size == 0 && table.curveLow == 0.0f && table.curveHigh == 1.0f) { // the specification's one range is the curve's then
        if (table.low.x != table.low.y || table.low.x != table.low.z || table.high.x != table.high.y || table.high.x != table.high.z) return wrong("a curve whose colors have ranges of their own isn't read");
        table.curveLow = table.low.x;
        table.curveHigh = table.high.x;
    }
    if (!(table.low.x < table.high.x && table.low.y < table.high.y && table.low.z < table.high.z && table.curveLow < table.curveHigh)) return wrong("its range ends before it begins");
    const usize want = usize{table.size} * table.size * table.size + table.curveSize;
    if (values.size() != want) return wrong(std::format("it has {} colors, and its size says {}", values.size(), want));
    table.curve.assign(values.begin(), values.begin() + table.curveSize);
    table.colors.assign(values.begin() + table.curveSize, values.end());

    // As it is where it can be, so nothing is lost; else what it does to an even table's colors.
    const bool asItIs = table.curveSize == 0 && table.size <= kLargestLook && table.low == vec3{0, 0, 0} && table.high == vec3{1, 1, 1};
    const u32 size = asItIs ? table.size : kLargestLook;
    ImageData image{size * size, size, {}};
    image.rgba.reserve(usize{size} * size * size * 4);
    const float last = static_cast<float>(size - 1);
    for (u32 g = 0; g < size; ++g)
        for (u32 b = 0; b < size; ++b)
            for (u32 r = 0; r < size; ++r) {
                const vec3 c = asItIs ? table.colors[(usize{b} * size + g) * size + r] : through(table, {static_cast<float>(r) / last, static_cast<float>(g) / last, static_cast<float>(b) / last});
                image.rgba.insert(image.rgba.end(), {toByte(c.x), toByte(c.y), toByte(c.z), 255});
            }
    return image;
}

} // namespace ayana::assets
