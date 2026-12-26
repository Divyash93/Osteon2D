// The editor application: owns the document, renderer and all views (Dear ImGui, docked).
#pragma once
#include "Document.h"
#include "TimelineFilter.h"
#include "Prefs.h"
#include "RefTransform.h"
#include "Ease.h"
#include "MediaReader.h"
#include <memory>
#include <cmath>
#include <map>
#include <set>
#include "Gfx.h"
#include "Layouts.h"
#include "Splash.h"
#include "Geometry.h"
#include "Hitboxes.h"
#include "Util.h"
#include "I18n.h"
#include "Update.h"
#include "History.h"
#include "ExportJob.h"
#include "OpenList.h"
#include "Theme.h"
#include "imgui.h"

namespace osteon {

enum class Icon; // Icons.h

/** The default colours of the viewport's checkerboard (0 or 1) in the Dark or Light theme. */
inline Color themeCanvas(bool light, int i) {
    const unsigned c = light ? (i ? theme::kCanvasLightB : theme::kCanvasLightA) : (i ? theme::kCanvasB : theme::kCanvasA);
    return Color(((c >> 16) & 0xFF) / 255.0f, ((c >> 8) & 0xFF) / 255.0f, (c & 0xFF) / 255.0f, 1);
}

/** The colour of the i-th bone bound to a mesh in the Weights view; the viewport uses the same one for that bone. */
inline ImU32 weightPaletteColor(size_t i) {
    static const ImU32 palette[] = {IM_COL32(236, 84, 84, 255),  IM_COL32(84, 204, 110, 255), IM_COL32(84, 148, 244, 255), IM_COL32(244, 202, 64, 255),
                                    IM_COL32(196, 118, 236, 255), IM_COL32(84, 214, 214, 255), IM_COL32(244, 146, 64, 255), IM_COL32(160, 224, 96, 255),
                                    IM_COL32(240, 120, 176, 255), IM_COL32(132, 132, 244, 255), IM_COL32(200, 170, 120, 255), IM_COL32(150, 200, 200, 255)};
    return palette[i % (sizeof palette / sizeof palette[0])];
}

/** A double click with the left button, unless Settings > Behavior turned those shortcuts off. */
inline bool doubleClicked() { return gPrefs.doubleClick && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left); }

/** Applies the Dark or Light user interface theme (see Settings > Theme). */
void applyUiTheme(float scale, bool light);

/** The smallest a panel may get, docked or floating, before the display scale: narrower than this nothing in it can be read. */
constexpr float kPanelMinW = 270, kPanelMinH = 120;
/** Call before Begin() of a floating panel (docked panels are kept at this size by Editor::keepDockSizes). */
inline void minPanelSize(float u, float w = kPanelMinW, float h = kPanelMinH) { ImGui::SetNextWindowSizeConstraints(ImVec2(w * u, h * u), ImVec2(1e9f, 1e9f)); }
/** SameLine() only when the next item, `w` wide, still fits on the line; otherwise it goes to the next line. */
inline void sameLineIfFits(float w) {
    const float right = ImGui::GetWindowPos().x + ImGui::GetContentRegionMax().x;
    if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + w <= right) ImGui::SameLine();
}
/** Pan and zoom of a preview, on top of its automatic framing (zoom 1, no offset). */
struct PreviewCam { float x = 0, y = 0, zoom = 1; };

inline constexpr float kMinZoom = 0.01f, kMaxZoom = 64; // the viewport

struct Editor {
    HWND hwnd = nullptr;
    Gfx gfx;
    Document doc;
    RenderTarget viewRT, previewRT, exportRT;

    // Viewport camera (world units, y-up).
    float camX = 0, camY = 0, zoom = 1;
    bool fitRequested = true;
    ImVec2 vpOrigin, vpSize;
    bool vpHovered = false;

