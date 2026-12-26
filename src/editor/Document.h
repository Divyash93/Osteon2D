// Editor document: skeleton data, runtime pose, selection, modes, undo history, project I/O.
#pragma once
#include "Animation.h"
#include "StateMachine.h"
#include "AutoRig.h"
#include "Mirror.h"
#include "RigTemplates.h"
#include "MotionLibrary.h"
#include "SkeletonJson.h"
#include "LottieExport.h"
#include "WebExport.h"
#include "ShareLink.h"
#include "RootMotion.h"
#include "Ragdoll.h"
#include <deque>
#include <functional>
#include <map>
#include <optional>

namespace osteon {

enum class Mode { Setup, Animate };
enum class Tool { Pose, Weights, Create, Rotate, Translate, Scale, Shear };
enum class Axes { Local, Parent, World };
enum class SelType { None, Skeleton, Bone, Slot, Attachment, Ik, Transform, Path, Physics, Slider, Skin, Animation, Event, Image };
enum class Channel { Rotate = 1, Translate = 2, Scale = 4, Shear = 8, All = 15 };

struct Sel {
    SelType type = SelType::None;
    int index = -1;       // bone/slot/constraint/skin/animation/event index
    std::string name;     // attachment or image name
    bool operator==(const Sel& o) const { return type == o.type && index == o.index && name == o.name; }
};

struct Document {
    static inline int defaultFps = 30; // frames per second of new projects (Settings)
    static inline CurveType newKeyCurve = CurveType::Linear; // the curve new keys get (Dopesheet toolbar, Settings > Dopesheet)
    SkeletonData data;
    Skeleton sk;
    std::string projectPath; // .osteon or .json, empty = untitled
    std::string imagesDir;   // absolute images folder
    bool dirty = false;
    std::vector<std::string> warnings; // from the last import
    /** Something to fix before exporting. Errors make exports wrong or unloadable (a game engine would refuse the file
     *  or show the wrong thing); warnings are likely mistakes. */
    struct Problem { bool error = false; std::string text; };
    /** Checks the whole project: missing images, duplicate names, damaged data, weights that do not add up, bones
     *  scaled to zero, empty animations, oversized images, setup attachments missing from the skin. */
    std::vector<Problem> findProblems() const;

    Mode mode = Mode::Setup;
    Tool tool = Tool::Rotate;
    Axes axes = Axes::Local;
    bool autoKey = true;
    // Physics (see Spine's Physics Constraints page).
    bool simulate = true;       // Simulate: live physics on playback; off = scrubbing re-runs the physics from frame 0
    bool deterministic = false; // Deterministic: scrubbing always re-runs the physics from frame 0
    bool simInvalid = false;    // set when a physics setting changes, so a stopped pose is re-simulated
    float simTime = -1;
    int simAnim = -2;
    /** Keys a physics property at the current frame; target = constraint index, or -1 for the global row. */
    void keyPhysics(TimelineType type, int target, float value);
    /** Keys a reset (restart of the simulation) at the current frame. */
    void keyPhysicsReset(int target);
    /** True when the animation has a key for this physics property at the current frame. */
    bool hasPhysicsKey(TimelineType type, int target) const;
    /** Reset (one constraint) or Reset All (-1): restarts the simulation now; keyed too when Auto Key is on in Animate mode. */
    void resetPhysics(int target);
    /** Adjust (dopesheet): while on, a bone edit in Animate mode shifts the keys in adjustKeys (timeline, key) by the same amount instead of keying. */
    bool adjust = false;
    std::vector<std::pair<int, int>> adjustKeys;
    bool boneCompensation = false, imageCompensation = false;
    int skin = 0;
    int animation = -1;
    float time = 0;     // seconds
    bool playing = false, playBackward = false, loop = true;
    float speed = 1;
    float loopStart = -1, loopEnd = -1; // seconds, -1 = whole animation

    std::vector<Sel> selection;

    // Unkeyed edits made in Animate mode with auto-key off (shown until keyed or time changes).
    struct Pending { int channels = 0; float rotation = 0, x = 0, y = 0, sx = 1, sy = 1, shx = 0, shy = 0; };
    std::map<int, Pending> pending;
    // Unkeyed mesh deforms, keyed by (slot, attachment): the skin to key into and the vertex offsets.
    struct PendingDeform { std::string skin; std::vector<float> offsets; };
    std::map<std::pair<int, std::string>, PendingDeform> pendingDeform;
    void clearPending() { pending.clear(); pendingDeform.clear(); }

