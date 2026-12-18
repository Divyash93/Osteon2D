# How to use Osteon2D

This guide takes you from a picture to an animated character playing in your game. It follows the editor's menus exactly; every hotkey is also listed under **Help > Hotkeys** (F1).

## 1. Install and start

1. Download from the [Releases page](https://github.com/Divyash93/Osteon2D/releases/latest):
   - `OsteonSetup.exe`: installs for your user only (no admin rights), with Start Menu and Desktop shortcuts and `.ost` file association.
   - `Osteon-<version>-win64.zip`: the portable build. Unzip it anywhere and run `Osteon.exe`.
2. You need Windows 10 or 11 (64-bit). A Direct3D 11 graphics card is used when there is one; otherwise Osteon draws with the built-in software renderer.
3. Osteon opens on the **Home** window:
   - **New project** starts from an empty rig. **Open project...** and **Import PSD...** are next to it.
   - **Open sample character** opens a ready-made character with idle, walk, run and jump animations, to play and take apart. It is copied to `Documents\Osteon Samples\showcase`, so you can change and save it.
   - **Recent** lists your projects (grid or list view, with a filter). Right-click one to remove it from the list.
   - **Learn Osteon** links to the step-by-step getting-started page, the website and the source.
   - Close Home with Esc. Open it again from **Help > Home**.
4. When it starts, Osteon checks for a newer version and tells you when one is out. Turn this off in **Settings > General**, or check by hand with **Help > Check for updates**.

## 2. The window

| Part | What it is for |
|---|---|
| **Viewport** (middle) | Your character. Drag with the right or middle mouse button to pan, use the wheel to zoom. Ctrl+Shift+F zooms to fit, Ctrl+F shows 100%. |
| **Tool bar** (left of the viewport) | Pose (B), Create (N), Weights (G); Rotate (C), Translate (V), Scale (X), Shear (Z). |
| **Tree** (Alt+T) | Every bone, slot, attachment, constraint, skin, event and animation. Right-click an item for its menu. |
| **Properties** | Values of the selected item, as sliders you can drag or double-click to type. |
| **Dopesheet** (Alt+D) and **Graph** (Alt+G) | Keys over time, and their easing curves. |
| **Animations** (Alt+A), **Skins** (Alt+S), **Events** | Lists you can add to, rename and delete. |
| **Mesh Tools** (Alt+E), **Weights** (Alt+W) | Mesh editing and weight painting. |
| **Preview** (Alt+R) | Plays any animation, or two mixed together, without touching your keys. |
| **Problems** (Alt+B) | Anything in the project that would break an export or look wrong in a game. |

All panels dock: drag a panel's title onto another to move it. **Window > Layouts** saves and restores arrangements; **Window > Reset Layout** brings back the default. The top right switches between **Setup** and **Animate** mode (Ctrl+Tab).

## 3. Bring in your art

Draw each body part on its own layer (head, torso, upper arm, lower arm, ...), so it can move on its own.

- **File > Import PSD / Aseprite / Krita...**: each layer becomes a slot with its image, in the same place and order. This is the quickest start. It reads Photoshop (`.psd`, `.psb`), Aseprite (`.ase`, `.aseprite`, the first frame), Krita (`.kra`, paint layers) and OpenRaster (`.ora`, from Krita, GIMP or MyPaint). You can also drop the file on the window.
- **Live reload**: keep painting after the import. When you save the PSD, Aseprite or Krita file again, Osteon updates the images by itself: changed layers get their new pixels, size and place (even on rigged bones), and new layers become new slots. Layers you deleted stay in the project. **File > Reload Linked Images** does it by hand; turn the automatic reload off in **Settings > Files**.
- **File > Import Image...** or **Import Multiple Images...**: loose PNG files.
- **File > Set Images Folder...**: point the project at a folder of PNGs, then **Create Slots For Unused Images** adds the ones not used yet.
- **File > Import Data (Spine JSON)...**: opens a skeleton exported from Osteon or from another tool that writes the Spine JSON format.

Keep the images next to the project. Osteon remembers the folder and loads the images from there each time.

## 4. Build the skeleton

### The fast way: Auto Rig

After a PSD import the **Auto Rig** dialog opens by itself (it is also under **Edit > Auto Rig...**).

1. It finds the body parts from where they are and how they touch. Layer names such as `head`, `torso`, `arm` or `leg` help, but are not needed.
2. The bones it would make are drawn in **orange** over the character, and IK targets in **blue**.
3. Choose whether to add **IK on legs** and **IK on arms**.
4. Click **Rig**, or **Not now**. The images do not move. One Ctrl+Z removes the whole rig.

It also handles side-view characters, and capes or coats drawn over the body.

### Start from a template

**Edit > Rig Template...** adds a ready-made skeleton: **Biped** (a person seen from the front), **Quadruped** (a four-legged animal seen from the side) or **Bird** (seen from the side). The window shows a picture of it.

1. Leave **Fit to the art** on to size it to your images, or type a height.
2. Choose **IK on legs** and, for the biped, **IK on arms**.
3. Click **Add Skeleton**, then move the joints to fit the art and attach the images. One Ctrl+Z removes it.

Left bones are blue and right bones red. They are named `_l` / `_r`, so the mirror tools find the pairs.

### Mirror bones

Build one side, select its top bone (for example `upper_arm_l`) and choose **Edit > Mirror Bones...**. The bone and its children are copied to the other side, mirrored and renamed (`arm_l` to `arm_r`, `left` to `right`, `front` to `back`).

- The mirror line goes through the parent bone, usually the middle of the body, or through x = 0.
- **Also copy their slots and images, flipped** copies the images and meshes too, weights included.
- **Update bones that already exist on the other side** moves an existing `arm_r` to match instead of making a second one.

### By hand

1. Press **N** (Create) and drag in the viewport from the joint outward. The new bone becomes a child of the selected bone, so select the parent first.
2. To attach an image to a bone, select the image, press **P** and click the bone. **P** also re-parents bones.
3. Move bones with Rotate (C), Translate (V), Scale (X) and Shear (Z); drag in the viewport or on the gizmo. The arrow keys nudge by 10 px, Shift+arrows by 1 px.
4. F2 renames, Ctrl+D duplicates, Del deletes. **+** and **-** move a slot up or down in the draw order.
5. H hides the selection, Ctrl+H shows everything. Ctrl+B and Ctrl+I show or hide all bones or all images.

Always set up the skeleton in **Setup** mode: changes there are the rest pose that every animation starts from.

## 5. Meshes and weights (optional)

A plain image only moves stiffly with its bone. A **mesh** can bend, which suits arms, cloth and faces.

1. Select an image attachment and open **Mesh Tools** (Alt+E).
2. Use **Trace** to make the outline from the image (adjust Detail, Concavity and Refinement), or **New** to click the outline yourself, then **Generate** to fill it with triangles. **Modify**, **Create** and **Delete** edit single vertices. **Apply** keeps the result.
3. Open **Weights** (Alt+W), select the bones that should move the mesh, and click **Bind**.
4. **Auto** spreads the weights by distance. Fix them with **Direct** or **Brush** painting, then **Smooth** and **Prune**. Vertices with too many bones get a warning ring.
5. Tick **Heat map** to see how strongly the bones selected in the Bones list hold the mesh: blue is none, green half and red full. It shows at a glance where a weight fades too fast or leaks into the wrong part.

## 6. Constraints (optional)

Right-click a bone in the Tree and choose **New Constraint**:

- **IK (selected bones -> this target)**: select one or two bones (for example thigh and shin), then right-click the target bone. Dragging the target bends the limb. Softness, stretch and compress are in Properties.
- **Transform (selected bones -> this target)**: the selected bones copy the target's rotation, position, scale or shear.
- **Physics (this bone)**: the bone swings and settles on its own (hair, tails, capes). **Simulate** and **Reset** are in Properties.

The tree's right-click menu also adds attachments such as **Bounding Box**, **Clipping**, **Path** and **Point**, plus new skins and slots.

## 7. Animate

1. Press **Ctrl+Tab** for **Animate** mode.
2. Click **+ New animation** in the dopesheet (or in the Animations panel) and name it, for example `walk`.
3. Turn on **Auto Key**: every change you make is keyed at the current frame. Without it, press **K** (key edited) or **L** (key active) after a change.
4. Move the playhead by clicking the dopesheet ruler, or with **R** / **F** (next / previous frame, Shift for 10), **W** / **S** (next / previous key) and **Q** / **E** (first / last key).
5. Press **D** to play and **A** to play backward. **[** and **]** set the loop start and end at the playhead.
6. In the dopesheet: drag keys to move them, box-select and drag the edges to scale a group, and right-click for **Copy**, **Paste at current frame**, **Delete** and easing (**Linear**, **Stepped**, **Ease In**, **Ease Out**, **Ease In-Out**).
7. In the **Graph** (Alt+G), drag the Bezier handles for exact easing.
8. **Onion skin** (I, or the onion button in the dopesheet) shows the poses before and after as faint tinted copies. Right-click the button to pick ghosts every few frames or **at keys**, before and/or after, how many, the opacity and the two colours.
9. **Simplify keys** (the wave button in the dopesheet) replaces dense keys, such as a key on every frame from a baked or generated motion, with the fewest smooth keys that follow the same motion. Pick the rows (selected keys, rows shown, or the whole animation) and a tolerance; it shows how many keys remain before you apply it. One undo step.
10. **Ease presets** (the curve button in the dopesheet, or **Ease presets** in the key right-click menu) give the selected keys a ready-made curve: Sine, Quad, Cubic and Expo in / out / in-out, and Back curves that overshoot. To keep a curve you shaped in the Graph, select its key, type a name and click **Save the selected key's curve**. It then shows under **My presets**; right-click one of yours to delete it.
11. **Mirror** (the mirror button) works on bones named in pairs: left/right, front/back, or ending in `_l` / `_r`. It can mirror the pose at the playhead, the whole animation as a new copy, or the whole animation in place. **Swap sides** suits a side view: for example, a walk gets the other step. **Flip left and right** suits a front view: the motion becomes its mirror image. Tick **Only the selected bones** to mirror one limb.
12. **Loop helper** (the loop button) lists the rows that do not end where they start. **Close the loop** copies each row's start to its end, and **Smooth the join** lets the motion carry through the loop point without stopping. **Offset** moves the rows of the selected keys a few frames later (or earlier, with a minus number) around the loop. This helps hair, tails and capes follow the body.
13. **Audio track** (the speaker button) adds a sound file (WAV, MP3, M4A...) to the animation. It plays in sync with playback and its waveform shows faintly behind the keys, for lip sync and timing to music. You can set the frame where it starts, the volume and mute.
14. **Animation layers** (the layers button, or **Window > Animation Layers**) play other animations under the one you edit. Bones you key follow your animation, and the rest of the body follows the layers. For example, use walk as a layer and key only the arm for a wave. Each layer has an amount and an **Add** option for small offsets such as breathing. **Bake to New Animation** turns what you see into one animation, keyed every frame and then simplified.
15. **Reference layers** (**Window > Reference Layers**) show a picture, a numbered image sequence (`run_001.png`, `run_002.png`...) or a video (MP4, MOV, AVI...) behind or in front of the character to animate over. You can set its position, scale, rotation, opacity and the frame where it starts. Reference layers, the audio track and animation layers are saved with the project and are left out of every export.
16. **Y** and **T** switch to the next or previous animation.

### No time? Use the Motion Library

**Edit > Motion Library...** (or **+ From Motion Library...** next to **+ New animation**) adds ready-made **Idle**, **Walk**, **Run**, **Jump**, **Wave**, **Nod** and **Hit** animations made for your rig. It finds the hips, torso, head, arms, legs and flowing parts by name or by shape, so rigs with names like `bone2` work too.

- Set **Speed**, **Strength** and **Facing**, and whether **capes, hair and tails follow through**.
- Click **Add**. Each motion is a normal animation you can change key by key. One Ctrl+Z removes them all.

## 8. Skins and events

- **Skins** let one skeleton wear different outfits. Add a skin in the Skins panel, select it, then add attachments for it. **.** and **,** switch skins in the viewport.
- **Events** are named markers in an animation (`footstep`, `hit`) that your game receives while it plays. Add one in the Events panel, then key it on the dopesheet. An event can carry an audio file; Osteon plays it during preview when **Play event audio** is on in Settings.

## 9. Save and stay safe

- **Ctrl+S** saves an `.ost` project, **Ctrl+Shift+S** saves a copy under a new name.
- **Auto-save** writes a recovery copy every 30 seconds while there are unsaved changes (Settings > Files). If Osteon closes unexpectedly, it offers that copy the next time it starts, and writes a crash report you can attach to a bug report.
- **File > Project History...** lists the copies kept by each save. **Restore this version** opens one as unsaved changes; your file only changes when you save.
- Every edit can be undone: Ctrl+Z, and Ctrl+Shift+Z or Ctrl+Y to redo.
- Check the **Problems** panel (Alt+B) before you export. It lists missing images, empty or zero-length animations, duplicate names, images too large for phones, and damaged data.

## 10. Export

**File > Export...** (Ctrl+E) has one dialog for everything:

| Type | What you get | Use it for |
|---|---|---|
| **JSON** | The skeleton in the Spine JSON layout (**Spine 4.2** for runtimes, or **Spine 4.3** for the newer editor) | Games, with the [runtimes](https://divyash93.github.io/Osteon2D/runtime-guide.html) |
| **Binary** | A compact `.skel` file (**experimental**; the Osteon runtimes do not read it yet) | Tools that need `.skel` |
| **HTML** | One web page with the player, the skeleton and the images inside, with optional controls | Sharing with anyone who has a browser |
| **GIF**, **PNG**, **APNG**, **WEBP**, **AWEBP**, **JPEG** | Images or animated images of the animation | Social media, portfolios, stores |
| **Sprite sheet** | All frames on one image, or several pages, with a PixiJS / Phaser JSON | Engines without skeletal animation |
| **MP4** | H.264 video with the animation's sound track | Social media, stores, trailers |
| **AVI**, **MOV** | Video | Editing |
| **Lottie** | A Lottie JSON animation | Apps and websites that use Lottie |

The image and video types export the **Current pose**, the **Animation**, or **All animations**, with size, frame range, smoothing and anti-aliasing. **Defaults** restores the settings.

**Background** can be **Transparent** (where the format keeps it), a **Colour**, an **Image** you pick (**Fit**, **Fill**, **Stretch** or **Centre** in the frame), or your **Reference layers**, drawn exactly as in the viewport and in time with each frame. Tick **Fit the frame to the background** to make the export area cover the reference layers too.

**Sprite sheet** options: **Pack** in a **Grid** or **Tight** (frames of different sizes fitted together), **Trim** empty space around each frame, **Remove duplicates**, **Extrude** edge pixels (stops thin lines at frame edges in games), a **Max size** with extra pages when frames do not fit, **Power of two** sizes, **JSON Hash** or **JSON Array** format, and **All in one sheet** for every animation together.

Then pack the images: **File > Texture Packer...** (Ctrl+P) writes `name.atlas` plus its PNG pages from your images folder. Give the atlas the same name as the skeleton (`hero.json` and `hero.atlas`). **Texture Unpacker...** turns an atlas back into single images.

### Share as a link

**File > Share Link...** makes a link that plays the animation in any browser, with the animation and skin pickers if you want them. Choose the animation that plays first, then **Make Link** and **Copy Link** (or **Open in Browser** to check it).

Everything is packed into the link itself, after the `#`: nothing is uploaded and browsers never send that part to a server. Anyone who has the link can watch the animation. Images make links long: lower **Image size** for a shorter link (50% is usually a quarter of the length). Browsers and email take long links; some chat apps cut them, so for those send an **HTML** export instead.

## 11. Play it in your game

Download the runtime for your engine from the same [Releases page](https://github.com/Divyash93/Osteon2D/releases/latest):

| Engine | File | Install |
|---|---|---|
| **Unity** 2021.3+ | `com.osteon2d.runtime-<version>.tgz` | Window > Package Manager > **+** > **Add package from tarball...**, or **Add package from git URL...** with `https://github.com/Divyash93/Osteon2D.git?path=runtimes/unity/com.osteon2d.runtime#v0.2.3` |
| **Godot** 4.3+ | `Osteon2D-Godot-<version>.zip` | Unzip into your project, so you have `res://addons/osteon2d/` |
| **Web** (WebGL, PixiJS 8, Phaser 3) | `Osteon2D-Web-<version>.zip` | Copy the `.js` files into your site; open `player.html` to try it |
| **C / C++** (SDL 3, raylib, any engine) | `Osteon2D-C-<version>.zip` | Add `osteon.h` (and `osteon_sdl.h` or `osteon_raylib.h`) to your project |

Copy the exported `.json`, `.atlas` and `.png` files into your game, then follow the [runtime guide](https://divyash93.github.io/Osteon2D/runtime-guide.html): showing a character, playing and mixing animations from code, switching skins, receiving events and attaching objects to bones.

## 12. Settings

**File > Settings...** (F12):

- **Files**: auto-save and its interval, project history (how many versions to keep), and the settings folder.
- **General**: event audio, the splash screen, the Home window, update checks, and resetting the window layout.
- **User interface**: theme (dark or light), language (English, Español, Français, Deutsch, Português (BR), हिन्दी, 简体中文, 日本語), default frames per second, Auto Key on by default, bone colour, gizmo size, mesh vertex display.
- **Viewport**: the two background colours, axes, rulers, image names, which items can be clicked, and ghosting.
- **Dopesheet**: row height.

**Defaults** at the bottom puts every setting back.

## 13. Getting help

- Bugs and ideas: [GitHub Issues](https://github.com/Divyash93/Osteon2D/issues). Please attach the crash report if Osteon closed unexpectedly.
- What is finished, what is checked and what is missing: [PROGRESS.md](https://github.com/Divyash93/Osteon2D/blob/main/PROGRESS.md).