    // View options (toolbar "Bones / Images / Others" grid and Options).
    bool showBones = true, showImages = true, showOthers = true;
    bool selectBones = true, selectImages = true, selectOthers = true;
    bool showBoneNames = false, showImageNames = false, showOtherNames = false;
    bool showRulers = false, showAxes = true; // rulers are off until switched on (Views > Rulers)
    bool ghosting = false;
    int ghostFrames = 3, ghostStep = 2;
    float ghostAlpha = 0.35f;
    bool ghostAtKeys = false;            // ghosts at the neighbouring keys instead of every few frames
    int ghostSides = 0;                  // 0 before and after, 1 before only, 2 after only
    Color ghostBefore{0.55f, 0.75f, 1, 1}, ghostAfter{1, 0.65f, 0.55f, 1};
    void ghostMenu();
    // Reference layers (View pictures, image sequences and videos to animate over), animation layers and the audio track.
    bool showReferences = false, showAnimLayers = false, showPoses = false;
    struct RefView {
        VideoReader video;
        bool videoTried = false;
        std::vector<uint8_t> frame;
        ID3D11ShaderResourceView* srv = nullptr;
        std::vector<std::string> sequence;
        int w = 0, h = 0; // the picture last shown, in pixels
        std::string error;
        ~RefView() { if (srv) srv->Release(); }
    };
    std::map<std::string, std::unique_ptr<RefView>> refViews; // by kind + path
    int refSelected = -1;
    RefView& refView(const Document::ReferenceLayer& r);
    void referencesWindow();
    void drawReferences(bool front);
    /** Draws the visible reference layers (behind or in front of the character) as they are `now` seconds into the animation. */
    void drawReferencesAt(bool front, float now);
    /** A reference layer's texture and world corners (as Gfx::drawImage takes them) at `now`; false when it has no picture there. */
    bool referenceQuad(const Document::ReferenceLayer& r, float now, ID3D11ShaderResourceView*& srv, float world[8]);
    void addReference(Document::ReferenceLayer::Kind kind);
    /** Centred in the view, upright, in its own proportions and small enough to fit: how a new layer starts. */
    void placeReference(Document::ReferenceLayer& r);
    // The transform box of the selected reference layer (RefTransform.h): on while its tick box is on and the window is open.
    bool refTransform = false;
    struct RefDrag {
        RefHandle part; // what is held; None: no drag
        Document::ReferenceLayer start;
        Document::Extras before;
        Vec2 from;
        int layer = -1;
    } refDrag;
    Document::ReferenceLayer* transformedReference(float& w, float& h);
    RefHandle refHandleAt(const Document::ReferenceLayer& r, float w, float h, ImVec2 mouse);
    void drawReferenceBox(ImDrawList* dl);
    bool referenceBoxInput(); // true: the mouse belongs to the box
    void cancelReferenceDrag();
    void layersWindow();
    void poseLibraryWindow();
    char poseName[64] = "";      // Pose Library: the name of the next pose, and while renaming one
    char poseRename[64] = "";
    float poseAmount = 1;
    bool poseSelectedOnly = false;
    char bakeName[64] = "";
    std::string bakeFor; // the animation bakeName was suggested for
    // One undo step per gesture for the layers, references, audio track and root motion settings: call extrasEdited right
    // after a change, with what was there before; the step closes when the control is let go.
    bool extrasEditOpen = false;
    unsigned int extrasEditItem = 0;
    void extrasEdited(const char* label, const Document::Extras& before);
    void finishExtrasEdit();
    std::string waveformPath, waveformError;
    AudioSummary waveform;
    const AudioSummary* currentWaveform();
    void audioPopup();
    void chooseAudioTrack();
    bool trackOn = false;
    float trackLast = 0;
    int trackAnim = -1;
    void audioTrackTick(float newTime);                    // the quick onion skin settings (right-click on the ghosting button)
    bool autoKeyDefault = false;              // Auto Key state for new and opened projects (Settings > User interface)
    int toolPanelSize = 2;                     // 1 small, 2 medium, 3 large: the floating toolbar (Settings > User interface)
    int panelOpacity = 80;                     // percent: the floating toolbar's background (Settings > User interface)

    // Panels (View menu).
    bool showTree = true, showProps = true, showDopesheet = true, showGraph = true, showAnimations = true, showSkins = false;
    bool showPreview = false, showMetrics = false, showOutline = false, showMeshTools = false, showWeights = false, showProblems = false;
    bool showColor = false, showEvents = false, showPlayback = true;
    // Dialogs.
    bool showExport = false, showPacker = false, showUnpacker = false, showSettings = false, showAbout = false, showHotkeys = false;
    bool showAutoRig = false;      // Edit > Auto Rig (also opens after Import PSD)
    AutoRigOptions autoRigOptions;
    bool showMotionLibrary = false; // Animation > Motion Library
    MotionOptions motionOptions;
    std::vector<std::string> motionPicked{"idle", "walk"};
    bool resetLayout = true;

    // Mesh editing (Mesh Tools view).
    enum class MeshMode { Off, Modify, Create, Delete, New } meshMode = MeshMode::Off;
    std::vector<int> meshSelection;
    bool meshTriangles = true; // Edit Mesh "Triangles": draw the triangle wireframe
    // Mesh display colours (Mesh Tools): dots, the selected dots, the triangle lines and the hull edges. Saved between sessions.
    ImVec4 meshDotColor{1.0f, 1.0f, 1.0f, 0.90f}, meshSelColor{1.0f, 0.78f, 0.16f, 1.0f}, meshTriColor{1.0f, 1.0f, 1.0f, 0.47f}, meshHullColor{0.27f, 0.82f, 0.92f, 1.0f};
    void resetMeshColors() { meshDotColor = {1.0f, 1.0f, 1.0f, 0.90f}; meshSelColor = {1.0f, 0.78f, 0.16f, 1.0f}; meshTriColor = {1.0f, 1.0f, 1.0f, 0.47f}; meshHullColor = {0.27f, 0.82f, 0.92f, 1.0f}; }
    bool meshDim = false, meshIsolate = false; // Edit Mesh "Dim" (dim the image) and "Isolate" (hide other attachments)
    TraceOptions trace;                        // Trace settings: Detail, Concavity, Refinement, Alpha threshold, Padding
    int pendingWeightOp = 0;                   // Generate/Reset/Trace/New/Grid waiting for Remove weights (1..5)
    bool meshSoft = false;                     // Soft move: vertices near the dragged ones follow (Shift turns it on for one drag)
    float meshSoftRadius = 30;                 // its radius, in percent of the mesh's longer side
    float softRadiusWorld(const std::vector<float>& world) const;
    std::vector<float> softFactors(const std::vector<float>& world, const std::vector<int>& selected) const; // 0..1 per vertex
    int gridColumns = 4, gridRows = 4;         // Grid: cells across and down
    bool gridKeepOutline = false;
    std::vector<float> gridVerts;              // the last grid made: while the mesh still is that grid, the sliders update it
    std::vector<std::vector<float>> traceVerts; // the last traces: while the mesh still is one of them (also after undo), the sliders re-trace it
    bool meshGesture = false;                  // a Trace or Grid slider is being moved: its changes are one undo step
    struct { unsigned image = 0; int alpha = -1; std::vector<float> outline; } traceSource; // the pixels' edge, kept while tracing
    std::string newHullOn;                     // the mesh the hull is being placed on ("slot/attachment")
    std::vector<std::vector<Vec2>> hullUndo, hullRedo; // New: the hull before / after each point placed, moved or deleted
    struct { std::vector<std::vector<Vec2>> steps; std::vector<Vec2> hull; size_t depth = 0; } closedHull; // the hull New closed last, so undo opens it again
    void settlePose() { if (doc.sk.needsRebuild(doc.data)) { doc.validateSelection(); doc.updatePose(); } } // after a menu or panel added or removed something
    void hullStep();                           // call before newHull changes
    void undo();                               // Ctrl+Z: the last hull point while New is on, otherwise the project's last step
    void redo();
    bool canUndo() const { return meshMode == MeshMode::New || doc.canUndo(); }
    bool canRedo() const { return (meshMode == MeshMode::New && !hullRedo.empty()) || doc.canRedo(); }
    std::vector<Vec2> newHull;                 // New: hull vertices placed so far (local to the slot's bone)
    void meshBeginNew();
    void meshFinishNew(bool apply);

