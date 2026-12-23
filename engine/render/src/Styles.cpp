#include "ayana/render/Styles.h"

#include "ayana/render/ShaderAsset.h"

#include <algorithm>
#include <string>
#include <vector>

#include "StyleFiles.h" // made by CMake: kStyleFiles, the paths and texts

namespace ayana::render {

std::span<const Style> styles() {
    static const std::vector<Style> all = [] {
        std::vector<Style> out;
        for (const auto& [path, text] : kStyleFiles) {
            std::vector<std::string> errors;
            const ShaderAsset shader = parseShader(text, errors);
            std::string_view about = text.substr(0, text.find('\n'));
            about.remove_prefix(std::min(about.find_first_not_of("/ "), about.size()));
            out.push_back({path, text, about, shader.sprite, shader.mesh});
        }
        return out;
    }();
    return all;
}

const Style* findStyle(std::string_view path) {
    if (!path.starts_with("engine:")) return nullptr;
    const std::span<const Style> all = styles();
    const auto it = std::ranges::find(all, path, &Style::path);
    return it == all.end() ? nullptr : &*it;
}

} // namespace ayana::render
