// ayana-editor: the Ayana editor application.

#include "EditorApp.h"

int main(int argc, char** argv) {
    ayana::editor::EditorApp app(ayana::editor::EditorOptions::parse(argc, argv));
    if (!app.init()) return 1;
    return app.run();
}