    // Weights tool (Spine's Weights view).
    std::set<int> weightBones;          // bones selected in the Bones list: what the brush and the Weight slider change
    int weightBone = -1;                // the one most recently selected of them
    bool weightBrush = false;           // Brush mode; false = Direct mode
    enum class WeightMode { Add, Remove, Replace } weightMode = WeightMode::Add;
    float brushSize = 80, brushStrength = 1.0f, brushFeather = 60; // feather in percent of the size
    float weightValue = 100;            // Direct mode "Weight" slider, percent
    bool showPies = true, showOverlay = false, showSelectedOnly = false, showHeat = false; // display options
    Tool lastTransformTool = Tool::Rotate; // where a double click on empty space returns to
    bool bindMode = false;              // Bind: click bones to bind them to the selected mesh
    std::vector<int> bindPending;       // the bones clicked so far in Bind mode
    float pruneThreshold = 5;           // percent
    int pruneMaxBones = 4;
    std::set<std::string> weightLocks;  // "slot/attachment/bone" of locked bones
    std::vector<std::vector<std::pair<int, float>>> weightClipboard; // Ctrl+C on selected vertices
    std::vector<int> lockedBonesFor(int slot, const Attachment& mesh) const;
    double weightsNoticeUntil = 0;      // while ImGui time is below this, the viewport tells the user to leave Weights first
    Tool prevFrameTool = Tool::Rotate;
    void applyWeights();                // done with the weights: finishes Bind, leaves the Weights view for the transform tools
    void finishBind();                  // applies the bones clicked in Bind mode

    // Viewport interaction state.
    struct Drag {
        bool active = false, moved = false;
        int kind = 0; // 0 none, 1 tool, 2 pan, 3 box select, 4 create bone, 5 mesh vertex, 6 weights brush
        ImVec2 startScreen;
        Vec2 startWorld, lastWorld;
        std::vector<int> bones;
        std::vector<Document::LocalPose> startPose;
        std::vector<Vec2> startWorldPos;
        std::vector<float> startAngles;
        Sel attachment; // when dragging an attachment
        Attachment startAtt;
        int createParent = -1;
        std::string createImage; // Create tool, Ctrl held: the slot under the press
        int handle = 0; // gizmo handle grabbed: 1 = X axis, 2 = Y axis, 3 = center/ring, 0 = free drag
        Vec2 axX{1, 0}, axY{0, 1};
        Vec2 pivot{0, 0}; // centre of a multi-object group: Rotate and Scale turn about it
        double startTime = 0; // when the press began (the weights brush waits a moment so a plain click can select a vertex)
        std::vector<int> adjustVertices, adjustBones;       // Direct weights drag: what is being adjusted
        std::vector<float> adjustBase;                      // and the weights they had when the drag began
        bool deformCaptured = false;
        int newPoint = -1; // New mode: the hull vertex being dragged
        bool hullMoved = false; // ... and it has its undo step
        int pathVertex = -1;       // Path editing: the vertex (handle in, point, handle out) being dragged
        bool pathMirror = false;   // its opposite handle follows, mirrored
        bool editMeshMove = false;                        // the drag started inside Edit Mesh: Modify keeps the image fixed
        bool uvFitted = false, uvFitOk = false;           // Modify (Setup): how the image maps onto the mesh, from the drag start
        double worldToUvX[3] = {}, worldToUvY[3] = {}, uvToWorldX[3] = {}, uvToWorldY[3] = {};
        std::vector<float> startWorld0;                   // the vertices' world positions when the drag began
        std::vector<float> deformBase;
        int grabbed = -1;                                 // the mesh vertex under the mouse when the drag began
        Tool tool = Tool::Rotate;                         // the tool of a kind 1 drag: the active one, or Translate with Alt
        bool middle = false;                              // a selection box drawn with the middle button
        bool shiftClick = false;                          // Shift was down: a click adds / removes the vertex, a drag moves softly
        std::vector<float> softWorld;                     // every vertex's world position at the start, for the soft radius
    } drag;
    bool pickParent = false; // "Set Parent" (P): next bone click becomes the parent
    int pickConstraint = 0;  // New > IK (1) / Transform (2) Constraint: next bone click becomes the target
    bool picking() const { return pickParent || pickConstraint != 0; } // either way the hovered bone is highlighted

