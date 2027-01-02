#include "Theme.h"

namespace ayana::editor {

namespace {

constexpr Color H(std::uint32_t rgb) { return Color::hex(rgb); }

ThemeColors makeShared() {
    ThemeColors c{};
    c.accent = H(0x6E6E7A); // Neutral (D-083); the themes below tune it
    c.brand = H(0x9184EE); // the Project Hub's violet, in a few places only (D-086, D-316)
    c.onAccent = H(0xFFFFFF);
    c.axisX = H(0xFF5A5A);
    c.axisY = H(0x5BE37D);
    c.axisZ = H(0x4C8DFF);
    c.gizmoCenter = H(0xFFFFFF);
    c.gizmoSelected = H(0xFFA033); // orange, as other editors have it
    c.axisText = H(0x17171B); // on the axis colors, which are the same in every theme
    c.gizmoLight = H(0xFFD166); // drawn over game art, so the same in every theme
    c.gizmoShadow = H(0xB49CFF); // a light violet: apart from colliders' green and blue and lights' yellow
    c.gizmoCamera = H(0xFF9F5A); // an orange: apart from colliders, lights and sounds
    c.gizmoWalk = H(0xE879F9); // a magenta: apart from colliders, which it lies among
    c.gizmoSound = H(0xFF9EC7); // a light pink: apart from lights' yellow and shadows' violet
    c.gizmoWater = H(0x5CD6E8); // a light cyan: water, apart from the collider blue
    c.gizmoBone = H(0xF5EFE0);              // ivory, as bones are: over game art, so the same in every theme
    c.gizmoMesh = Color{255, 255, 255, 90}; // the mesh's lines, faint, so the picture shows through
    c.gizmoWeight = H(0xFF6B4A);            // a red-orange: the selected bone and its weights, apart from colliders and lights
    c.viewportBrushTint = Color{255, 255, 255, 150};    // the tile image at ~59% opacity
    c.viewportBrushOutline = Color{255, 255, 255, 230}; // dashed cell outline, 90%
    c.viewportCellLine = Color{255, 255, 255, 40};
    c.onionBefore = Color{255, 150, 150, 200}; // red before and green after, as animation tools do; pale, so that dark art shows
    c.onionAfter = Color{150, 255, 170, 200};
    c.terrainMark = H(0xFF4FD8); // a strong pink, which tiles rarely have
    c.gizmoTrigger = H(0x5AA9FF);
    c.kindCamera = H(0x5AA9FF);  // blue
    c.kindLight = H(0xFFC24B);   // amber
    c.kindSprite = H(0x45CFDE);  // cyan
    c.kindTilemap = H(0x3DDC97); // green
    c.kindMesh = H(0xF29A63);    // orange
    c.kindEffect = H(0xBFD857);  // lime
    c.kindAudio = H(0xFF8FC0);   // pink
    c.kindUi = H(0xDB93EE);      // orchid
    c.iconFolder = H(0xB5B5BE);
    c.iconCSharp = H(0xC4C4CC);
    c.iconLua = H(0x8FB8FF);
    c.iconCpp = H(0x6FD3A8);
    c.chartGame = H(0x8FB8FF);
    c.chartPhysics = H(0x6FD3A8);
    c.chartRender = H(0xFFC24B);
    c.chartOther = H(0x5C5C68);
    c.wireNumber = H(0xB5B5BE);
    c.wirePair = H(0x6FD3A8);
    c.wireColor = H(0xFFC24B);
    c.wireFour = H(0xDB93EE);
    c.wireText = H(0x7CB8FF);
    c.wireBool = H(0xFF8A7A);
    c.wireStep = H(0xF0F0F4);
    c.codeKeyword = H(0xDB93EE);
    c.codeConstant = H(0xF29A63);
    c.codeType = H(0x45CFDE);
    c.codeFunction = H(0x8FB8FF);
    c.codeString = H(0x8FD18A);
    c.codeNumber = H(0xF2B27A);
    c.codeComment = H(0x82828F);
    c.codeDirective = H(0xC9A8F5);
    c.codeSelection = Color{120, 150, 220, 90};
    c.codeFound = Color{255, 194, 75, 60};
    c.codeLine = Color{255, 255, 255, 10};
    c.codeIndent = Color{255, 255, 255, 18};
    return c;
}

ThemeColors makeDark() {
    ThemeColors c = makeShared();
    c.bgWindow = H(0x0B0B0E);
    c.bgStatusBar = H(0x1E1E23);
    c.bgPanel = H(0x141417);
    c.bgTabstrip = H(0x111114);
    c.bgTabActive = H(0x1B1B20);
    c.bgRaised = H(0x1D1D22);
    c.bgInput = H(0x0C0C0F);
    c.bgHover = H(0x242429);
    c.bgSelected = H(0x2C2C33);
    c.textOnSelected = H(0xFFFFFF);
    c.bgBadge = H(0x34343C);
    c.borderPanel = H(0x24242A);
    c.borderControl = H(0x2B2B32);
    c.borderDashed = H(0x4A4A55);
    c.textPrimary = H(0xE8E8EC);
    c.textSecondary = H(0xC4C4CC);
    c.textMuted = H(0x9C9CA8);
    c.textFaint = H(0x8A8A96);
    c.iconDefault = H(0xB5B5BE);
    c.iconGrip = H(0x80808C);
    c.buttonStrong = H(0x1B1B20); // dark uses the raised secondary button
    c.buttonStrongText = H(0xE8E8EC);
    c.accentText = H(0xE8E8EC);
    c.statusOk = H(0x3DDC97);
    c.statusWarning = H(0xFFC24B);
    c.statusWarningRowBg = H(0x2A2412);
    c.statusError = H(0xFF6B6B);
    c.statusInfo = H(0x5AA9FF);
    c.statusInfoText = H(0x8FB8FF);
    c.playTint = H(0xF4A46A);
    c.playBanner = H(0x3A2A12);
    c.playChrome = H(0x17130C);
    c.playGroup = H(0x46464E);
    c.playGroupHover = H(0x56565F);
    c.playGroupIcon = H(0xEDEDF0);
    c.playGroupOnIcon = H(0xFFFFFF);
    c.uiNavArrow = H(0x6FB2FF);
    c.uiSelection = H(0x0D99FF);
    c.uiSelectionText = H(0xFFFFFF);
    c.uiHandleFill = H(0xFFFFFF);
    c.windowCloseHover = H(0xC42B1C);
    c.windowCloseHoverText = H(0xFFFFFF);
    c.fieldX = H(0xFF6B6B);
    c.fieldY = H(0x5BE37D);
    c.fieldZ = H(0x5AA9FF);
    c.shadow = Color{0, 0, 0, 153}; // rgba(0,0,0,.6)
    return c;
}

// Light gray (D-301): the light theme's text and status hues on gray surfaces, not white.
ThemeColors makeLightGray() {
    ThemeColors c = makeShared();
    c.bgWindow = H(0xC9C9CF);
    c.bgStatusBar = H(0xCFCFD5);
    c.bgPanel = H(0xE1E1E5);
    c.bgTabstrip = H(0xD7D7DC);
    c.bgTabActive = H(0xEAEAED);
    c.bgRaised = H(0xD9D9DE);
    c.bgInput = H(0xEEEEF0);
    c.bgHover = H(0xD2D2D8);
    c.accent = H(0x55555F);
    c.brand = H(0x7A6CE0);
    c.kindCamera = H(0x1F66C4); // darker, to be seen on light gray
    c.kindLight = H(0xA66A00);
    c.kindSprite = H(0x0B7C8E);
    c.kindTilemap = H(0x17804F);
    c.kindMesh = H(0xB4521A);
    c.kindEffect = H(0x5F7A0E);
    c.kindAudio = H(0xBE3478);
    c.kindUi = H(0x9636B4);
    c.iconFolder = H(0x4A4A55);
    c.iconCSharp = H(0x3F3F4A);
    c.iconLua = H(0x2F6BC4);
    c.iconCpp = H(0x1E8A5F);
    c.chartGame = H(0x3F7AE0);
    c.chartPhysics = H(0x2A9D6F);
    c.chartRender = H(0xD98A00);
    c.chartOther = H(0xA8A8B4);
    c.wireNumber = H(0x6A6A75);
    c.wirePair = H(0x2A9D6F);
    c.wireColor = H(0xC47A00);
    c.wireFour = H(0x9636B4);
    c.wireText = H(0x2F6FC4);
    c.wireBool = H(0xC2452F);
    c.wireStep = H(0x2A2A32);
    c.codeKeyword = H(0x8A2BA8); // darker, to be read on light gray
    c.codeConstant = H(0xA8480F);
    c.codeType = H(0x0A6B7B);
    c.codeFunction = H(0x1F5DB8);
    c.codeString = H(0x23722F);
    c.codeNumber = H(0x9A4A00);
    c.codeComment = H(0x6A6A75);
    c.codeDirective = H(0x6B3FC0);
    c.codeSelection = Color{70, 110, 200, 70};
    c.codeFound = Color{230, 150, 0, 70};
    c.codeLine = Color{0, 0, 0, 10};
    c.codeIndent = Color{0, 0, 0, 22};
    c.bgSelected = H(0xC6C6CE);
    c.textOnSelected = H(0x17171B);
    c.bgBadge = H(0xD2D2D8);
    c.borderPanel = H(0xCBCBD1);
    c.borderControl = H(0xBFBFC7);
    c.borderDashed = H(0x9A9AA6);
    c.textPrimary = H(0x17171B);
    c.textSecondary = H(0x3F3F4A);
    c.textMuted = H(0x5E5E6A);
    c.textFaint = H(0x6E6E7A);
    c.iconDefault = H(0x4A4A55);
    c.iconGrip = H(0x80808C); // not specified for light; dark value reads well on both
    c.buttonStrong = H(0x1F1F24);
    c.buttonStrongText = H(0xFFFFFF);
    c.accentText = H(0x17171B);
    c.statusOk = H(0x1F9D63);
    c.statusWarning = H(0x9A6400);
    c.statusWarningRowBg = H(0xFFF4DA);
    c.statusError = H(0xC2362F);
    c.statusInfo = H(0x2F64C4);
    c.statusInfoText = H(0x2F64C4);
    c.playTint = H(0x9A4E12);
    c.playBanner = H(0xF3DDB5);
    c.playChrome = H(0xF6E9D2);
    c.playGroup = H(0xA4A4AE);
    c.playGroupHover = H(0x94949F);
    c.playGroupIcon = H(0x1C1C21);
    c.playGroupOnIcon = H(0xFFFFFF);
    c.uiNavArrow = H(0x2F64C4);
    c.uiSelection = H(0x0C8CE9);
    c.uiSelectionText = H(0xFFFFFF);
    c.uiHandleFill = H(0xFFFFFF);
    c.windowCloseHover = H(0xC42B1C);
    c.windowCloseHoverText = H(0xFFFFFF);
    c.fieldX = H(0xC2362F);
    c.fieldY = H(0x2FAE55);
    c.fieldZ = H(0x2F7FD6);
    c.shadow = Color{0, 0, 0, 56}; // rgba(0,0,0,.22)
    c.button = H(0xC8C8D0);
    c.buttonHover = H(0xBCBCC5);
    c.buttonBorder = H(0xA9A9B3);
    c.checkFill = H(0xF6F6F8);
    c.checkBorder = H(0x8A8A96);
    c.checkMark = H(0x17171B);
    c.sectionHeader = H(0xCDCDD3);
    c.sectionHeaderHover = H(0xC5C5CC);
    c.sectionLine = H(0xAEAEB7);
    c.sectionBody = H(0xE8E8EB);
    c.sectionPart = H(0xDADADF);
    c.sliderFill = H(0x6E6E7A);
    c.sliderTrack = H(0xBDBDC5);
    c.sliderHandle = H(0x4A4A55);
    return c;
}

// Dark gray (D-040, D-301): charcoal surfaces over the old Dark theme's text and status hues.
ThemeColors makeDarkGray() {
    ThemeColors c = makeDark();
    c.bgWindow = H(0x1C1C1F);
    c.bgStatusBar = H(0x2C2C31);
    c.bgPanel = H(0x252529);
    c.bgTabstrip = H(0x212125);
    c.bgTabActive = H(0x2D2D32);
    c.bgRaised = H(0x2F2F35);
    c.bgInput = H(0x1A1A1D);
    c.bgHover = H(0x36363D);
    c.accent = H(0x7A7A86);
    c.accentText = H(0xEDEDF0);
    c.iconFolder = H(0xBEBEC7);
    c.iconCSharp = H(0xCBCBD3);
    c.bgSelected = H(0x3E3E48);
    c.bgBadge = H(0x434350);
    c.borderPanel = H(0x34343B);
    c.borderControl = H(0x3D3D45);
    c.borderDashed = H(0x5C5C68);
    c.textPrimary = H(0xEDEDF0);
    c.textSecondary = H(0xCBCBD3);
    c.textMuted = H(0xA6A6B2);
    c.textFaint = H(0x92929E);
    c.iconDefault = H(0xBEBEC7);
    c.iconGrip = H(0x8C8C98);
    c.buttonStrong = H(0x2D2D32);
    c.buttonStrongText = H(0xEDEDF0);
    c.statusWarningRowBg = H(0x3A321E);
    c.playBanner = H(0x46351A);
    c.playChrome = H(0x2A241B);
    c.shadow = Color{0, 0, 0, 128}; // rgba(0,0,0,.5)
    c.button = H(0x54545D);
    c.buttonHover = H(0x62626C);
    c.buttonBorder = H(0x1F1F23);
    c.checkFill = H(0x232327);
    c.checkBorder = H(0x111113);
    c.checkMark = H(0xFFFFFF);
    c.sectionHeader = H(0x3B3B42);
    c.sectionHeaderHover = H(0x43434B);
    c.sectionLine = H(0x19191C);
    c.sectionBody = H(0x2A2A2F);
    c.sectionPart = H(0x323238);
    c.sliderFill = H(0x9E9EAA);
    c.sliderTrack = H(0x46464F);
    c.sliderHandle = H(0xD6D6DD);
    return c;
}

Theme g_theme = {ThemeMode::DarkGray, AccentPreset::Neutral, false, makeDarkGray(), {}};

Color mix(Color a, Color b, float t) {
    auto ch = [&](std::uint8_t x, std::uint8_t y) {
        return static_cast<std::uint8_t>(static_cast<float>(x) + (static_cast<float>(y) - static_cast<float>(x)) * t + 0.5f);
    };
    return {ch(a.r, b.r), ch(a.g, b.g), ch(a.b, b.b), 255};
}

constexpr std::uint32_t kAccents[] = {0x6E6E7A, 0x9184EE, 0x3B82F6, 0x14A38B, 0xE8772E};

// Accent-derived tokens. Neutral is each theme's own values (D-083); the others derive from their color.
void applyAccent(ThemeColors& c, ThemeMode mode, AccentPreset accent) {
    if (accent == AccentPreset::Neutral) return;
    const Color a = H(kAccents[static_cast<int>(accent)]);
    const bool dark = isDarkMode(mode);
    c.accent = a;
    c.brand = a; // another accent preset takes the highlights too; the logo stays violet
    c.iconFolder = a;
    c.iconCSharp = dark ? mix(a, H(0xFFFFFF), 0.35f) : mix(a, H(0x000000), 0.25f);
    c.accentText = dark ? mix(a, H(0xFFFFFF), 0.35f) : mix(a, H(0x000000), 0.25f);
    c.bgSelected = mix(c.bgPanel, a, dark ? 0.2f : 0.1f);
}

ThemeColors build(ThemeMode mode, AccentPreset accent) {
    ThemeColors c = mode == ThemeMode::LightGray ? makeLightGray() : makeDarkGray();
    applyAccent(c, mode, accent);
    return c;
}

} // namespace

const Theme& theme() { return g_theme; }
const ThemeColors& colors() { return g_theme.colors; }

namespace {
HubColors makeHubDark() {
    HubColors h;
    h.bg = H(0x26262A);
    h.line = H(0x313137);
    h.field = H(0x2F2F34);
    h.fieldBorder = H(0x38383E);
    h.segmentSelected = H(0x45454D);
    h.card = H(0x2A2A2F);
    h.cardHeader = H(0x2F2F34);
    h.cardBorder = H(0x36363C);
    h.rowSelected = H(0x36363F);
    h.rowBar = H(0x9184EE);
    h.selectedTint = H(0x34303F);
    h.chip = H(0x3A3A41);
    h.imageEmpty = H(0x222226);
    h.button = H(0x44444C);
    h.buttonHover = H(0x4D4D56);
    h.menu = H(0x38383D);
    h.menuGlass = H(0x38383D).withAlpha(0.74f);
    h.menuBorder = H(0x55555D);
    h.menuHover = H(0x3F3F47);
    h.menuLine = H(0x55555D);
    h.textPrimary = H(0xF0F0F3);
    h.textSecondary = H(0xA3A3AD);
    h.textMuted = H(0x8E8E98);
    h.textFaint = H(0x6A6A73);
    h.accent = H(0x9184EE); // the Visual Studio-like soft violet, with dark text on it
    h.accentHover = H(0x9F94F1);
    h.onAccent = H(0xFFFFFF); // white text and icons on the accent (D-308)
    h.accentLine = H(0x9184EE);
    h.windowBorder = H(0x9184EE);
    h.splashText = H(0xD9D6E6);
    h.splashVersion = H(0xB5B2C2);
    h.danger = H(0xFF9B91);
    h.ok = H(0x7FDCA0);
    h.dropBorder = H(0x414148);
    const std::uint32_t bg[6] = {0x4A3626, 0x27412F, 0x26364D, 0x3A2D52, 0x4A2A2E, 0x22403F};
    const std::uint32_t text[6] = {0xF3C49A, 0x9FE0B4, 0xA9C8F5, 0xC9B5FF, 0xF5A9AD, 0x94DCD6};
    for (int i = 0; i < 6; ++i) {
        h.tileBg[i] = H(bg[i]);
        h.tileText[i] = H(text[i]);
    }
    return h;
}

// Light gray: the same layout in the light theme's grays; the accent and the tiles' hues stay.
HubColors makeHubLight() {
    HubColors h = makeHubDark();
    h.bg = H(0xE4E4E8);
    h.line = H(0xD9D9DE);
    h.field = H(0xEEEEF1);
    h.fieldBorder = H(0xD8D8DD);
    h.segmentSelected = H(0xFFFFFF);
    h.card = H(0xF1F1F3);
    h.cardHeader = H(0xE9E9EC);
    h.cardBorder = H(0xDBDBE0);
    h.rowSelected = H(0xE0DCF0);
    h.rowBar = H(0x7A6CE0);
    h.selectedTint = H(0xE6E0FA);
    h.chip = H(0xDCDCE1);
    h.imageEmpty = H(0xDADADF);
    h.button = H(0xD3D3D9);
    h.buttonHover = H(0xC9C9D0);
    h.menu = H(0xF2F2F5);
    h.menuGlass = H(0xF2F2F5).withAlpha(0.80f);
    h.menuBorder = H(0xC4C4CB);
    h.menuHover = H(0xE3E3E8);
    h.menuLine = H(0xD2D2D8);
    h.textPrimary = H(0x1C1C21);
    h.textSecondary = H(0x55555F);
    h.textMuted = H(0x6A6A74);
    h.textFaint = H(0x9A9AA3);
    h.accentLine = H(0x7A6CE0); // a shade darker for lines on the light grays
    h.danger = H(0xC2362F);
    h.ok = H(0x1F9D63);
    h.dropBorder = H(0xC9C9CF);
    const std::uint32_t bg[6] = {0xF2DCC6, 0xCFE8D6, 0xD0DDF2, 0xE0D6F5, 0xF2D2D4, 0xC9E6E3};
    const std::uint32_t text[6] = {0x8A4F1C, 0x2C7445, 0x2F5A9A, 0x5B3DB0, 0x9A3038, 0x23706A};
    for (int i = 0; i < 6; ++i) {
        h.tileBg[i] = H(bg[i]);
        h.tileText[i] = H(text[i]);
    }
    return h;
}
} // namespace

const HubColors& hubColors() {
    static const HubColors dark = makeHubDark(), light = makeHubLight();
    return g_theme.mode == ThemeMode::LightGray ? light : dark;
}
const ThemeMetrics& metrics() { return g_theme.metrics; }

ThemeMetrics compactMetrics() {
    ThemeMetrics m = g_theme.metrics; // the user's density, then smaller fields and text
    m.fontMono = std::min(m.fontMono, 11.5f);
    m.inputHeight = 22.0f + (g_theme.comfortable ? 2.0f : 0.0f);
    m.componentRow = 22.0f + (g_theme.comfortable ? 2.0f : 0.0f);
    m.rowHeight = 22.0f + (g_theme.comfortable ? 2.0f : 0.0f);
    m.fieldHeight = 24.0f + (g_theme.comfortable ? 2.0f : 0.0f);
    m.checkboxSize = 13.0f;
    m.iconSize = 13.0f;
    m.iconButton = 22.0f;
    m.assetTile = 68.0f;
    m.treeIndent = 14.0f;
    return m;
}

ScopedMetrics::ScopedMetrics(const ThemeMetrics& m) : m_saved(g_theme.metrics) { g_theme.metrics = m; }
ScopedMetrics::~ScopedMetrics() { g_theme.metrics = m_saved; }

const char* toString(ThemeMode mode) {
    switch (mode) {
    case ThemeMode::DarkGray: return "dark-gray";
    case ThemeMode::LightGray: return "light-gray";
    }
    return "dark-gray";
}

ThemeMode themeModeFromString(std::string_view name) {
    return name == "light-gray" || name == "light" ? ThemeMode::LightGray : ThemeMode::DarkGray;
}

const char* displayName(ThemeMode mode) { return mode == ThemeMode::LightGray ? "Light gray" : "Dark gray"; }

void setTheme(ThemeMode mode) {
    g_theme.mode = mode;
    g_theme.colors = build(mode, g_theme.accent);
    applyImGuiStyle(g_theme);
}

void setAccent(AccentPreset accent) {
    g_theme.accent = accent;
    setTheme(g_theme.mode);
}

ThemeColors themeColors(ThemeMode mode, AccentPreset accent) { return build(mode, accent); }
Color mixColors(Color a, Color b, float t) { return mix(a, b, t); }

Color accentSwatch(AccentPreset accent) { return H(kAccents[static_cast<int>(accent)]); }

void setDensity(bool comfortable) {
    g_theme.comfortable = comfortable;
    const ThemeMetrics d{};
    ThemeMetrics& m = g_theme.metrics;
    const float extra = comfortable ? 4.0f : 0.0f;
    m.rowHeight = d.rowHeight + extra;
    m.componentRow = d.componentRow + extra;
    m.inputHeight = d.inputHeight + extra;
    m.fieldHeight = d.fieldHeight + extra;
    m.menuRow = d.menuRow + extra;
    m.tabHeight = d.tabHeight; // fills the (fixed) header strip
    applyImGuiStyle(g_theme);
}

void setCodeFontSize(float points) {
    g_theme.metrics.fontMono = points;
    applyImGuiStyle(g_theme);
}

void applyImGuiStyle(const Theme& t) {
    const ThemeColors& c = t.colors;
    const ThemeMetrics& m = t.metrics;
    ImGuiStyle& s = ImGui::GetStyle();

    s.WindowPadding = {m.windowPadding + 3.0f, m.windowPadding};
    s.FramePadding = {m.unit * 2.0f, (m.inputHeight - m.fontUi) * 0.5f};
    s.ItemSpacing = {m.unit * 1.75f, m.unit * 1.25f};
    s.ItemInnerSpacing = {m.unit * 1.25f, m.unit * 1.25f};
    s.CellPadding = {m.unit * 2.0f, m.unit};
    s.IndentSpacing = m.treeIndent;
    s.ScrollbarSize = 8.0f;
    s.GrabMinSize = 8.0f;

    s.WindowBorderSize = 1.0f;
    s.ChildBorderSize = 1.0f;
    s.PopupBorderSize = 1.0f;
    s.FrameBorderSize = 1.0f;
    s.TabBorderSize = 0.0f;
    s.TabBarBorderSize = 0.0f;
    s.TabBarOverlineSize = 0.0f;
    s.DockingSeparatorSize = m.panelGap;

    s.WindowRounding = m.radiusPanel;
    s.ChildRounding = m.radiusInput;
    s.FrameRounding = m.radiusInput;
    s.PopupRounding = m.radiusTooltip; // tooltips and the color picker; menus set their own
    s.ScrollbarRounding = m.radiusInput;
    s.GrabRounding = m.radiusChip;
    s.TabRounding = m.radiusTab;

    s.WindowMenuButtonPosition = ImGuiDir_None;
    s.TabCloseButtonMinWidthSelected = -1.0f; // every tab's close button is always clickable (D-069)
    s.TabCloseButtonMinWidthUnselected = -1.0f;
    s.TabMinWidthShrink = FLT_MAX; // tabs that don't fit keep their width, and the strip scrolls (D-345)
    s.SeparatorTextBorderSize = 1.0f;
    s.SelectableTextAlign = {0.0f, 0.5f};
    s.DisabledAlpha = 0.4f; // STYLE.md section 7

    ImVec4* col = s.Colors;
    const ImVec4 clear{0, 0, 0, 0};
    col[ImGuiCol_Text] = c.textPrimary.vec4();
    col[ImGuiCol_TextDisabled] = c.textMuted.vec4();
    col[ImGuiCol_WindowBg] = c.bgPanel.vec4();
    col[ImGuiCol_ChildBg] = clear;
    col[ImGuiCol_PopupBg] = hubColors().menu.vec4(); // tooltips and the color picker, as the menus
    col[ImGuiCol_Border] = c.borderPanel.vec4();
    col[ImGuiCol_BorderShadow] = clear;
    col[ImGuiCol_FrameBg] = c.bgInput.vec4();
    col[ImGuiCol_FrameBgHovered] = c.bgInput.vec4();
    col[ImGuiCol_FrameBgActive] = c.bgInput.vec4();
    col[ImGuiCol_TitleBg] = clear; // dock headers are drawn by DockChrome
    col[ImGuiCol_TitleBgActive] = clear;
    col[ImGuiCol_TitleBgCollapsed] = clear;
    col[ImGuiCol_MenuBarBg] = c.bgWindow.vec4();
    col[ImGuiCol_ScrollbarBg] = clear;
    col[ImGuiCol_ScrollbarGrab] = c.bgBadge.vec4();
    col[ImGuiCol_ScrollbarGrabHovered] = c.borderDashed.vec4();
    col[ImGuiCol_ScrollbarGrabActive] = c.borderDashed.vec4();
    col[ImGuiCol_CheckMark] = c.onAccent.vec4();
    col[ImGuiCol_SliderGrab] = c.accent.vec4();
    col[ImGuiCol_SliderGrabActive] = c.accent.vec4();
    col[ImGuiCol_Button] = c.button.vec4();
    col[ImGuiCol_ButtonHovered] = c.buttonHover.vec4();
    col[ImGuiCol_ButtonActive] = c.buttonHover.vec4();
    col[ImGuiCol_Header] = c.bgSelected.vec4();
    col[ImGuiCol_HeaderHovered] = c.bgHover.vec4();
    col[ImGuiCol_HeaderActive] = c.bgSelected.vec4();
    col[ImGuiCol_Separator] = c.borderPanel.vec4();
    col[ImGuiCol_SeparatorHovered] = c.borderPanel.vec4();
    col[ImGuiCol_SeparatorActive] = c.accent.vec4();
    col[ImGuiCol_ResizeGrip] = clear;
    col[ImGuiCol_ResizeGripHovered] = clear;
    col[ImGuiCol_ResizeGripActive] = clear;
    col[ImGuiCol_InputTextCursor] = c.textPrimary.vec4();
    // Tabs are drawn by DockChrome; ImGui only provides interaction.
    col[ImGuiCol_Tab] = clear;
    col[ImGuiCol_TabHovered] = clear;
    col[ImGuiCol_TabSelected] = clear;
    col[ImGuiCol_TabSelectedOverline] = clear;
    col[ImGuiCol_TabDimmed] = clear;
    col[ImGuiCol_TabDimmedSelected] = clear;
    col[ImGuiCol_TabDimmedSelectedOverline] = clear;
    col[ImGuiCol_DockingPreview] = c.accent.withAlpha(0.35f).vec4();
    col[ImGuiCol_DockingEmptyBg] = clear;
    col[ImGuiCol_TableHeaderBg] = c.bgTabstrip.vec4();
    col[ImGuiCol_TableBorderStrong] = c.borderPanel.vec4();
    col[ImGuiCol_TableBorderLight] = c.borderPanel.vec4();
    col[ImGuiCol_TableRowBg] = clear;
    col[ImGuiCol_TableRowBgAlt] = clear;
    col[ImGuiCol_TextSelectedBg] = c.accent.withAlpha(0.35f).vec4();
    col[ImGuiCol_DragDropTarget] = c.accent.vec4();
    col[ImGuiCol_NavCursor] = c.accent.vec4();
    col[ImGuiCol_NavWindowingHighlight] = c.accent.vec4();
    col[ImGuiCol_NavWindowingDimBg] = c.bgWindow.withAlpha(0.6f).vec4();
    col[ImGuiCol_ModalWindowDimBg] = c.bgWindow.withAlpha(0.6f).vec4();
    col[ImGuiCol_PlotHistogram] = c.accent.vec4();
    col[ImGuiCol_PlotLines] = c.accent.vec4();
}

} // namespace ayana::editor
