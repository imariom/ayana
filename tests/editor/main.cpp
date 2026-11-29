// Editor logic tests without a window or GPU: they compile selected editor sources (EditorCommands)
// against a bare Dear ImGui context.
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>
#include <imgui.h>

int main(int argc, char** argv) {
    ImGui::CreateContext(); // EditorCommands reads ImGui's active item to know when an edit ends
    doctest::Context context(argc, argv);
    const int result = context.run();
    ImGui::DestroyContext();
    return result;
}