    // Hover feedback (what the mouse is over) and gizmo state.
    int hoverBone = -1, hoverSlot = -1, hoverHandle = 0;
    // Create tool: the slots Ctrl+click picked, by name; the next bone takes them. Emptied when the tool is left.
    std::vector<std::string> createPicks;
    float toolbarTop = 0;
    bool showStartHints = true;   // Settings > General; the x on a hint turns them off
    int lastSlotClick = -1;       // Animate mode selects the bone of a clicked image; this is the image's slot
    bool lineBonesAll = false;    // the "Lines" toggle in the viewport toolbar: every bone is drawn as a plain line
    bool showBoxes = false;       // the "Boxes" toggle in the viewport toolbar: hitboxes / hurtboxes / pushboxes drawn filled in their colour
    // Settings > User interface > Bone color: bones still at the default grey are drawn in this colour (display only;
    // a bone given its own colour keeps it, and exported files are unchanged).
    Color boneDefaultColor{0x98 / 255.0f, 0x98 / 255.0f, 0x98 / 255.0f, 1};
    Color boneDrawColor(const Color& c) const {
        const float g = 0x98 / 255.0f, e = 0.6f / 255.0f;
        bool isDefault = std::fabs(c.r - g) < e && std::fabs(c.g - g) < e && std::fabs(c.b - g) < e && std::fabs(c.a - 1) < e;
        return isDefault ? boneDefaultColor : c;
    }
    bool toolbarLocked = true;    // the toolbar panels move only when unlocked (the lock button)
    // The tool panels lie in a row along the bottom, or stacked at the left or right side (Settings). Each of the two keeps its own places.
    bool toolsStacked() const { return toolsSide() != 1; }
    int toolsSide() const { return doc.mode == Mode::Setup ? gPrefs.toolbarSetup : gPrefs.toolbarAnimate; } // 0 left, 1 a row, 2 right
    float toolsLeft = 0, toolsRight = 0; // how much of the viewport's sides a stack covers
    bool tbCustom[2] = {};           // [stacked] the panels were moved by hand: otherwise they follow their default places
    bool resetToolbarPanels = false; // Reset Layout also puts the toolbar panels back
    ImVec2 tbPos[2][5]; // [stacked] the toolbar panels, from the viewport's corner; the fifth is only in the stack
    struct GizmoTarget { bool valid = false; Vec2 origin; Vec2 x{1, 0}, y{0, 1}; float restX = 0, restY = 90; bool leans = false; }; // rest: where the axes point without their shear
    GizmoTarget gizmoTarget();
    int gizmoHit(ImVec2 mouse);
    void drawGizmo(ImDrawList* dl);
    void drawHover(ImDrawList* dl);
    void drawImageOutlines(); // white round the hovered image, blue round the selected ones
    bool slotSelected(int slot);
    void drawHoverChip(ImDrawList* dl);

    // Timeline view state.
    float tlZoom = 12;     // pixels per frame
    float tlScroll = 0;    // first visible frame
    float tlRowScroll = 0; // first visible row, in pixels (dopesheet)
    struct KeyRef { int timeline; int key; bool operator==(const KeyRef& o) const { return timeline == o.timeline && key == o.key; } };
    std::vector<KeyRef> selKeys;
    std::vector<std::pair<Timeline, std::vector<float>>> keyClipboard; // copied keys (relative times)
    std::set<std::string> collapsedGroups; // dopesheet group headers that are folded
    // Dopesheet toolbar, as on Spine's Dopesheet page.
    bool dopeLocked = false;            // Lock: the rows stay on the bones and slots that were selected when it was switched on
    std::vector<int> lockBones, lockSlots;
    bool dopeSync = false;              // Sync: rows follow the curves the Graph shows; Lock and Filter are hidden
    std::set<int> dopeFilters;          // Filter: the kinds of rows shown (see DopeFilter), empty = all
    bool dopeFiltersOff = false;        // right-click on the Filter button switches the filters off and on
    bool dopeOffset = false;            // Offset: dragging a key also moves the keys after it
    float simplifyTolerance = 1;         // Simplify keys: allowed error (x the base: half a degree, half a pixel...)
    int simplifyScope = 2;               // 0 rows of the selected keys, 1 rows shown, 2 the whole animation
    void simplifyKeysPopup();
    int mirrorWhat = 0;                  // Mirror: 0 the pose at this frame, 1 a mirrored copy of the animation, 2 the animation in place
    bool mirrorFlip = false, mirrorSelected = false;
    void mirrorPopup();
    std::vector<EasePreset> userEases;   // saved in ease_presets.json in the settings folder
    bool userEasesLoaded = false;
    char easeName[64] = "";
    void easePopup();
    void applyEaseToSelection(const EasePreset& e);
    bool loopSmooth = true;
    int loopScope = 0;                   // 0 every row, 1 rows of the selected keys
    int loopOffsetFrames = 3;
    void loopPopup();
    bool dopeAdjust = false;            // Adjust: a transform tool shifts all the selected keys by the same amount
    bool dopeShowToolbar = true, dopeShowRows = true; // view settings
    void dopeFilterMenu(); // the grid of row kinds behind the Filter button
    bool dopeFilterAllows(const Timeline& t) const;
    float graphZoomY = 1, graphPanY = 0;
    int graphChannel = -1; // timeline index shown in the graph (-1 = selection)

    // Preview view.
    AnimationState previewState;
    Skeleton previewSk;
    int previewAnim = -1;
    float previewMix = 0.2f, previewSpeed = 1;
    bool previewLoop = true;

    // Settings.
    float uiScale = 1;         // everything in the UI is sized by this: the display scale times Settings > UI scale
    float displayScale = 1;    // what Windows uses for this monitor
    int uiPercent = 100;       // Settings > User interface > UI scale
    void syncUiScale();        // applies a change of either, between frames
    Color bgA = themeCanvas(false, 0), bgB = themeCanvas(false, 1); // the viewport's checkerboard

    std::string status;
    double statusUntil = 0;
    std::string renameBuffer;
    bool renaming = false;
    void newAnimation(); // creates an animation, switches to Animate mode and asks for its name
    std::string pendingOpen; // file dropped / passed on command line
    std::vector<std::string> pendingImages; // several image files dropped at once

    // Main loop.
    void init();
    /** Called before ImGui::NewFrame: swaps dock layouts when the mode changed (Spine keeps one per mode). */
    void beforeNewFrame();
    Mode layoutMode = Mode::Setup;
    int settleFrames = 0; // frames still needed until a layout that was just loaded is complete
    /** The panels are between two layouts: this frame is not shown, the previous picture stays on screen. */
    /** Something moves on its own, so every frame is drawn. Otherwise the window rests until the mouse or a key wakes it. */
    bool animating() const {
        return gliding() || tipWaiting || scrollGoalWindow || doc.playing || exportJob.running() || layoutSettling() || slideNode || splash.active() || drag.active || showPreview || showStateMachine || ragTest ||
               !pendingOpen.empty() || !pendingImages.empty() || ImGui::IsAnyMouseDown();
    }
    bool layoutSettling() const { return settleFrames > 0 || doc.mode != layoutMode; }
    std::string layoutIni[2];
    struct PanelVis { bool dopesheet, graph, animations, preview; } panelVis[2] = {{false, false, false, false}, {true, true, true, false}};
    std::string layoutFile(Mode m) const;
    void frame(float dt);
    void shutdown();

