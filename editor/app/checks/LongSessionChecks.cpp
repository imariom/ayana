// --debug-long-session (polish 6.5, D-157): a long editing session, to find memory that keeps growing. Each round:
// 100 edits (moves; sprites created and deleted), undo all, redo all, undo all again (so the history is the same
// size every round), and two play / stop cycles. After each round the freed memory goes back to the system and the
// resident size is noted. The first round warms up (code paged in, caches filled); the check fails if memory keeps
// growing after it.

#include "../EditorApp.h"

#include <ayana/core/FrameStats.h>

#include <cmath>
#include <format>
#include <vector>

// AddressSanitizer keeps freed memory in quarantine and hands it back on its own schedule: under it the resident size
// moves by tens of MB between rounds whatever the code does, so the memory is reported but not judged there.
#if defined(__SANITIZE_ADDRESS__)
#define AYANA_LONG_SESSION_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define AYANA_LONG_SESSION_ASAN 1
#endif
#endif
#ifndef AYANA_LONG_SESSION_ASAN
#define AYANA_LONG_SESSION_ASAN 0
#endif

namespace ayana::editor {

void EditorApp::debugLongSession(u64 frame) {
    constexpr int kRounds = 6;
    constexpr u64 kEdits = 100;
    constexpr u64 kRoundFrames = kEdits + 70; // edits, undo / redo, two play / stop cycles, a settle
    static scene::EntityId player = scene::kNoEntity;
    static float startX = 0.0f, editedX = 0.0f;
    static std::vector<scene::EntityId> made;
    static std::vector<f64> memoryMB;
    static int problems = 0;
    if (frame < 5) return;
    if (frame == 5) {
        for (const scene::EntityId e : m_scene.all())
            if (m_scene.name(e) == "Player") player = e;
        check(player != scene::kNoEntity, "long-session: the Sandbox has its Player");
        if (player == scene::kNoEntity) endCheck();
        return;
    }
    const u64 t = frame - 6;
    const int round = static_cast<int>(t / kRoundFrames);
    const u64 step = t % kRoundFrames;
    if (round >= kRounds) return;
    scene::Transform& tr = m_scene.transform(player);
    if (step == 0) startX = tr.position.x;
    if (step < kEdits) { // the edits, one undo step each
        if (step % 10 == 3) {
            made.push_back(m_commands.create(EditorCommands::Create::Sprite));
        } else if (step % 10 == 7 && !made.empty()) {
            m_ctx.selectOnly(made.back());
            made.pop_back();
            m_commands.deleteSelected();
        } else {
            tr.position.x += 0.01f;
            m_commands.markEdit("Long Session Move");
        }
        return;
    }
    switch (step - kEdits) {
    case 1: { // all edits are committed: undo them all
        editedX = tr.position.x;
        const usize steps = m_commands.undoCount();
        m_commands.jumpTo(0);
        if (steps != kEdits || std::abs(m_scene.transform(player).position.x - startX) > 1e-4f) ++problems;
        break;
    }
    case 2: // redo them all
        m_commands.jumpTo(m_commands.undoCount() + m_commands.redoCount());
        if (std::abs(m_scene.transform(player).position.x - editedX) > 1e-4f) ++problems;
        break;
    case 3: m_commands.jumpTo(0); break; // and back: the next round's first edit drops these
    case 5: case 30: play(); break;
    case 25: case 50: stop(); break;
    case 60: {
        releaseFreedMemory();
        memoryMB.push_back(static_cast<f64>(processMemoryBytes()) / (1024.0 * 1024.0));
        log::info("long-session: round {}: {:.1f} MB", round + 1, memoryMB.back());
        made.clear(); // undone: they don't exist any more
        if (round + 1 < kRounds) break;
        check(problems == 0, std::format("long-session: {} edits undo and redo exactly ({} problems)",
                                         kRounds * static_cast<int>(kEdits), problems));
        // After the first round: no more than 1 MB a round on average, and not up every single round.
        const f64 growth = memoryMB.back() - memoryMB[1];
        bool alwaysUp = true;
        for (usize i = 2; i < memoryMB.size(); ++i) alwaysUp &= memoryMB[i] > memoryMB[i - 1] + 0.25;
        std::string rounds;
        for (const f64 mb : memoryMB) rounds += std::format("{}{:.1f}", rounds.empty() ? "" : ", ", mb);
        if (AYANA_LONG_SESSION_ASAN) {
            log::info("long-session: AddressSanitizer build: memory not judged ({:+.1f} MB from round 2 to {}; {} MB)",
                      growth, kRounds, rounds);
            endCheck();
            break;
        }
        check(growth < static_cast<f64>(kRounds - 2) && !alwaysUp,
              std::format("long-session: memory levels off after the first round ({:+.1f} MB from round 2 to {}; {} MB)",
                          growth, kRounds, rounds));
        endCheck();
        break;
    }
    default: break;
    }
}

} // namespace ayana::editor