    /** The pose library: named poses kept in the project, with each bone's difference from the setup pose. */
    struct SavedPose {
        struct BonePart { std::string bone; float rotation = 0, x = 0, y = 0, sx = 1, sy = 1, shx = 0, shy = 0; };
        std::string name;
        std::vector<BonePart> bones;
    };
    std::vector<SavedPose> poses;

    // ---- history ----
    /** Undo keeps at most 200 steps and at most this much memory (the oldest steps go first, but the last 10 always
     *  stay): a big project with heavy meshes cannot fill the computer's memory with history. */
    size_t undoBudgetBytes = size_t(768) << 20;
    size_t undoMemoryBytes() const;
    void trimUndo();
    /** Records the current state before a one-shot change. */
    void checkpoint(const std::string& label);
    /** Begins a continuous edit (drag, slider); committed by commitEdit(). */
    void beginEdit(const std::string& label);
    /** The same for the state machine, which was `before` when the edit started (the window notices a change only after it is made). */
    void beginMachineEdit(const std::string& label, const StateMachine& before);
    /** The same for the layers, references, audio tracks and root motion settings. */
    struct Extras;
    void beginExtrasEdit(const std::string& label, const Extras& before);
    void commitEdit();
    /** Commits the open edit once this frame's changes are in: a typed number is written just after its field closes. */
    void commitEditSoon() { editEnding = openEdit.has_value(); }
    void finishEdit() { if (editEnding) commitEdit(); }
    bool editEnding = false;
    void cancelEdit();
    bool canUndo() const { return !undoStack.empty(); }
    bool canRedo() const { return !redoStack.empty(); }
    void undo();
    void redo();
    std::string undoLabel() const { return undoStack.empty() ? "" : undoStack.back().label; }
    std::string redoLabel() const { return redoStack.empty() ? "" : redoStack.back().label; }

    // ---- pose ----
    /** Rebuilds the runtime skeleton if needed and poses it for the current mode/animation/time. */
    void updatePose(float physicsDelta = 0);
    Animation* currentAnimation();
    float animationDuration();
    /** How long Play runs: the animation, or while it is still empty the longest layer under it. */
    float playDuration();
    void setTime(float t);
    void setMode(Mode m);

    // ---- selection ----
    Sel primary() const { return selection.empty() ? Sel{} : selection.back(); }
    bool isSelected(const Sel& s) const;
    void select(const Sel& s, bool additive = false);
    void clearSelection() { selection.clear(); }
    /** Selects every visible bone and slot (Ctrl+A). */
    void selectAll();
    /** Tree drag: puts `bone` before/after its sibling `target` (same parent). Returns false when they are not siblings. */
    bool moveBone(int bone, int target, bool after);
    /** Tree drag: puts `slot` before/after slot `target` in the draw order, taking on target's bone if it differs. */
    bool moveSlotNextTo(int slot, int target, bool after);
    /** Shift+click in the tree: selects the items from `from` to `to` in `order` (inclusive). Ctrl keeps the existing selection. */
    void selectRange(const Sel& from, const Sel& to, const std::vector<Sel>& order, bool keepExisting);
    std::vector<int> selectedBones() const;