    // Auto-save and crash recovery: a copy of unsaved work is written every few seconds to
    // %APPDATA%/Osteon/recovery; a normal exit deletes it, so finding one at start means Osteon did not close properly.
    bool autosaveEnabled = true;
    int autosaveSeconds = 30;
    double lastAutosave = 0;
    bool autosaveNow();        // writes the recovery copy (only when there are unsaved changes)
    // Hotkey remapping: the editor's logical shortcut key -> the key that triggers it now.
    std::map<ImGuiKey, ImGuiKey> keyRemap;
    bool keyPressedMapped(ImGuiKey logical, bool repeat = false) const;
    void loadKeyRemap();
    void saveKeyRemap() const;
    // The custom title bar (Header.cpp): logo, menus, toolbar icons and the window buttons in one dark bar.
    float headerHeight = 0;                    // pixels; the area above it drags the window
    std::vector<RECT> headerHot;               // interactive parts of the bar (client pixels): they are not drag areas
    void* headerLogo = nullptr;                // texture of the app icon
    bool headerMenu(const char* name);
    bool headerIcon(const char* id, Icon icon, const char* tooltip);
    void headerSeparator();
    void headerMenuEnd();                      // closes a menu opened with headerMenu
    void headerMarkHot();
    void headerWindowButtons();
    void headerPanelsAway(float right); // the button that puts all panels away, and the icons of those that are
    void hidePanels();
    void showHiddenPanels();
    void tickHiddenPanels();
    std::vector<std::pair<const char*, bool*>> hiddenPanels; // put away with the header button; empty: none
    std::vector<const char*> panelsInFront; // which tabs were in front when they were put away
    int frontIn = 0;                        // frames until those tabs come to the front again
    bool panelsAwayIn[2] = {};              // whether Setup and Animate have their panels put away
    bool hideAgain = false;                 // a mode with its panels put away has just been opened
    float hiddenPop = 0;                    // how far the icons have popped up, 0 to 1
    float headerRight = 0;                  // where the buttons at the right of the header begin
    void headerViewsMenu(); // the Views button left of the window buttons: opens and closes the panels
    bool headerInteractiveAt(int x, int y) const;
    // Right-click menu on bones and images, and the delete confirmation (ObjectMenu.cpp).
    int objMenuTarget = 0;                     // 1 bone, 2 image, 0 empty space
    int delState = 0;                          // 0 none, 1 open it, 2 showing
    Document::DeleteInfo delInfo;
    int delBonesAlso = 0, delSlotsAlso = 0;
    void openObjectMenu(ImVec2 mouse);
    void objectContextMenu();
    void requestDelete();                      // deletes the selection, asking first when parented objects go with it
    void deleteDialog();
    bool showLayouts = false;
    void layoutsDialog();
    SavedLayout captureLayout() const;
    void applyLayout(const SavedLayout& l);
    SplashScreen splash; // shown once at start-up (Settings > General can turn it off)
    // The Home window (Home.cpp): recent projects and links, shown after the splash.
    struct HomeItem { std::string path, name, ext; bool exists = false; long long age = -1; void* thumb = nullptr; int thumbW = 0, thumbH = 0; };
    bool showHome = false, homeOnStart = true, homeDirty = true, homeGrid = true;
    UpdateChecker updates;          // asks GitHub for a newer release in the background
    bool checkUpdates = true;       // Settings > General: check once at start-up
    bool updateManual = false;      // Help > Check for updates: report the answer in the status bar
    int historyKeep = 10;           // Settings > Files: copies kept per project after each save (0 = off)
    bool showHistory = false;       // File > Project History
    std::vector<HistoryEntry> historyItems;
    int historySel = -1;
    void historyDialog();
    void openHistory();
    void snapshotHistory(const std::string& path);
    // File > Open Project (OpenDialog.cpp): recent projects and folders, the starred ones first.
    OpenList openList;
    std::vector<OpenEntry> openFiles, openFolders;
    int openState = 0;              // 1 about to open, 2 open
    int openPick = 0;               // the entry Enter opens, counted through both lists
    float openShown = 0;            // how far it has faded in
    bool openFocus = false, openedProject = false;
    bool openMenuShown = false;     // the menu of a row was open in the last frame: Esc closes only that
    char openFilter[512] = "";
    void openProjectDialog();
    void refreshOpenDialog();
    void saveOpenList() const;
    void openChosen(const std::string& path);
    void* projectIcon = nullptr;    // the picture Windows shows on .ost files
    void loadProjectIcon();
    double homeOpenedAt = -1;
    char homeFilter[96] = "";
    std::vector<HomeItem> homeItems;
    void homeWindow();
    void refreshHome();
    void openHome();
    void releaseHomeThumbs();
    /** The graphics card was reset (driver update, sleep, a GPU crash): every texture and buffer made on the old device
     *  is dropped, then remade on the new one. The project lives in normal memory and is not touched. */
    void releaseGpu();
    bool restoreGpu(ID3D11Device* device, ID3D11DeviceContext* ctx);
    void saveThumbnail(const std::string& projectPath); // a preview of the setup pose for the Home window
    int dopeRowHeight = 23, treeIndent = 14; // Settings > User interface / Dopesheet
    int gizmoSize = 2;           // Settings > User interface > Transform control size: 1 (smallest) .. 4 (largest), 2 = default
    float gizmoScale() const { static const float k[4] = {0.7f, 1.0f, 1.35f, 1.7f}; return k[std::max(1, std::min(4, gizmoSize)) - 1]; }
    void loadSettingsFile();
    void saveSettingsFile() const;
    void applyTreeIndent();
    bool audioEnabled = true, wasPlaying = false; // play event audio during playback
    void autosaveTick();       // called every frame
    void clearAutosave();
    struct Recovery { bool pending = false; std::string original, when; } recovery;
    void checkRecovery();      // at start: is there a recovery copy from an earlier run?
    void recoveryDialog();
    /** After a crash (crash.log in the app data folder): offers to report it as a GitHub issue, filled in with the
     *  version, Windows version and the crash location, or to show the crash files. Nothing is sent by itself: the
     *  issue opens in the browser for the user to read and submit. */
    struct CrashReport { bool pending = false; std::string log; } crashReport;
    void checkCrashReport();
    void crashReportDialog();     // asks whether to restore it
    bool confirmDiscard();
    void setStatus(const std::string& s, double seconds = 4);
    void openPath(const std::string& path);

