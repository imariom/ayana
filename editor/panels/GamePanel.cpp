#include "GamePanel.h"

#include "ColliderOverlay.h"

#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Widgets.h"

#include <imgui_internal.h>

#include <cmath>
#include <format>

namespace ayana::editor {

GamePanel::GamePanel() : Panel("Game", "Game", icons::kGamepad) {}
GamePanel::~GamePanel() = default;

void GamePanel::releaseTarget(EditorContext& ctx) {
    if (ctx.gameTexture) ctx.device->destroy(ctx.gameTexture);
    ctx.gameTexture = {};
    ctx.gameWidth = ctx.gameHeight = 0;
}

void GamePanel::draw(EditorContext& ctx) {
    const ImVec2 min = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    if (avail.x < 8.0f || avail.y < 8.0f) return;
    const ImVec2 scale = ImGui::GetIO().DisplayFramebufferScale;
    const auto pw = static_cast<u32>(std::lround(avail.x * scale.x));
    const auto ph = static_cast<u32>(std::lround(avail.y * scale.y));
    if (!ctx.gameTexture || pw != ctx.gameWidth || ph != ctx.gameHeight) {
        releaseTarget(ctx);
        ctx.gameTexture = ctx.device->createTexture({.width = pw,
                                                     .height = ph,
                                                     .format = rhi::Format::BGRA8Unorm,
                                                     .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled,
                                                     .debugName = "GameView"});
        ctx.gameWidth = pw;
        ctx.gameHeight = ph;
    }
    ctx.gameVisible = true; // EditorApp renders it this frame
    ctx.gameViewSize = {avail.x, avail.y};
    ctx.gameViewPos = {min.x, min.y};
    ImGui::InvisibleButton("##game", avail);
    ctx.gameHovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    if ((ctx.gameHovered && ctx.playing && ctx.gameHidesCursor) || ctx.gameCaptured) ImGui::SetMouseCursor(ImGuiMouseCursor_None);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 max{min.x + avail.x, min.y + avail.y};
    if (const ImTextureID tex = ui::texture(ctx.gameTexture))
        dl->AddImageRounded(tex, min, max, {0, 0}, {1, 1}, IM_COL32_WHITE,
                            metrics().radiusPanel - 1.0f, ImDrawFlags_RoundBottomLeft | ImDrawFlags_RoundBottomRight);
    // View > Show > Colliders in Game View (D-135): what physics sees, over the game, during Play too.
    render::Camera2D cam2;
    const float density = ctx.framebufferScale;
    const math::vec4 part = ctx.scene->screenPartOf(ctx.scene->mainCamera()).pixels(ctx.gameViewSize * density); // not over the bars
    if (ctx.showGameColliders && ctx.gameHasCamera && ctx.scene->mainCamera2D(cam2, part.w / density)) {
        const ImVec2 from{min.x + part.x / density, min.y + part.y / density};
        drawColliderOutlines(*ctx.scene, dl, cam2, from, {from.x + part.z / density, from.y + part.w / density}, density, {});
    }
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    auto centerText = [&](const char* text, float dy, ImU32 color) {
        const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi, text);
        ui::drawText(dl, fonts().regular, m.fontUi, {IM_ROUND((min.x + max.x - ts.x) * 0.5f), IM_ROUND((min.y + max.y) * 0.5f + dy)},
                     color, text);
    };
    // A hint chip at the bottom left.
    auto chip = [&](const char* hint) {
        const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi, hint);
        const ImVec2 p0{min.x + 12.0f, max.y - 12.0f - m.chipHeight};
        dl->AddRectFilled(p0, {p0.x + ts.x + 24.0f, max.y - 12.0f}, c.bgWindow.withAlpha(0.85f).u32(), m.radiusOverlayChip);
        ui::drawText(dl, fonts().regular, m.fontUi, {p0.x + 12.0f, IM_ROUND(p0.y + (m.chipHeight - ts.y) * 0.5f)},
                     c.textPrimary.u32(), hint);
    };
    if (!ctx.gameHasCamera) {
        dl->AddRectFilled(min, max, c.bgPanel.u32(), metrics().radiusPanel - 1.0f);
        centerText("No camera in the scene.", -18.0f, c.textSecondary.u32());
        centerText("Add a Camera component (2D or Perspective) to see the game here.", 4.0f, c.textMuted.u32());
    } else if (ctx.playing && ctx.gameLocksCursor && !ctx.gameCaptured && !ctx.paused) {
        // The game wants the mouse but doesn't have it (D-272): say how to give it.
        chip("Click to give the game the mouse · Esc frees it");
    } else if (ctx.seenAs != scene::ColorVision::Normal) { // so nobody takes these colors for the game's (D-382)
        chip(std::format("Seen with {} · View > Show changes it", scene::nameOf(ctx.seenAs)).c_str());
    } else if (!ctx.playing) {
        chip("Game camera · press Play to run"); // while editing: this is what the game camera sees
    }
}

} // namespace ayana::editor