    // ---- object operations (the viewport's right-click menu; DocumentObjects.cpp) ----
    struct ObjectClipboard {
        struct B { BoneData data; std::string parent; };                                  // parent by name
        struct S { SlotData data; std::string bone; std::map<std::string, SlotAttachments> atts; }; // skin name -> attachments
        std::vector<B> bones;
        std::vector<S> slots;
        bool empty() const { return bones.empty() && slots.empty(); }
    };
    struct TransformClipboard { int kind = 0; /* 1 bone, 2 attachment */ float x = 0, y = 0, rotation = 0, scaleX = 1, scaleY = 1; float bone[7] = {0, 0, 0, 1, 1, 0, 0}; };
    struct SlotPropertyClipboard { bool valid = false; Color color, dark; bool hasDark = false; BlendMode blend = BlendMode::Normal; };
    enum class DrawOrderMove { Forward, Backward, ToFront, ToBack };
    struct DeleteInfo { int kind = 0; /* 1 bone, 2 slot */ std::string name, boneName; int bone = -1; int childBones = 0, slots = 0; bool canDeleteBone = false; };
    static ObjectClipboard& clipboard();
    static TransformClipboard& transformClipboard();
    static SlotPropertyClipboard& slotPropertyClipboard();
    /** Copies the selected bones (with their sub-trees) and slots (with all their attachments). */
    bool copySelection();
    /** Pastes copies: bones under their original parents, slots on their original bones; with `special`, everything goes under the selected bone. Returns how many objects were created. */
    int pasteObjects(bool special);
    bool copyTransform();
    int pasteTransform();
    bool copySlotProperty();
    int pasteSlotProperty();
    void moveSlotsInDrawOrder(DrawOrderMove how);
    /** Hide / Show the selection, or everything else; Lock makes objects unpickable in the viewport. */
    void setVisibility(bool others, bool visible);
    void setLocked(bool others, bool locked);
    void showAndUnlockAll();
    /** What deleting the current selection would remove (for the confirmation). */
    DeleteInfo describeDelete() const;
    /** Deletes the selected slot together with the bone it is parented to (and that bone's children and slots). */
    void deleteSlotAndItsBone();
    /** (child, parent) for every selected bone that has a parent: what the viewport's red dashed parent guide draws. A root bone gives none. */
    std::vector<std::pair<int, int>> selectedParentLinks() const;
    std::vector<char> constrainedBones() const; // 1 for each bone that a constraint moves (not its target or source); shown hollow
    std::vector<int> selectedSlots() const;
    /** Slot index for a slot/attachment selection, else -1. */
    int selectionSlot() const;
    void validateSelection();

    // ---- bone edits (route to setup data or animation keys depending on mode) ----
    struct LocalPose { float rotation, x, y, sx, sy, shx, shy; };
    LocalPose bonePose(int bone) const; // current local values shown in the UI
    void setBonePose(int bone, const LocalPose& p, int channels);
    /** Setup mode, after a bone changed: restores children (bone compensation) and the bone's images (image compensation) to their pre-edit world placement. */
    void compensate(int bone, const Skeleton& before);
    /** Pose tool: drag bone `bone` from `grab` to `mouse` (world space). The bone turns about its own joint so
     *  it points at the mouse, and its image and descendants follow; a bone with no parent moves instead.
     *  `start` is the bone's pose and `startOrigin` its world origin when the drag began. */
    void poseDrag(int bone, const LocalPose& start, Vec2 startOrigin, Vec2 grab, Vec2 mouse);
    void keyBone(int bone, int channels);           // writes keys from the current pose
    /** Keys every pose and vertex change that is not keyed yet, as one undo step. False when there is none. */
    bool keyPending();
    void keyBoneIfAuto(int bone, int channels);
    bool hasKey(int bone, TimelineType t) const;    // key exists at current time
    /** Keyframe state of a bone (slot = false) or slot (slot = true) in the current animation:
     *  0 = no keys, 1 = keyed at other times, 2 = keyed at the current frame. */
    int keyState(int target, bool slot) const;
    /** Same states for a mesh attachment's deform keys (animated vertices). */
    int deformKeyState(int slot, const std::string& attachment) const; // 3 = pending (moved, not keyed)
    /** Skin that holds `attachment` for `slot` (the active skin, else the default skin). */
    std::string skinNameFor(int slot, const std::string& attachment) const;
    /** Animate mode: sets a mesh's vertex offsets. Keys them with Auto Key, otherwise keeps them pending. */
    void setDeform(int slot, const std::string& attachment, const std::vector<float>& offsets);
    void keyDeform(int slot, const std::string& attachment); // keys a pending deform at the current frame
    void keySlotColor(int slot);
    void keySlotAttachment(int slot);
    void setSlotAttachment(int slot, const std::string& name); // setup or keyed
    /** Writes a key at the current frame, with the default curve when the key is new. */
    void putKey(TimelineType type, int target, const std::function<void(Key&)>& write, const std::string& skin = {}, const std::string& attachment = {});
    /** Shows the next (dir 1) or previous (-1) image of the same folder in these slots, in one undo step: an attachment of the
     *  slot that already uses the image, else a copy of the shown one with that image. Animate mode keys it. Returns the
     *  number of slots changed; `message` says what happened. */
    int swapImages(const std::vector<int>& slots, int dir, std::string& message);
    void setSlotColor(int slot, const Color& c);
    void deleteKeysAt(float time, const std::vector<int>& bones);