    // Commands.
    void cmdNew();
    void cmdOpen();
    bool cmdSave();
    bool cmdSaveAs();
    void cmdImportImagesFolder();
    void cmdImportData();
    void cmdImportPsd();
    void importLayeredFile(const std::string& path); // PSD, Aseprite, Krita, OpenRaster
    void reloadLayeredSources(bool all);             // all: every linked file; otherwise only the ones changed on disk
    void layeredWatchTick();                         // looks for changed linked files about once a second
    bool watchLayered = true;                        // reload linked PSD / Aseprite / Krita files when they are saved
    double lastLayeredCheck = 0;
    std::vector<int64_t> layeredSeen;                // the stamp each linked file had at the previous check
    void cmdImportImages(bool multiple); // File > Import Image / Import Images
    void zoomToFit(bool glide = true);
    void preloadImages();   // those the skeleton shows now
    bool wholeInView(ImVec2 size) const; // the figure is, in a view of this size and above the tool panels
    float roomAboveTools(float height) const;
    void roomBesideTools(float width, float& left, float& right) const;
    void zoomToSelection(); // the selected bones and images; everything when nothing is selected
    void showInView(float x0, float y0, float x1, float y1, bool glide);
    static bool panKeyHeld() { return ImGui::IsKeyDown(ImGuiKey_Space) || ImGui::IsKeyDown(ImGuiKey_J); } // + left drag moves the view
    bool spaceTap = false; // Space is down and has not moved the view: letting go deselects
    void zoom100();
    // Zooming and scrolling glide to where the wheel sent them instead of jumping there.
    struct Glide {
        float left = 0;
        void add(float d) { left += d; }
        float take(float dt, float snap) { // the part to move this frame
            const float d = !gPrefs.smoothScroll || std::fabs(left) <= snap ? left : left * (1 - std::exp(-20 * std::min(dt, 1 / 30.0f)));
            left -= d;
            return d;
        }
    };
    Glide glideZoom, glideFrames, glideFrameZoom, glideRows; // (the zooms in log units)
    ImVec2 glideAt;           // glideZoom: the point on the screen that stays put
    float glideFrameAt = 0;   // glideFrameZoom: the same, across the timeline
    bool glideInGraph = false; // the timeline glides belong to the graph, not to the dopesheet
    double glideEnd = 0;      // whatever is left then is dropped (its panel was closed)
    struct { bool active = false; float x = 0, y = 0, zoom = 1; } viewTo; // Zoom to fit, 100%
    bool gliding() const { return viewTo.active || glideZoom.left != 0 || glideFrames.left != 0 || glideFrameZoom.left != 0 || glideRows.left != 0 || flinging(); }
    ImVec2 fling{0, 0};       // the canvas goes on moving after a fast pan (pixels a second)
    bool flinging() const { return fling.x != 0 || fling.y != 0; }
    void stopGlides() { fling = ImVec2(0, 0); glideZoom = glideFrames = glideFrameZoom = glideRows = Glide(); viewTo.active = false; }
    void wheelZoom(float steps, ImVec2 at);
    unsigned scrollGoalWindow = 0; // the panel that is gliding to where the wheel sent it
    float scrollGoal = 0;
    void smoothPanelScroll();
    bool tipActive = false, tipWaiting = false, tipNow = false; // a tooltip is there; it waits for its delay; F1 asked for it
    double tipSince = 0, tipSeen = -1;
    void tickTooltips();       // after everything is drawn: hides the tooltips that should not show (yet)
    RenderTarget pixelRT;      // Settings > Viewport > Pixel grid: the figure at one pixel per unit
    void stepView();
    void timelineWheel(bool graph, bool zoomFrames, bool rows, float rowStep);
    void stepTimeline(bool graph, float frameZeroX);
    bool pixelNear(int slot, const Attachment& a, const std::vector<float>& world, Vec2 at);

