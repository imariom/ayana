#pragma once

// Lucide icon codepoints (editor/assets/fonts/lucide.ttf, v1.82.0) as UTF-8
// strings. Draw them with the icon font: see Widgets.h (icon(), iconText()).

namespace ayana::editor::icons {

inline constexpr const char* kBox = "\xee\x81\xa1";
inline constexpr const char* kArrowRight = "\xee\x81\x89";
inline constexpr const char* kGraduationCap = "\xee\x88\xb4";
inline constexpr const char* kShoppingBag = "\xee\x85\x9b";
inline constexpr const char* kHistory = "\xee\x87\xb5";
inline constexpr const char* kPackage = "\xee\x84\xa9";
inline constexpr const char* kMenu = "\xee\x84\x95";
inline constexpr const char* kPanelLeft = "\xee\x84\xaa";
inline constexpr const char* kPanelBottom = "\xee\x90\xac";
inline constexpr const char* kPanelRight = "\xee\x90\xb1";
inline constexpr const char* kCuboid = "\xee\x94\xa4";
inline constexpr const char* kNetwork = "\xee\x84\xa5";
inline constexpr const char* kMagnet = "\xee\x8a\xb5"; // U+E2B5
inline constexpr const char* kMap = "\xee\x84\x90"; // U+E110
inline constexpr const char* kX = "\xee\x86\xb2";
inline constexpr const char* kPlus = "\xee\x84\xbd";
inline constexpr const char* kEllipsisVertical = "\xee\x82\xb7";
inline constexpr const char* kGripVertical = "\xee\x83\xab";
inline constexpr const char* kFolder = "\xee\x83\x97"; // this and kFolderOpen: ui::drawIcon draws them solid (D-325)
inline constexpr const char* kFolderOpen = "\xee\x89\x87";
inline constexpr const char* kHand = "\xee\x87\x97"; // U+E1D7
inline constexpr const char* kZoomIn = "\xee\x86\xb6"; // U+E1B6
inline constexpr const char* kSearch = "\xee\x85\x91";
inline constexpr const char* kFilm = "\xee\x83\x90"; // U+E0D0
inline constexpr const char* kFlag = "\xee\x83\x91"; // U+E0D1
inline constexpr const char* kPlay = "\xee\x84\xbc";
inline constexpr const char* kPause = "\xee\x84\xae";
inline constexpr const char* kStepForward = "\xee\x8f\xaa";
inline constexpr const char* kChevronDown = "\xee\x81\xad";
inline constexpr const char* kChevronUp = "\xee\x81\xb0"; // U+E070
inline constexpr const char* kChevronLeft = "\xee\x81\xae";
inline constexpr const char* kChevronRight = "\xee\x81\xaf";
inline constexpr const char* kMaximize = "\xee\x84\x92";
inline constexpr const char* kLock = "\xee\x84\x8b";
inline constexpr const char* kLockOpen = "\xee\x84\x8c";
inline constexpr const char* kCopy = "\xee\x82\x9e";
inline constexpr const char* kPencil = "\xee\x87\xb9";         // U+E1F9
inline constexpr const char* kCornerDownLeft = "\xee\x82\xa1"; // U+E0A1: Enter
inline constexpr const char* kFolderUp = "\xee\x8c\xbd";       // U+E33D
inline constexpr const char* kCircleHelp = "\xee\x82\x82";
inline constexpr const char* kVideo = "\xee\x86\xa5";
inline constexpr const char* kSun = "\xee\x85\xb8";
inline constexpr const char* kMoon = "\xee\x84\x9e";
inline constexpr const char* kSunMoon = "\xee\x8a\xb2";
inline constexpr const char* kSettings = "\xee\x85\x94"; // U+E154 settings
inline constexpr const char* kCloud = "\xee\x82\x88";
inline constexpr const char* kMountain = "\xee\x88\xb1";
inline constexpr const char* kWaves = "\xee\x8a\x83";
inline constexpr const char* kTreePine = "\xee\x8b\xb4";
inline constexpr const char* kGamepad = "\xee\x83\x9f";
inline constexpr const char* kHexagon = "\xee\x83\xb3";
inline constexpr const char* kVolume = "\xee\x86\xaa";
inline constexpr const char* kSkull = "\xee\x88\xa1";
inline constexpr const char* kMonitor = "\xee\x84\x9d";
inline constexpr const char* kLayoutGrid = "\xee\x83\xbf";
inline constexpr const char* kList = "\xee\x84\x86";
inline constexpr const char* kUpload = "\xee\x86\x9e";
inline constexpr const char* kTerminal = "\xee\x86\x81";
inline constexpr const char* kActivity = "\xee\x80\xb8";
inline constexpr const char* kPointer = "\xee\x87\x83";
inline constexpr const char* kMove = "\xee\x84\xa1";
inline constexpr const char* kRotate = "\xee\x85\x89";
inline constexpr const char* kScale = "\xee\x8b\xac";
inline constexpr const char* kSquareDashed = "\xee\x87\x8b";
inline constexpr const char* kGitBranch = "\xee\x83\xa2";
inline constexpr const char* kMemoryStick = "\xee\x91\x85";
inline constexpr const char* kLoaderCircle = "\xee\x84\x8a";
inline constexpr const char* kHammer = "\xee\x83\xac";
inline constexpr const char* kTriangleAlert = "\xee\x86\x93";
inline constexpr const char* kCircleAlert = "\xee\x81\xb7";
inline constexpr const char* kInfo = "\xee\x83\xb9";
inline constexpr const char* kShield = "\xee\x85\x98";
inline constexpr const char* kUser = "\xee\x86\x9f";
inline constexpr const char* kCircle = "\xee\x81\xb6";
inline constexpr const char* kSquare = "\xee\x85\xa7";
inline constexpr const char* kLightbulb = "\xee\x87\x82";
inline constexpr const char* kCamera = "\xee\x81\xa4";
inline constexpr const char* kCheck = "\xee\x81\xac";
inline constexpr const char* kGrid = "\xee\x83\xa9";
inline constexpr const char* kFile = "\xee\x83\x80";
inline constexpr const char* kCaseSensitive = "\xee\x8f\x99"; // U+E3D9
inline constexpr const char* kTextSearch = "\xee\x96\xad"; // U+E5AD
inline constexpr const char* kReplace = "\xee\x8f\x9b";
inline constexpr const char* kReplaceAll = "\xee\x8f\x9c";
inline constexpr const char* kCircleX = "\xee\x82\x84";
inline constexpr const char* kWholeWord = "\xee\x8f\x9f"; // U+E3DF
inline constexpr const char* kFileCode = "\xee\x83\x83";
inline constexpr const char* kLayers = "\xee\x94\xa9";
inline constexpr const char* kSparkles = "\xee\x90\x92";
inline constexpr const char* kRotateCw = "\xee\x85\x89";

inline constexpr const char* kPaintbrush = "\xee\x8b\xa7";
inline constexpr const char* kPaintBucket = "\xee\x8b\xa6";
inline constexpr const char* kPickaxe = "\xee\x97\x86"; // U+E5C6
inline constexpr const char* kCircleDashed = "\xee\x92\xb0"; // U+E4B0
inline constexpr const char* kSprout = "\xee\x87\xab";
inline constexpr const char* kEraser = "\xee\x8a\x8f";
inline constexpr const char* kPipette = "\xee\x84\xbb";
inline constexpr const char* kEye = "\xee\x82\xba";
inline constexpr const char* kEyeOff = "\xee\x82\xbb";
inline constexpr const char* kLayers2 = "\xee\x94\xaa";
inline constexpr const char* kMinus = "\xee\x84\x9c";
inline constexpr const char* kTrash = "\xee\x86\x8e";
inline constexpr const char* kGrid2x2 = "\xee\x93\xbf";
// FileSystem panel: file types and actions.
inline constexpr const char* kFolderTree = "\xee\x8c\xbc";
inline constexpr const char* kImage = "\xee\x83\xb6";
inline constexpr const char* kBraces = "\xee\x8d\xaa";
inline constexpr const char* kCog = "\xee\x8c\x8b";
inline constexpr const char* kFileText = "\xee\x83\x8c";
inline constexpr const char* kBinary = "\xee\x87\xb2";
inline constexpr const char* kArchive = "\xee\x81\x81";
inline constexpr const char* kRefreshCw = "\xee\x85\x85";
inline constexpr const char* kExternalLink = "\xee\x82\xb9";
// Top bar (D-082).
inline constexpr const char* kSave = "\xee\x85\x8d";
inline constexpr const char* kUndo2 = "\xee\x8a\xa1";
inline constexpr const char* kRedo2 = "\xee\x8a\xa0";
// Game UI (polish phase 3).
inline constexpr const char* kType = "\xee\x86\x98";
inline constexpr const char* kTextCursorInput = "\xee\x89\xa5";
inline constexpr const char* kMousePointerClick = "\xee\x84\xa0";
inline constexpr const char* kRectangleHorizontal = "\xee\x8d\xb6";
inline constexpr const char* kLayoutTemplate = "\xee\x88\x87";
inline constexpr const char* kToggleLeft = "\xee\x86\x8b";
inline constexpr const char* kSlidersHorizontal = "\xee\x8a\x9a";
inline constexpr const char* kScrollText = "\xee\x91\x9f";
inline constexpr const char* kColumns3 = "\xee\x82\x99";
inline constexpr const char* kRows2 = "\xee\x90\xb9";
inline constexpr const char* kGauge = "\xee\x86\xbf";
inline constexpr const char* kAnchor = "\xee\x80\xbf";
inline constexpr const char* kFrame = "\xee\x8a\x91";
inline constexpr const char* kAppWindow = "\xee\x90\xa6";
inline constexpr const char* kMonitorSmartphone = "\xee\x8e\xa2";
inline constexpr const char* kAlignLeft = "\xee\x86\x85";
inline constexpr const char* kAlignCenter = "\xee\x86\x82";
inline constexpr const char* kAlignRight = "\xee\x86\x83";
inline constexpr const char* kComponent = "\xee\x8a\xad";

// First/last codepoint used, for building the icon font glyph range.
inline constexpr unsigned kFirstCodepoint = 0xe038;
inline constexpr unsigned kLastCodepoint = 0xe529;

} // namespace ayana::editor::icons