    // ---- structural operations (all undoable) ----
    /** Deletes the deform keys of one attachment (they no longer fit once its vertices change). */
    void dropDeformKeys(int slot, const std::string& attachment);
    /** Trace, Generate, Reset and New remove a mesh's weights and deform keys, as in Spine. Call after checkpoint(). */
    void dropMeshBindings(int slot, Attachment& mesh);
    /** Deletes mesh vertices (hull vertices shrink the hull); one undo step. False when it would leave fewer than 3, or the mesh is weighted. */
    /** Splits every triangle of a mesh into four. Weights and deform keys are kept (linked meshes' keys too). False when it is not a mesh or would get too big. */
    bool subdivideMesh(int slot, const std::string& attachment);
    bool deleteMeshVertices(int slot, const std::string& attachment, std::vector<int> vertices);
    int createBone(int parent, Vec2 worldStart, Vec2 worldEnd, const std::string& name = "bone");
    /** A new bone that takes `slots` with it: named after the first one, and their images keep their place. One undo
     *  step. With no valid slot it is a plain new bone. */
    int createBoneForSlots(int parent, Vec2 worldStart, Vec2 worldEnd, const std::vector<int>& slots);
    /** Adds rig template `which` (rigTemplates()) under the root, `height` tall with its feet centred on `base`, with
     *  IK on the legs and/or arms. One undo step; the new bones are selected. Returns how many bones were added. */
    int addRigTemplate(int which, Vec2 base, float height, bool legIk, bool armIk);
    /** Where the art is in the setup pose (the visible attachments): feet centre and height. False with no art. */
    bool artExtent(Vec2& base, float& height);
    struct MirrorBonesOptions {
        int axis = 0;               // the mirror line: 0 = through the parent of the mirrored bones, 1 = x = 0
        bool slots = true;          // also copy their slots and attachments, flipped
        bool updateExisting = true; // a partner that exists already (arm_r for arm_l) gets the mirrored pose instead of a new bone
    };
    struct MirrorBonesResult { int created = 0, updated = 0, slots = 0; };
    /** Setup mode: mirrors the bones (and their children) to the other side, named with mirrorName (arm_l -> arm_r).
     *  One undo step. */
    MirrorBonesResult mirrorBones(const std::vector<int>& bones, const MirrorBonesOptions& options);
    /** Splits a bone into `parts` pieces (nested: each a child of the previous; otherwise all share the bone's parent), equal or Fibonacci lengths.
     *  The last piece takes over the old children. Returns it, or -1 for a zero-length bone. */
    int splitBone(int bone, int parts = 2, bool nested = true, bool fibonacci = false);
    int createSlot(int bone, const std::string& name);
    /** attachmentName (default: the image name) and intoActiveSkin place the region under another name in the active skin, e.g. to fill a placeholder. */
    void addRegionAttachment(int slot, const std::string& imageName, Vec2 worldPos, const std::string& attachmentName = {}, bool intoActiveSkin = false);
    /** Adds a skin placeholder (a named attachment slot that skins fill in) to a slot. Returns its name. */
    std::string createPlaceholder(int slot, const std::string& base = "placeholder");
    bool isPlaceholder(int slot, const std::string& name) const;
    /** Skin bones / skin constraints: a "skin required" bone or constraint is only active while a skin that lists it is active. */
    /** Right click on a bone's eye: shows or hides the bone, all its child bones and the slots on them (one undo step). */
    void setSubtreeVisible(int bone, bool visible);
    void setSkinBone(int skin, int bone, bool in);
    void setSkinConstraint(int skin, const std::string& constraintName, bool in);
    void deleteSelection();
    void duplicateSelection();
    bool renameSelection(const std::string& newName);
    void reparentBones(const std::vector<int>& bones, int newParent); // keeps world pose
    void moveSlotToBone(int slot, int newBone);                      // reparentSlot without the undo step
    void reparentSlot(int slot, int newBone);                        // keeps world placement
    int createAnimation(const std::string& name);
    /** Mirror (Mirror.h). what: 0 the pose at the current time, 1 the current animation as a new copy (which becomes
     *  current), 2 the current animation in place. selectedOnly: only the selected bones and their partners (with their
     *  slots and IK). One undo step. Returns how many bones were keyed or timelines changed, -1 without an animation. */
    int mirror(int what, const MirrorOptions& options, bool selectedOnly);
    int createSkin(const std::string& name);
    int createEvent(const std::string& name);
    /** One bone, or a parent and its child. target < 0 with newTargetAt creates a target bone there (one undo step). Returns -1 when refused. */
    int createIk(const std::string& name, const std::vector<int>& bones, int target, const Vec2* newTargetAt = nullptr);
    int createTransform(const std::string& name, const std::vector<int>& bones, int target);
    int createPath(const std::string& name, const std::vector<int>& bones, int slot);
    int createPhysics(const std::string& name, int bone);
    /** A slider constraint for `animation` (-1 = chosen later in the Properties panel). */
    int createSlider(const std::string& name, int animation);
    void convertToMesh(int slot, const std::string& att);
    /** Where an image sits on its bone. */
    struct ImagePlace { float x = 0, y = 0, rotation = 0, scaleX = 1, scaleY = 1, shearX = 0, shearY = 0; };
    static ImagePlace imagePlace(const Attachment& a);
    /** Puts an image (region, or mesh with or without weights) at a new place: `a` becomes `from`, moved from its place to `to`.
        A region cannot be sheared, so shearing one makes it a mesh. No undo step of its own. False when `a` is no image with its own shape. */
    bool placeImage(int slot, Attachment& a, const Attachment& from, const ImagePlace& to);
    /** The same for a number being typed: always from the shape the open edit began with, so passing through 0 on the way to 0.5 loses nothing. */
    bool typeImagePlace(int slot, Attachment& a, const ImagePlace& to);
    /** Turns the deform keys of a mesh along with it, after placeImage. */
    void placeDeformKeys(int slot, const Attachment& from, const Attachment& now);
    /** The Mesh checkbox unchecked: the mesh becomes a region attachment again, placed where the image was. */
    void convertToRegion(int si, const std::string& name);
    /** Adds a linked mesh that reuses `mesh`'s geometry and weights (to the active skin). */
    void createLinkedMesh(int slot, const std::string& mesh);
    void addAttachment(int slot, AttachmentType type, const std::string& name);