    // Views (implemented across Viewport.cpp, Panels.cpp, Timeline.cpp, Dialogs.cpp).
    void dockLayout(unsigned dockId);
    void menuBar();
    void shortcuts();
    bool dopesheetFocused = false; // the dopesheet had keyboard focus last frame: Ctrl+A there selects keys, not bones and slots
    void viewport();
    int graphDrag = 0; // above 0 while keys are dragged in the graph; it falls to 0 when the graph is no longer drawn
    void dropStaleHover(); // the hovered bone or image may be gone: deleted, undone, or another project was opened
    void viewportToolbar();
    void startHints();               // a new project: how to add images, then bones
    void cmdImportImageFiles(const std::vector<std::string>& files);
    void swapImage(int dir);         // Page Down / Page Up: next / previous image of the same folder
    void viewportToolbarImpl();
    void drawOverlay(ImDrawList* dl);
    void viewportInput();
    void treeView();
    void propertiesView();
    void animationsView();
    void skinsView();
    void eventsView();
    enum class DopeTools { View, Key, Edit, Curve, Animation, Move, NewKeys }; // the groups of tools in the dopesheet bar
    float dopesheetToolWidth(DopeTools group, float h) const;
    void dopesheetTools(DopeTools group, float h);
    void dopesheetView();
    void graphView();
    void playbackBar();
    void previewView(float dt);
    void metricsView();
    void outlineView();
    void problemsView();
    void meshToolsView();
    void weightsView();
    void exportDialog();
    void packerDialog();
    void autoRigDialog();
    bool showRigTemplate = false, showMirrorBones = false;
    int rigTemplateIx = 0;
    bool rigLegIk = true, rigArmIk = false, rigFitArt = true;
    float rigHeight = 400;
    Document::MirrorBonesOptions mirrorBonesOpt;
    void rigTemplateDialog();
    // Window > State Machine (StateMachineWindow.cpp)
    bool showStateMachine = false, smPlaying = false, smPlayTransition = false, smGhosts = false;
    bool smLinking = false, smSelAny = false, smPanning = false, smGraphFocused = false;
    int smSelState = -1, smSelTrans = -1, smLastSelTrans = -1, smLinkFrom = -2, smDragNode = -2, smCtxNode = -2;
    float smBlendT = 0, smFromTime = 0, smPanX = 0, smPanY = 0, smCtxX = 0, smCtxY = 0;
    float smZoom = 1;
    bool smFitPending = false; // frame every state on the next draw (the window just opened)
    bool smLinkDrag = false; // the transition being drawn is dragged out of a state's dot (else picked by a click)
    int smHoverNode = -2, smCtxTrans = -1;
    ImGuiID smEditItem = 0;   // the control whose change is being collected into one undo step
    bool smEditOpen = false;
    StateMachineRunner smRunner;
    Skeleton smGhostFrom, smGhostTo;
    void stateMachineWindow();
    // The State Machine window's own live preview: the running machine, the selected transition's crossfade, or the
    // selected (else entry) state's animation.
    Skeleton smSk;
    AnimationState smState;
    RenderTarget smRT;
    float smSpeed = 1;
    PreviewCam smCam, previewCam;
    void previewPanZoom(PreviewCam& cam, ImVec2 p0, ImVec2 size, float baseZoom); // mouse control of a preview drawn at p0
    // Panel headers and the small panels of the timeline (PanelMenus.cpp)
    std::vector<std::pair<const char*, bool*>> closablePanels();
    bool anyHiddenTabBar() const;
    void showHiddenTabBars();
    void panelHeaderMenu();
    bool timelinePopup(const char* id); // rises right above its button, over the tool panels
    void endTimelinePopup();
    float viewsPop = 0; // how far the Views list has popped open, 0 to 1
    float popupRise = 0; // how far such a popup has come up, 0 to 1
    ImGuiID popupRiseId = 0; // the one that is open
    void orderToolbarWindows(); // the viewport's tool panels stay above the viewport and below every floating window
    void redockLeftovers(); // panels the other mode's layout does not know stay docked
    enum class Redock { BesideViewport, WithProperties, Right, Forget };
    std::vector<std::pair<std::string, Redock>> redock;
    // Panels open docked: where they were docked last, or else in a column at the right of the viewport. Dragging one out floats it.
    std::vector<std::pair<const char*, bool*>> toolPanels(); // the panels the standard layout has no place for (the state machine stays a window of its own)
    void dockOnRight(const char* name);
    void dockOpenedPanels();
    void drawPanel(const bool& shown, void (Editor::*draw)()); // one opened later in the frame waits for the next
    // A panel that docks by itself slides open from the right edge of the viewport while its content fades in.
    void slidePanelOpen(const bool* shown, const char* name, bool widen);
    void tickPanelSlide(float dt);
    void endPanelSlide();
    unsigned slideNode = 0; // the dock node that is widening, if any
    const bool* slidePanel = nullptr;
    float slideTime = 1, slideWidth = 0;
    std::set<const bool*> panelsDocked;
    std::map<const bool*, float> floatHeight;
    std::set<const bool*> panelsOpen; // open when the frame began
    bool keepPanelPlaces = true;      // a layout was just loaded: its panels stay where it put them
    bool redockShowViewport = false;
    void shrinkDraggedOut();
    std::set<const bool*> widePanels; // docked panels, to notice one being dragged out
    void drawPanelEdges(); // a thin dark line around every docked panel and window, so same-coloured panels stay apart
    void keepDockSizes(); // widen docked panels that are too small to read
    std::string smShowKey; // which state animation smState plays when the machine is stopped
    void stateMachinePreview(float dt);       // poses smSk
    void stateMachinePreviewPane(float height); // draws it, with a chip saying what is shown
    /** The Blend preview's faint from and to poses (inside gfx.begin/end). */
    void stateMachineGhosts(const RenderOptions& opt);
    // File > Export to Game Engine (GameExportDialog.cpp)
    bool showGameExport = false;
    ExportJob exportJob;          // the export being written, a little in every frame
    bool exportWindow = false;    // its window: the bar, then what was exported
    float exportShown = 0;        // how full the bar is drawn
    /** Runs `work` behind the progress window; it fills in job.result. */
    void runExport(std::function<void(ExportJob&)> work);
    void exportProgressWindow(float dt);
    void gameExportDialog();
    // Root motion (RootMotionWindow.cpp): Window > Root Motion, and the travel shown in the Preview view.
    bool showRootMotion = false, rootMotionPreview = false;
    void rootMotionWindow();
    ImVec2 previewTravel(); // how far the Preview character has walked (0 with Preview travel off)
    void drawTravelGround(ImVec2 origin, ImVec2 size, float camX, float camY, float zoom);
    // Ragdoll (RagdollWindow.cpp): Window > Ragdoll, its shapes in the viewport and the live test there.
    bool showRagdoll = false, ragShapes = true, ragTest = false, ragHitting = false, ragFloorSet = false, ragWalls = true;
    static constexpr float kLimitR = 52; // radius of the joint limit arc, before the UI scale
    struct RagDrag {
        enum Kind { None, Move, Near, Far, Side, Min, Max, Floor } kind = None;
        bool moved = false;
        ImVec2 from;
        Vec2 world;
        RagdollBodyData start;
        Document::Extras before;
    } ragDrag;
    Ragdoll ragRun;
    RagdollData ragSeen;           // the settings the test runs with
    Document::RagdollTake ragTake; // what the last fall showed
    std::string ragPath, ragSel, ragListed, ragHover;  // bones of the chosen part and the one under the mouse
    int ragKind = 0;               // 0 fall, 1 one part, 2 hit
    int ragMouse = 0;              // during a fall: 0 pull and throw, 1 hit
    int ragHitBody = -1, ragAnim = -1;
    size_t ragBones = 0;
    Mode ragMode = Mode::Setup;
    Vec2 ragHitFrom;
    float ragPush[2] = {0, 0}, ragFloor = 0, ragClock = 0;
    void ragdollWindow();
    void startRagdollTest();
    void stopRagdollTest();
    void tickRagdoll(float dt);    // before the pose is computed
    void recordRagdoll();          // after it
    void drawRagdoll(ImDrawList* dl);
    bool ragdollInput();
    bool ragdollJoint(const RagdollBodyData& p, Vec2& at, float& zero, float& sign);
    std::vector<Vec2> ragdollGrips(const RagdollBodyData& p) const;
    // Hitboxes and hurtboxes (Hitboxes.cpp): Edit menu items, and the box section of Properties.
    void addBox(int bone, BoxKind kind); // adds it and turns the Boxes view on
    void hitboxMenuItems();
    void hitboxProperties(int slot, Attachment& a);
    int boxFrames[2] = {0, 2}, boxFramesSlot = -1, boxFramesAnim = -1;
    std::string boxFramesAtt;
    // File > Share Link
    bool showShareLink = false;
    ShareLinkOptions shareOpt;
    std::string shareLink, shareNote;
    void shareLinkDialog();
    void mirrorBonesDialog();
    void motionLibraryDialog();
    void drawAutoRigPreview(ImDrawList* dl); // the planned bones, while the Auto Rig dialog is open
    void unpackerDialog();
    void settingsDialog();
    void aboutDialog();
    void hotkeysDialog();