    // ---- images and files ----
    std::string imagePathFor(const Attachment& a, int sequenceIndex = -1) const;
    std::string imageFileFor(const std::string& name) const; // cached for a second: it is called per attachment per frame
    mutable std::map<std::string, std::string> imageFileCache;
    mutable std::string imageFileCacheDir;
    mutable long long imageFileCacheStamp = 0;
    bool imagesPartial = false; // the images folder is so large that only the part nearest to it is listed
    std::vector<std::string> imageNames; // relative names (no extension) found in imagesDir
    void scanImages();
    void newProject();
    bool openFile(const std::string& path, std::string& error);    // .osteon or Spine .json
    bool saveProject(const std::string& path, std::string& error);
    /** A copy of the project for Auto-save: writes `path` without touching the document's own path or its unsaved flag. */
    bool writeBackup(const std::string& path, std::string& error);
    /** Opens a backup written by writeBackup as the unsaved project `original` (empty = untitled). */
    bool restoreBackup(const std::string& backup, const std::string& original, std::string& error);
    bool exportJson(const std::string& path, bool pretty, bool nonessential, std::string& error, const std::string& version = "4.2.00",
                    float scale = 1, bool cleanUp = false);
    /** Writes the binary .skel (4.2 layout). `warnings` receives what the format cannot carry. */
    /** One self-contained .html page that plays the skeleton: the images it uses are packed into an atlas and embedded.
     *  runtimeModules: the text of runtimes/web/osteon.js and osteon-webgl.js. warnings: images that are missing or too big. */
    /** File > Export > Lottie: the animation as a Lottie (Bodymovin) JSON with the images inside. */
    bool exportLottie(const std::string& path, const LottieOptions& options, std::string& error, std::vector<std::string>* warnings = nullptr) const;
    bool exportWebPage(const std::string& path, const WebPageOptions& options, const std::vector<std::string>& runtimeModules,
                       std::string& error, std::vector<std::string>* warnings = nullptr) const;
    /** File > Share Link: the player address with the skeleton, atlas and images packed in after the '#'. */
    bool buildShareLink(const ShareLinkOptions& options, std::string& link, std::string& error, std::vector<std::string>* warnings = nullptr) const;
    bool exportBinary(const std::string& path, bool nonessential, std::string& error, float scale = 1, bool cleanUp = false,
                      std::vector<std::string>* warnings = nullptr);
    /** Creates one slot + region attachment per image in imagesDir that has no slot yet. */
    int importImagesAsSlots();
    /**
     * Imports the visible layers of a PSD: one PNG per layer in the output folder, plus a slot and region
     * attachment on the root bone positioned as in the PSD (canvas centred on the origin, y up).
     * Returns the layer count, or -1 with `error` set. `hidden` receives the number of skipped hidden layers.
     */
    // Adds each image file as a slot with a region attachment, copying files from outside the images folder into it.
    // Returns how many were added, or -1 with an error.
    int importImageFiles(const std::vector<std::string>& files, Vec2 at, std::string& error);
    /** Imports a layered image: PSD/PSB, Aseprite, Krita or OpenRaster (LayeredImage.h). The file is remembered in
     *  layeredSources, so reloadLayered can bring in later changes. */
    int importPsd(const std::string& psdPath, std::string& error, int* hidden = nullptr);

    /** A layered image file imported into this project, kept for live reload. Saved in the project. */
    struct LayeredSource {
        std::string path;   // the PSD (or .ase, .kra, .ora), absolute
        std::string outDir; // the folder its layer PNGs were written to, absolute
        std::string prefix; // attachment path prefix of its images ("stem/" or empty)
        struct Layer {
            std::string name, image; // the layer's name in the file; the PNG / attachment path without the prefix
            int left = 0, top = 0, right = 0, bottom = 0;
            uint64_t hash = 0;       // of the pixels and bounds, to find the layers that changed
        };
        std::vector<Layer> layers;
        int width = 0, height = 0;   // the canvas
        int64_t stamp = 0;           // the file's last write time when it was last read
    };
    std::vector<LayeredSource> layeredSources;

    /** A picture, numbered image sequence or video shown in the viewport to animate over (not exported). Saved in the project. */
    struct ReferenceLayer {
        enum class Kind { Image, Sequence, Video };
        Kind kind = Kind::Image;
        std::string path;        // the image, the first image of the sequence, or the video
        float x = 0, y = 0;      // centre, in world units
        float scale = 1, rotation = 0, opacity = 0.5f;
        float stretch = 1;       // height against width: 1 keeps the picture's own proportions
        bool visible = true, front = false; // front: drawn over the character
        float startFrame = 0;    // the animation frame where a sequence or video starts
        float rate = 0;          // sequence frames per second (0: the project's fps)
        bool operator==(const ReferenceLayer&) const = default;
    };
    std::vector<ReferenceLayer> references;
    /** The files of a numbered image sequence, from any one of them (walk_0001.png, walk_0002.png...), in order. */
    static std::vector<std::string> imageSequence(const std::string& oneFrame);

    /** An audio file played with an animation and drawn as a waveform in the dopesheet. Saved in the project. */
    struct AudioTrack {
        std::string path;
        float offset = 0;   // seconds into the animation where the sound starts
        float volume = 1;
        bool mute = false;
        bool operator==(const AudioTrack&) const = default;
    };
    std::map<std::string, AudioTrack> audioTracks; // by animation name
    /** File > Export to Game Engine settings for this project (engine, game folder, subfolder, scale...) as a JSON object
     *  text; empty = never exported. Saved in the project (editor block key "gameExport"). */
    std::string gameExport;
    AudioTrack* audioTrack() { auto* a = currentAnimation(); if (!a) return nullptr; auto it = audioTracks.find(a->name); return it == audioTracks.end() ? nullptr : &it->second; }
    /** The project's animation state machine (Window > State Machine). Saved in the project (editor block key
     *  "stateMachine"); not part of the exported skeleton. States keep animation names: renames follow, deletes leave
     *  the name (the editor flags it). */
    StateMachine stateMachine;
    /** Writes `<skeleton path without extension>.states.json` (with a mix table) when the project has a state machine.
     *  Returns the written path, or "" when there is none or it cannot be written. */
    std::string exportStateMachine(const std::string& skeletonPath) const;