    // Helpers.
    ImVec2 toScreen(Vec2 w) const { return {vpOrigin.x + (w.x - camX) * zoom + vpSize.x / 2, vpOrigin.y + vpSize.y / 2 - (w.y - camY) * zoom}; }
    Vec2 toWorld(ImVec2 s) const { return {(s.x - vpOrigin.x - vpSize.x / 2) / zoom + camX, (vpOrigin.y + vpSize.y / 2 - s.y) / zoom + camY}; }
    RenderOptions renderOptions();
    int pickBone(ImVec2 screen);
    int pickSlot(ImVec2 screen);
    bool slotVisible(int slot) const;
    bool boneVisible(int bone) const;
    /** What one image / video export renders (ExportDialog.cpp). */
    struct ExportRender {
        int anim = -1;               // animation index, -1 = setup pose
        bool currentPose = false;    // one frame at poseTime
        float poseTime = 0;
        float fps = 30;
        float scale = 1;             // when sizeMode == 0
        int sizeMode = 0, sizePx = 100; // 1 = fit a pixel width, 2 = fit a pixel height
        int pad = 2;
        bool transparent = true;
        Color bg{0.2f, 0.2f, 0.2f, 1};
        int warmup = 1;              // physics steps before the first frame
        int frameFrom = 0, frameTo = -1; // inclusive; -1 = to the end
        float smoothing = 1;         // 0 nearest, 1 bilinear
        int supersample = 1;         // 1, 2 or 4: render larger and average down (multisample AA)
        bool drawImages = true;
        bool tightCrop = true;
        int fitW = 0, fitH = 0;      // both > 0: scale so the image fits inside this box (overrides sizeMode)
        int bgSource = 0;            // 0 none (transparent or bg), 1 the picture bgImage, 2 the reference layers (both over bg)
        std::string bgImage;
        int bgFit = 0;               // BackgroundFit: 0 fit, 1 fill, 2 stretch, 3 centre
        bool fitToReferences = false; // bgSource 2: widen the area to hold the reference layers too
        bool evenSize = false;       // round the size up to even numbers (H.264)
    };
    void renderFrames(const ExportRender& r, std::vector<std::vector<uint8_t>>& frames, int& w, int& h);
    std::vector<int> visibleTimelines();
    Attachment* selectedAttachment(int* slotOut = nullptr);
    void beginRename();
    std::string selectionName(const Sel& s) const; // of a bone, slot, animation...; empty when it has none
};

/** Small widget helpers shared by views. */
bool dragFloatEdit(Document& doc, const char* label, float* v, float speed, const char* fmt = "%.2f", const char* undoLabel = "Edit");
/** Modern slider with a typed-value box; one undo step per drag or typed edit. */
bool sliderFloatEdit(Document& doc, const char* label, float* v, float lo, float hi, const char* fmt = "%.2f", const char* undoLabel = "Edit");
bool dragFloat2Edit(Document& doc, const char* label, float* v, float speed, const char* fmt = "%.2f", const char* undoLabel = "Edit");
bool colorEdit(Document& doc, const char* label, Color& c, bool alpha = true, const char* undoLabel = "Color");
bool checkboxEdit(Document& doc, const char* label, bool* v, const char* undoLabel = "Edit");
void helpMarker(const char* text);

} // namespace osteon