    /** Animation layers: other animations played under the one being edited, in Animate mode. The edited animation
     *  replaces what they do for the bones it keys; the rest of the body follows the layers. Saved in the project. */
    struct PreviewLayer {
        std::string animation;
        float alpha = 1;
        bool additive = false; // added on top of the layers below it instead of replacing them
        bool on = true;
        std::vector<std::string> bones; // a mask: only these bones and the ones below them follow the layer; empty = all
        bool operator==(const PreviewLayer&) const = default;
    };
    std::vector<PreviewLayer> previewLayers;
    /** Keeps the current pose (Animate mode) in the pose library: every bone, or only the selected ones. One undo step.
     *  Returns its index, or -1 with no animation open or nothing selected. */
    int savePose(const std::string& name, bool selectedOnly);
    /** Saves the current pose over `index`, for the bones it already holds. */
    bool updateSavedPose(int index);
    bool renamePose(int index, const std::string& name);
    void deletePose(int index);
    /** Puts a saved pose on the character at the current time, keyed when Auto Key is on; `amount` 0..1 goes only part of the
     *  way. Bones that no longer exist are left out. One undo step. Returns how many bones it set. */
    int applySavedPose(int index, float amount, bool selectedOnly);
    /** Root motion settings of an animation (Animate > Root Motion). Saved in the project. */
    struct RootMotionSetting {
        std::string bone;        // empty: the default bone (defaultRootMotionBone)
        bool x = true, y = false;
        bool allMotion = false;  // false: linear, the bob stays
        RootMotionCurve removed; // what Make In Place took out last: Preview travel and Restore Travel use it
    };
    std::map<std::string, RootMotionSetting> rootMotion; // by animation name

    /** The ragdoll (Window > Ragdoll): body parts, weights and joint limits by bone name. Saved in the project (editor block
     *  key "ragdoll"), exported as `<name>.ragdoll.json`; not part of the exported skeleton. */
    RagdollData ragdoll;
    /** A ragdoll test the editor runs: updatePose() lets it move the bones, by `ragdollDelta` seconds once. */
    Ragdoll* ragdollRun = nullptr;
    float ragdollDelta = 0;
    /** Writes `<skeleton path without extension>.ragdoll.json` at the skeleton's scale. Returns the path, or "" when there is
     *  no ragdoll or it cannot be written. */
    std::string exportRagdoll(const std::string& skeletonPath, float scale) const;
    /** What a ragdoll test showed: the local pose of the parts over time (RagdollDoc.cpp). */
    struct RagdollTake {
        std::vector<int> parts;                 // bones
        struct Frame { float time = 0; std::vector<float> pose; }; // rotation, x, y per part
        std::vector<Frame> frames;
        std::vector<float> start;               // every bone's rotation, x, y, scale x, y, shear x, y when it began
        void clear() { parts.clear(); frames.clear(); start.clear(); }
        float duration() const { return frames.empty() ? 0 : frames.back().time; }
    };
    /** Begins a take from the pose of `sk`, which shows the parts of `rag`. */
    void beginRagdollTake(RagdollTake& take, const Skeleton& sk, const Ragdoll& rag) const;
    /** Adds what `sk` shows now. */
    void addRagdollFrame(RagdollTake& take, const Skeleton& sk, float time) const;
    /** Makes a normal animation from a take: the parts are keyed, constraints that would move them are switched off, and the
     *  end where nothing moves any more is cut. One undo step. Returns its index, or -1 when there is nothing to keep. */
    int bakeRagdoll(const RagdollTake& take, const std::string& name);

    /** What the project keeps outside the skeleton and undo brings back with it. */
    struct Extras {
        std::vector<ReferenceLayer> references;
        std::map<std::string, AudioTrack> audioTracks;
        std::vector<PreviewLayer> previewLayers;
        std::map<std::string, RootMotionSetting> rootMotion;
        RagdollData ragdoll;
    };
    Extras extras() const { return {references, audioTracks, previewLayers, rootMotion, ragdoll}; }
    struct Snapshot { SkeletonData data; std::vector<Sel> selection; std::string label; StateMachine machine; std::vector<SavedPose> poses; Extras extras; int animation = -1; size_t bytes = 0; };
    std::deque<Snapshot> undoStack, redoStack;
    std::optional<Snapshot> openEdit;
    Snapshot snapshot(const std::string& label) const { return {data, selection, label, stateMachine, poses, extras(), animation}; }
    /** Puts a snapshot back (undo, redo). The open animation stays open when it still exists. */
    void restore(Snapshot&& s);
    /** The bone root motion is taken from in animation `anim`: the chosen one, else the default; -1 for none. */
    int rootMotionBone(int anim) const;
    /** Takes the travel out of each animation in `anims` with its settings (RootMotion.h), as one undo step. Returns
     *  how many animations changed. */
    int makeRootMotionInPlace(const std::vector<int>& anims);
    /** Puts the travel Make In Place took out back into `anim` (one undo step). False with nothing stored. */
    bool restoreRootMotion(int anim);
    /** Poses sk with the layers and the current animation at `t` (the setup pose first). */
    void applyLayered(Skeleton& s, float t);
    /** A new animation with what the layers and the current animation show together: bone keys every frame, then
     *  simplified (KeyReduce.h); the current animation's other rows are copied. It becomes current. One undo step.
     *  Returns its index, or -1 with nothing to bake. */
    int bakeLayers(const std::string& name);
    struct ReloadReport { int updated = 0, moved = 0, added = 0, missing = 0, meshesResized = 0; };
    /** Reads layered source `index` again: rewrites the PNGs of the layers that changed, resizes and moves their region
     *  attachments (in the setup pose, relative to their bones), and adds new visible layers as slots on the root bone.
     *  Layers that are gone are left in place and counted as missing. One undo step when the skeleton changes.
     *  Returns false with an error when the file cannot be read. */
    bool reloadLayered(int index, std::string& error, ReloadReport* report = nullptr);
    /** The last write time of a file (0 when it cannot be read). */
    static int64_t fileStamp(const std::string& path);
    /** Auto rig: the slots on the root bone whose setup attachment is an image or an unweighted mesh, with their
     *  world bounds in the setup pose (the parts planAutoRig works from). slots gets the slot of each part. */
    std::vector<AutoRigPart> autoRigParts(std::vector<int>* slots = nullptr) const;
    /** Makes bones for those slots (AutoRig.h), moves the slots onto them and adds the IK constraints. One undo step.
     *  Returns the number of bones made, or -1 with a reason. */
    int autoRig(const AutoRigOptions& options, std::string& error);
    /** Adds library motions (MotionLibrary.h: "walk", "run"...) as new animations made for this rig, the first one becoming
     *  current. One undo step. Returns how many were added, or -1 with the reason (nothing is added then). */
    int addMotions(const std::vector<std::string>& ids, const MotionOptions& options, std::string& error);

    /** The project format this build writes, stored as "format" in the "osteon" block. Raise it when a saved field
     *  changes meaning, and add the step that upgrades the previous format in upgradeProjectBlock (Document.cpp).
     *  Files from a newer format are refused instead of being read wrongly; files without the field are format 0. */
    static constexpr int kProjectFormat = 1;
    /** The format stored in project text ("osteon" block), 0 when there is none. */
    static int projectFormatOf(const std::string& projectText);
    std::string editorState(const std::string& projectDir = "") const; // JSON for the "osteon" block (paths also relative to projectDir)
    void applyEditorState(const std::string& json);
    std::vector<std::string> recentFiles;
    void addRecent(const std::string& path);
    bool keepRecent = true; // false: opening a file does not add it to the recent list (osteon --render)
    void loadRecent();
    void saveRecent();
};

} // namespace osteon
