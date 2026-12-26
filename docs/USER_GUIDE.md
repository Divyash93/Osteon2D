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
| **Viewport** (middle) | Your character. Drag with the right or middle mouse button to pan, use the wheel to zoom. Ctrl+Shift+F zooms to fit, Ctrl+F shows 100%. You can also hold Space and drag to pan, and press Alt+F to zoom to what is selected, and a fast pan glides on for a moment. |
| **Tool panels** (bottom of the viewport, or stacked at its left or right: Settings > User interface) | Pose (B), Create (N), Weights (G); Rotate (C), Translate (V), Scale (X), Shear (Z). |
| **Tree** (Alt+T) | Every bone, slot, attachment, constraint, skin, event and animation. Right-click an item for its menu. |
| **Properties** | Values of the selected item, as sliders you can drag or double-click to type. |
| **Dopesheet** (Alt+D) and **Graph** (Alt+G) | Keys over time, and their easing curves. The wheel scrolls the rows, Shift+wheel the frames, and Ctrl+wheel zooms. Drag with the middle mouse button to move the view. (The middle button can draw a selection box instead: **Settings > Behavior**.) |
| **Animations** (Alt+A), **Skins** (Alt+S), **Events** | Lists you can add to, rename and delete. |
| **Mesh Tools** (Alt+E), **Weights** (Alt+W) | Mesh editing and weight painting. |
| **Preview** (Alt+R) | Plays any animation, or two mixed together, without touching your keys. |
| **Problems** (Alt+B) | Anything in the project that would break an export or look wrong in a game. |

The **Views** button at the right of the header, next to the window buttons, lists every panel with its icon and shortcut. Click a name to open the panel, and click it again to close it. A panel hidden behind another tab comes to the front instead. The **Window** menu has the same panels, plus the layouts and view options.

The button just left of **Views** hides all panels, so only the viewport stays. The icons of the hidden panels appear in the header: click one to bring back that panel only, or click the button again to bring back all of them, each in its old place. Setup and Animate each remember whether their panels are hidden.

All panels dock: drag a panel's title onto another to move it. **Animation Layers**, **Pose Library**, **Root Motion** and **Reference Layers** open docked in a column at the right of the viewport, as tabs when several are open. Drag a tab out to make it a floating window; the next time you open that panel it docks on the right again. The **State Machine** opens as its own window. Right-click a panel's dark header (or click the small triangle at its left) for **Close tab**, **Close other tabs** and **Hide tab bar**; a hidden bar comes back with a click on the small triangle in the panel's corner, or all at once with **Window > Show Hidden Tab Bars**. **Window > Layouts** saves and restores arrangements; **Window > Reset Layout** brings back the default. The top right switches between **Setup** and **Animate** mode (Ctrl+Tab).

## 3. Bring in your art

Draw each body part on its own layer (head, torso, upper arm, lower arm, ...), so it can move on its own.

- **File > Import PSD / Aseprite / Krita...**: each layer becomes a slot with its image, in the same place and order. This is the quickest start. It reads Photoshop (`.psd`, `.psb`), Aseprite (`.ase`, `.aseprite`, the first frame), Krita (`.kra`, paint layers) and OpenRaster (`.ora`, from Krita, GIMP or MyPaint). You can also drop the file on the window.
- **Live reload**: keep painting after the import. When you save the PSD, Aseprite or Krita file again, Osteon updates the images by itself: changed layers get their new pixels, size and place (even on rigged bones), and new layers become new slots. Layers you deleted stay in the project. **File > Reload Linked Images** does it by hand; turn the automatic reload off in **Settings > Files**.
- **File > Import Image...** or **Import Multiple Images...**: loose PNG files. You can also drop one or several on the window.
  The first image's folder becomes the images folder. Give a project its own folder of images rather than the desktop or Downloads: Osteon also looks through the subfolders.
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
   To put images on the bone at the same time, hold **Ctrl** and click them first: they get a blue outline, and a second click lets one go. Then drag the bone. It is named after the first image and takes all of them along, and they stay where they are. For a single image it is even quicker: hold **Ctrl** and draw the bone right on it. **Esc** lets the picked images go. (After version 0.3.3, not in the download yet.)
2. To attach an image to a bone, select the image, press **P** and click the bone. **P** also re-parents bones.
3. Move bones with Rotate (C), Translate (V), Scale (X) and Shear (Z); drag in the viewport or on the gizmo. With any of these tools, **Alt+drag** moves the bone, so you can rotate and move without switching. The arrow keys nudge by 10 px, Shift+arrows by 1 px. The same tools and number fields work on a picked image. The Shear tool shows a coloured wedge at both ends of each axis: how far it leans from the thin line where it began. Shearing an image makes it a mesh, so the lean shows in every game engine. (Shear on images, and Rotate and Scale on meshes: after version 0.3.3, not in the download yet.)
4. F2 renames, Ctrl+D duplicates, Del deletes. **+** and **-** move a slot up or down in the draw order.
5. H hides the selection, Ctrl+H shows everything. Ctrl+B and Ctrl+I show or hide all bones or all images.
6. Hover an image and a white outline shows what a click would select. A selected image has a blue outline and a box with marked corners. The outline follows the picture itself: a thin line round a sharp edge, and a soft one round a glow. A click takes the picture you see there: where one picture is empty, you pick the one behind it.
7. A bone is drawn as a slim blade that starts at its joint, a small ring, and points to its tip. It is solid as long as you move it yourself. A **hollow** bone, only an outline, is moved by a constraint (see [Constraints](#6-constraints-optional)).

Always set up the skeleton in **Setup** mode: changes there are the rest pose that every animation starts from.

## 5. Meshes and weights (optional)

A plain image only moves stiffly with its bone. A **mesh** can bend, which suits arms, cloth and faces.

1. Select an image attachment and open **Mesh Tools** (Alt+E).
2. Use **Trace** to make the outline from the image, or **New** to click the outline yourself, then **Generate** to fill it with triangles. **Modify**, **Create** and **Delete** edit single vertices. **Apply** keeps the result.
   - **Trace** follows every curve and notch of the picture. **Detail** sets how closely: 60 is the start value, higher adds vertices, and around 20 to 40 gives a light mesh that is quicker to weight. **Concavity** and **Refinement** tune how deep pockets and long curves are followed, **Padding** leaves a small gap around the art. Move a slider right after tracing and the outline updates at once.
   - **Undo while you click a New outline** takes back the last point you placed, moved or deleted. When no points are left, it closes New and your mesh is as it was. If you undo right after closing the outline, it opens again with all its points.
   - **Grid** makes an even mesh in one click: **2 x 2** up to **16 x 16** cells, or any size with **Columns** and **Rows**. Tick **Keep outline** to fill a traced outline with the grid instead of using the whole image rectangle.
   - **Subdivide** splits every triangle into four when you need more detail. Weights and deform keys are kept.
   - **Soft move** makes the vertices near the one you drag follow it smoothly, so you can pull a mesh into round shapes. Hold **Shift** while dragging to use it for a single move, in Setup or Animate mode. The mouse wheel changes the radius during the drag, and a ring shows how far it reaches.
3. Open **Weights** (Alt+W), select the bones that should move the mesh, and click **Bind**.
4. **Auto** spreads the weights by distance. Fix them with **Direct** or **Brush** painting, then **Smooth** and **Prune**. Vertices with too many bones get a warning ring.
5. Tick **Heat map** to see how strongly the bones selected in the Bones list hold the mesh: blue is none, green half and red full. It shows at a glance where a weight fades too fast or leaks into the wrong part.

## 6. Constraints (optional)

Right-click a bone in the Tree and choose **New Constraint**:

- **IK (selected bones -> this target)**: select one or two bones (for example thigh and shin), then right-click the target bone. Dragging the target bends the limb. Softness, stretch and compress are in Properties.
- **Transform (selected bones -> this target)**: the selected bones copy the target's rotation, position, scale or shear.
- **Physics (this bone)**: the bone swings and settles on its own (hair, tails, capes). **Simulate** and **Reset** are in Properties.

Bones that a constraint moves (IK, transform, path or physics) turn hollow in the viewport, and so does their icon in the Tree. So you see at a glance why a bone does not follow your hand. The target stays solid: that is the one to drag.

The tree's right-click menu also adds attachments such as **Bounding Box**, **Clipping**, **Path** and **Point**, plus new skins and slots.

## 7. Animate

1. Press **Ctrl+Tab** for **Animate** mode.
2. Click **+ New animation** in the dopesheet (or in the Animations panel) and name it, for example `walk`.
3. Turn on **Auto Key** (the red dot beside the play buttons): every change you make is keyed at the current frame. Without it, press **K** (key edited) or **L** (key active) after a change.
4. Move the playhead by clicking the dopesheet ruler, or with **R** / **F** (next / previous frame, Shift for 10), **W** / **S** (next / previous key) and **Q** / **E** (first / last key).
5. Press **D** to play and **A** to play backward. **[** and **]** set the loop start and end at the playhead.
6. In the dopesheet: drag keys to move them, box-select and drag the edges to scale a group, and right-click for **Copy**, **Paste at current frame**, **Delete** and easing (**Linear**, **Stepped**, **Ease In**, **Ease Out**, **Ease In-Out**). The **Filter** button (the funnel) opens a small panel with every kind of row: Rotate, Translate with X and Y, Scale, Shear, Inherit, colour, Attachment, Deform, Sequence, Event, Draw order and each kind of constraint. Click the ones you want to see; click one again to put it out. **Current tool** follows the tool you are using. The **Filter** button in the panel (or a right-click on the funnel) switches the filter off and on, and **Reset** shows everything again. The funnel is red while a filter is on.
   - Every small panel of the animation bar (ghosting options, ease presets, simplify, mirror, loop helper, audio, new keys and the view settings) rises right above its own button, like the filter.
7. In the **Graph** (Alt+G), drag the Bezier handles for exact easing. **New keys** in the dopesheet toolbar sets the curve every new key gets: **Linear**, **Stepped** or **Smooth**. A curve keeps its shape when you change a key's value or add a key inside it.
   - Drag in empty space to draw a box round keys and select them. With keys selected, a drag in empty space moves them up and down with their curve handles; hold **Ctrl** or **Shift** to draw another box instead. Click empty space to let go of them. A click on a key moves the playhead to it. **Settings > Graph** changes all of this.
8. **Onion skin** (I, or the onion button in the dopesheet) shows the poses before and after as faint tinted copies. Right-click the button to pick ghosts every few frames or **at keys**, before and/or after, how many, the opacity and the two colours.
9. **Simplify keys** (the wave button in the dopesheet) replaces dense keys, such as a key on every frame from a baked or generated motion, with the fewest smooth keys that follow the same motion. Pick the rows (selected keys, rows shown, or the whole animation) and a tolerance; it shows how many keys remain before you apply it. One undo step.
10. **Ease presets** (the curve button in the dopesheet, or **Ease presets** in the key right-click menu) give the selected keys a ready-made curve: Sine, Quad, Cubic and Expo in / out / in-out, and Back curves that overshoot. To keep a curve you shaped in the Graph, select its key, type a name and click **Save the selected key's curve**. It then shows under **My presets**; right-click one of yours to delete it.
11. **Mirror** (the mirror button) works on bones named in pairs: left/right, front/back, or ending in `_l` / `_r`. It can mirror the pose at the playhead, the whole animation as a new copy, or the whole animation in place. **Swap sides** suits a side view: for example, a walk gets the other step. **Flip left and right** suits a front view: the motion becomes its mirror image. Tick **Only the selected bones** to mirror one limb.
12. **Loop helper** (the loop button) lists the rows that do not end where they start. **Close the loop** copies each row's start to its end, and **Smooth the join** lets the motion carry through the loop point without stopping. **Offset** moves the rows of the selected keys a few frames later (or earlier, with a minus number) around the loop. This helps hair, tails and capes follow the body.
13. **Audio track** (the speaker button) adds a sound file (WAV, MP3, M4A...) to the animation. It plays in sync with playback and its waveform shows faintly behind the keys, for lip sync and timing to music. You can set the frame where it starts, the volume and mute.
14. **Animation layers** (the layers button, or **Window > Animation Layers**) play other animations under the one you edit. Bones you key follow your animation, and the rest of the body follows the layers. For example, use walk as a layer and key only the arm for a wave. Each layer has an amount and an **Add** option for small offsets such as breathing. The bone list next to them limits a layer to part of the body: tick `chest`, for example, and only the chest and everything on it follow the layer. **Use the selected bones** takes what you selected in the viewport or tree. Games can do the same with track masks (see the [runtime guide](runtimes/USER_GUIDE.md)). On a new, empty animation, **Play** runs for the length of the longest layer. **Bake to New Animation** turns what you see into one animation, keyed every frame and then simplified.
15. **Pose library** (the diamond button, or **Window > Pose Library**) keeps poses to use again in any animation: a fist, a smile, a landing. It works in Animate mode with an animation chosen; in Setup mode the panel has a button that takes you there. Pose the character, type a name and click **Save Pose** (or press Enter). To use it, move the playhead to a frame and click the saved pose. With **Auto Key** on it is keyed at once. With Auto Key off, click **Key Pose** at the bottom of the panel (or press **K**) to keep it: a pose that is not keyed goes away when you move the playhead. **Strength** goes only part of the way, so 50% is halfway to the pose. **Selected bones only** saves or applies just a hand or a face. Right-click a pose to rename it or update it from the current pose, and use the bin to delete it. Every step can be undone, and the poses are saved with the project. A pose holds bones only, not images or colours.
16. **Reference layers** (**Window > Reference Layers**) show a picture, a numbered image sequence (`run_001.png`, `run_002.png`...) or a video (MP4, MOV, AVI...) behind or in front of the character to animate over. You can set its position, scale, rotation, opacity and the frame where it starts. Tick **Transform on the canvas** to get a box around the picture or video in the viewport: drag inside it to move, a corner to resize, a side to stretch, the round knob (or just outside a corner) to turn. **Shift** resizes a corner freely, moves in a straight line and turns in steps of 15°; **Alt** resizes about the centre; **Esc** cancels the drag. While the box is on, a click inside it takes the picture, not the bones under it, so untick it when you are done. **Reset Position** puts the picture back as when it was added: in the middle of the view, upright, unstretched and at a size that fits. Reference layers, the audio track and animation layers are saved with the project, are left out of every export, and can be undone with Ctrl+Z like any other change.
17. **Y** and **T** switch to the next or previous animation.
18. **Page Down** and **Page Up** show the next or previous image of the same folder, for mouth shapes, blinks or hands. Put them in one folder (`mouth/m1.png`, `mouth/m2.png`, ...) and select the image. Animate mode keys the change; a new image takes the place, angle and scale of the one shown.

### No time? Use the Motion Library

**Edit > Motion Library...** (or **+ From Motion Library...** next to **+ New animation**) adds ready-made **Idle**, **Walk**, **Run**, **Jump**, **Wave**, **Nod** and **Hit** animations made for your rig. It finds the hips, torso, head, arms, legs and flowing parts by name or by shape, so rigs with names like `bone2`, or a spine of several bones, work too.

- Set **Speed**, **Strength** and **Facing**, and whether **capes, hair and tails follow through**.
- Click **Add**. Each motion is a normal animation you can change key by key. One Ctrl+Z removes them all.

### State machine and transition blending (for games)

**Window > State Machine** shows how a game switches between animations: idle to walk, any state to jump. The graph is on the left, on a dot grid; a live preview of the character and the settings are on the right, so everything stays in one window. (In a narrow window the right side moves under the graph.)

![The State Machine window: a move state that blends idle, walk and run, a jump state, and the live preview](images/state-machine.png)

In the picture: **move** blends idle, walk and run by `speed` (1.50 is halfway between walking and running). The `jump` trigger starts the jump, and `exit 1.00` goes back to **move** when it has finished.

- **Add states:** right-click the graph and pick an animation. Each animation has its own colour, so you can see at a glance what a state plays. Drag a state to move it. The green **Entry** tag marks the state the machine starts in.
- **Blend states** mix several animations along a number, so the character goes smoothly from standing to walking to running. Select a state, set **Plays** to **A blend**, choose the **Parameter** (one called `speed` is made if you have none) and give each animation the value where it plays alone: idle at 0, walk at 1, run at 2. Between the values the two nearest animations are mixed and kept in step. Drag the parameter's slider to see it in the preview.
- **Draw arrows:** hover a state, then drag from the dot on its right edge onto another state. (Right-click a state > **Add Transition** works too.) Arrows that go both ways bend apart, and each arrow shows its conditions, like `speed > 0.1`, `jump` or `exit 0.90`. Click an arrow to select it; **Delete**, or right-click > **Delete Transition**, removes it.
- **Move around:** drag empty space (or use the middle mouse button) to pan, use the mouse wheel to zoom, and press **Fit** or double-click empty space to see every state.
- **Parameters** are the values your game sets: **Bool**, **Trigger**, **Float** and **Int**. Add one with **+**; the coloured mark before the name shows its type, and the bin removes it. A transition is taken when all its conditions pass, for example `speed > 0.1` or `jump triggered`. A trigger is used up by the transition it fires.
- **Exit time** makes a transition wait until that part of the animation has played (each loop for looping states). **Mix** is the crossfade in seconds. **Interruptible** lets other transitions cut the crossfade short.
- **The preview** at the top right always shows something useful: the selected state's animation, the selected arrow's crossfade, or, while the machine runs, the live result. A chip names what is shown, and a thin bar shows how far a crossfade has got. **Speed** under it slows down or speeds up the preview. Drag the preview to move the view, use the mouse wheel to zoom, and double-click it to see the whole character again.
- **Play** runs the machine. Drag the parameter sliders and press **Fire** for triggers while it plays; the current state glows green, the running arrow turns green with a moving dot, and the preview shows **Live**.
- **Blend preview:** with an arrow selected and the machine stopped, drag **Blend** to scrub through the crossfade, set **From time** (where the first animation is when it starts), or click **Play Transition** to watch it again and again. **Ghosts** adds faint red and blue copies of the two poses.
- **Undo:** Ctrl+Z takes back any change here (a deleted state comes back with its arrows), and Ctrl+Shift+Z or Ctrl+Y does it again. A whole drag, slider move or rename is one step. In 0.3.0 and older, state machine changes cannot be undone yet.
- A state whose animation was deleted shows in red. Renaming an animation updates the states.
- The machine is saved with the project. **Export JSON** (and binary) also writes `name.states.json` next to the skeleton, with the states, transitions, parameters and a table of mix times for each pair of animations. **Export to Game Engine** writes it too, and all the runtimes can play it: your game only sets the parameters. See [State machines](https://divyash93.github.io/Osteon2D/runtime-guide.html#state-machines) in the runtime guide.

### Ragdoll: fall, throw, take a hit

> Not in the download yet: this comes with the next version.

The character goes limp: it falls, is thrown or takes a hit, and gets up again. Open **Window > Ragdoll** (or the ragdoll button in the dopesheet).

1. Click **Make Ragdoll**. Osteon finds the body, arms, legs and head, and gives each a shape, a weight and joint limits.
2. Click **Start Test**. The character falls from the pose you see. Drag it with the mouse to pull and throw it.
3. Click **Get Up** to blend back into the animation, or **Stop Test** (Esc) to go back.

![The Ragdoll window: the body parts on the character, and the joint limit of the thigh as an orange arc](images/ragdoll.png)

**What the test shows** (the list at the top):

- **Fall down:** the whole body goes limp. **First push** gives it speed at the start. **Mouse** can also be **Hit**: drag an arrow to knock a part.
- **One part goes limp:** the selected part and everything below it, like a broken arm. The rest stays animated.
- **Take a hit:** drag an arrow from a part. It is knocked back, and the body springs back into the animation.

**Keep as Animation** turns the last fall, your throws included, into a normal animation with keys. One Ctrl+Z removes it.

**Change the parts** with **Show and edit in the viewport** on: drag a shape to move it, its squares to resize or turn it, and the orange dots to set how far the joint turns. In the window each part has:

- **Shape:** capsule, box or circle.
- **Weight:** only the balance between the parts matters. Heavy hips and light hands fall best.
- **Friction** and **Bounce.**
- **Muscle:** 0 is limp. More pulls the part toward the animation, for a body that still fights.
- **Limit the joint:** how far it turns from the setup pose, in degrees.

**Whole body** sets gravity, air drag, how long the joints keep swinging, and all muscles at once.

Good to know:

- Bones without a part follow the part above them. Hair and capes with physics keep swinging in the fall.
- The parts of one character do not bump into each other; the joint limits keep the pose natural.
- The ragdoll is saved with the project. **Export JSON** and **Export to Game Engine** also write `name.ragdoll.json`, and all the runtimes play it the same way. See [Ragdoll](https://divyash93.github.io/Osteon2D/runtime-guide.html#ragdoll) in the runtime guide.

### Root motion (for games)

A walk or run that moves the character forward can play **in place**, and the game moves the character by the same amount. Open **Window > Root Motion** (or the arrows button in the dopesheet).

- **Bone** is the bone that carries the body. The default is the first child of the root that moves, usually **hips**. If the feet IK targets hang from the root, pick **root**.
- Tick the **Axes** to use: **X** for walking and running, **Y** too for climbing or jumping forward.
- **Linear (keep bob)** takes out only the steady travel from start to end; the bob and the push of each step stay. **All motion** takes out all of the bone's motion on those axes.
- The window shows the **Distance per loop** and the **Speed** in units per second. Use the speed to set how fast the game moves the character.
- **Make In Place** changes the current animation and any other selected animations. It is one undo step. **Restore Travel** puts the travel back.
- **Preview travel** plays the animation in the **Preview** view, moving forward over several loops above a ground line with marks. Feet that slide on the ground show up at once.
- The chosen bone, axes and mode are saved with the project. The runtimes can also read the travel from any exported animation (see the runtime guide, "Root motion").

### Hitboxes and hurtboxes (for fighting and action games)

A **hitbox** deals damage and a **hurtbox** takes it. Both are bounding boxes with a name prefix: `hit_` for a hitbox (red), `hurt_` for a hurtbox (blue) and `push_` for a pushbox that keeps bodies apart (yellow).

- Select a bone and choose **Edit > Add Hitbox** or **Edit > Add Hurtbox**. The bone's **New** menu in the tree also has **Hitbox**, **Hurtbox** and **Pushbox**. You get a new slot with a box that fits the bone's images, or the part of a weighted mesh that follows the bone. It is named after the bone, for example `hit_hand`. It is one undo step.
- Shape the box like any bounding box (**Edit vertices**). Rename a box to change its kind; any bounding box whose name (or slot name) starts with `hit_`, `hurt_` or `push_` counts.
- **Boxes** in the viewport toolbar shows the boxes filled in their colour, also while you animate. Adding a box turns it on. A box only shows on the frames where its slot shows it.
- **Active frames**: in Animate mode, select a box and set the first and last frame, then click **Set active frames**. The box is keyed on at the first frame and off after the last. It is one undo step. Set another range to add a second hit. **From playhead** starts the range at the current frame.
- A hitbox you key in animations should usually be off in the setup pose: untick **Shown in setup pose** in its Properties. Otherwise it is active in every animation that does not key it.
- The export keeps the names, and the colours too when **Nonessential** is ticked. In the game, read the boxes each frame and test them against each other: `skeleton.getBoxes("hit_")` and `overlaps(a, b)` in the web runtime, `OsteonBoxes.get_boxes()` in Godot, `Boxes.GetBoxes()` / `GetWorldBoxes()` in Unity, `osteon_skeleton_slot_box()` in C (see the runtime guide, "Hitboxes and hurtboxes").

## 8. Skins and events

- **Skins** let one skeleton wear different outfits. Add a skin in the Skins panel, select it, then add attachments for it. **.** and **,** switch skins in the viewport.
- **Events** are named markers in an animation (`footstep`, `hit`) that your game receives while it plays. Add one in the Events panel, then key it on the dopesheet. An event can carry an audio file; Osteon plays it during preview when **Play event audio** is on in Settings.

## 9. Save and stay safe

- **Ctrl+O** opens the **Open Project** window: your recent projects on the left, their folders on the right. The star keeps a project or folder at the top, **+** adds a folder, and a click on a folder looks for a project in it. Type to filter, pick with the arrow keys, Enter opens; you can also paste a path. Right-click a row to show it in Explorer or take it off the list. **Browse**, or **Ctrl+Shift+O** from the editor, goes straight to the Windows file window.
- **Ctrl+S** saves an `.ost` project, **Ctrl+Shift+S** saves a copy under a new name.
- **UI scale** (Settings > User interface) makes text, buttons and panels smaller or larger, from 75% to 150%. **Tool panel size**, on the same page, sets only the tool panels at the bottom of the viewport: 1 small, 2 medium (the default), 3 large.
- **Auto-save** writes a recovery copy every 30 seconds while there are unsaved changes (Settings > Files). If Osteon closes unexpectedly, it offers that copy the next time it starts, and writes a crash report you can attach to a bug report.
- **File > Project History...** lists the copies kept by each save. **Restore this version** opens one as unsaved changes; your file only changes when you save.
- Every edit can be undone: Ctrl+Z, and Ctrl+Shift+Z or Ctrl+Y to redo.
- Check the **Problems** panel (Alt+B) before you export. It lists missing images, empty or zero-length animations, duplicate names, images too large for phones, and damaged data.

## 10. Export

**File > Export...** (Ctrl+E) has one dialog for everything. A bar shows how far the export has come. When it is done you see **All files exported**, the number of files and a button that opens the folder. If a file could not be written, it says so and why.


| Type | What you get | Use it for |
|---|---|---|
| **JSON** | The skeleton in the Spine JSON layout (**Spine 4.2** for runtimes, or **Spine 4.3** for the newer editor) | Games, with the [runtimes](https://divyash93.github.io/Osteon2D/runtime-guide.html) |
| **Binary** | A compact `.skel` file (**experimental**; the Osteon runtimes do not read it yet) | Tools that need `.skel` |
| **HTML** | One web page with the player, the skeleton and the images inside, with optional controls | Sharing with anyone who has a browser |
| **GIF**, **PNG**, **APNG**, **WEBP**, **AWEBP**, **JPEG** | Images or animated images of the animation | Social media, portfolios, stores |
| **Sprite sheet** | All frames on one image, or several pages, with a PixiJS / Phaser JSON | Engines without skeletal animation |
| **MP4** | H.264 video with the animation's sound track | Social media, stores, trailers |
| **AVI**, **MOV** | Video, with a transparent background if you want | Editing, putting the character over other video |
| **Lottie** | A Lottie JSON animation (`name-lottie.json`) | Apps and websites that use Lottie |

The image and video types export the **Current pose**, the **Animation**, or **All animations**, with size, frame range, smoothing and anti-aliasing. **Defaults** restores the settings.

**Background** can be **Transparent** (where the format keeps it), a **Colour**, an **Image** you pick (**Fit**, **Fill**, **Stretch** or **Centre** in the frame), or your **Reference layers**, drawn exactly as in the viewport and in time with each frame. For a transparent video use **MOV** (PNG) or **AVI** (Uncompressed): choose **Background > Transparent**. MOV files are much smaller. MP4 cannot be transparent. A normal video player shows the transparent part black; a video editor shows what is behind it. Tick **Fit the frame to the background** to make the export area cover the reference layers too.

**Sprite sheet** options: **Pack** in a **Grid** or **Tight** (frames of different sizes fitted together), **Trim** empty space around each frame, **Remove duplicates**, **Extrude** edge pixels (stops thin lines at frame edges in games), a **Max size** with extra pages when frames do not fit, **Power of two** sizes, **JSON Hash** or **JSON Array** format, and **All in one sheet** for every animation together.

Then pack the images: **File > Texture Packer...** (Ctrl+P) writes `name.atlas` plus its PNG pages from your images folder. Give the atlas the same name as the skeleton (`hero.json` and `hero.atlas`). **Texture Unpacker...** turns an atlas back into single images.

### Export to Unity or Godot in one click

**File > Export to Game Engine...** puts the character straight into your game project.

1. Pick **Unity** or **Godot**, and your **Game project** folder with **...** (the folder with `Assets` and `ProjectSettings` for Unity, or with `project.godot` for Godot). Other folders are refused.
2. Check the **Name**, the **Target folder** (empty means `Assets/Osteon2D/<name>` for Unity, `res://osteon2d/<name>` for Godot), the **Start animation** and the **Scale**.
3. Click **Export**. Osteon writes `<name>.json`, `<name>.atlas` and its PNG pages. With **Install the runtime if missing**, it also copies the Osteon2D runtime into the project when it is not there.
   - **Godot:** the addon goes into `res://addons/osteon2d` and is enabled in `project.godot`. A ready scene `<name>.tscn` plays the start animation: open it, or drag it into your level.
   - **Unity:** the package goes into `Packages/com.osteon2d.runtime`. When you switch to Unity, it makes `<name>_SkeletonData.asset` and `<name>.prefab` in the target folder: drag the prefab into a scene.

The project remembers its game folder, so the next time it is one click. Exporting again only rewrites Osteon's own files; your scene and prefab changes are kept, and nothing is deleted. **Open folder** shows the files.

If the skeleton uses something the game runtimes cannot play yet (path constraints, slider constraints or Spine 4.3 property links), the export windows say so in yellow before you export. Bake those motions to keys, or leave them out. The **Problems** panel also warns when constraints follow each other in a circle, which makes bones shake.

### Share as a link

**File > Share Link...** makes a link that plays the animation in any browser, with the animation and skin pickers if you want them. Choose the animation that plays first, then **Make Link** and **Copy Link** (or **Open in Browser** to check it).

Everything is packed into the link itself, after the `#`: nothing is uploaded and browsers never send that part to a server. Anyone who has the link can watch the animation. Images make links long: lower **Image size** for a shorter link (50% is usually a quarter of the length). Browsers and email take long links; some chat apps cut them, so for those send an **HTML** export instead.

## 11. Play it in your game

Download the runtime for your engine from the same [Releases page](https://github.com/Divyash93/Osteon2D/releases/latest):

| Engine | File | Install |
|---|---|---|
| **Unity** 2021.3+ | `com.osteon2d.runtime-<version>.tgz` | Window > Package Manager > **+** > **Add package from tarball...**, or **Add package from git URL...** with `https://github.com/Divyash93/Osteon2D.git?path=runtimes/unity/com.osteon2d.runtime#v0.3.3` |
| **Godot** 4.3+ | `Osteon2D-Godot-<version>.zip` | Unzip into your project, so you have `res://addons/osteon2d/` |
| **Web** (WebGL, PixiJS 8, Phaser 3) | `Osteon2D-Web-<version>.zip` | Copy the `.js` files into your site; open `player.html` to try it |
| **C / C++** (SDL 3, raylib, any engine) | `Osteon2D-C-<version>.zip` | Add `osteon.h` (and `osteon_sdl.h` or `osteon_raylib.h`) to your project |

Copy the exported `.json`, `.atlas` and `.png` files into your game, then follow the [runtime guide](https://divyash93.github.io/Osteon2D/runtime-guide.html): showing a character, playing and mixing animations from code, switching skins, receiving events and attaching objects to bones.

## 12. Settings

**File > Settings...** (F12):

- **Files**: auto-save and its interval, project history (how many versions to keep), and the settings folder.
- **General**: event audio, the splash screen, the Home window, update checks, and resetting the window layout.
- **User interface**: theme (dark or light), UI scale, language (English, Español, Français, Deutsch, Português (BR), हिन्दी, 简体中文, 日本語), default frames per second, Auto Key on by default, tool panel size and opacity, bone colour, gizmo size, mesh vertex display and tree indentation.
- **Viewport**: background, axes, rulers, image names, which items can be clicked, and ghosting.
- **Behavior**: how the mouse, the wheel and the panels react.
- **Dopesheet** and **Graph**: row height, the curve of new keys, and what a click or a drag does.

The look is the same everywhere: soft greys, one blue for everything selected or switched on, and the same spacing in every window. Choose the dark or the light one under **User interface > Theme**. A canvas background you never changed takes the new colours; one you chose yourself stays as it is.

**User interface**

| Setting | What it does |
|---|---|
| **Font size** | Small, Medium or Large text. UI scale changes everything; this changes the text alone. |
| **Fewer timeline ticks** | On: the frame ruler counts in steps of 1, 2, 5 and 10. Off: in steps that divide a second evenly, with more numbers. |
| **Tool panels - Animate** and **- Setup** | Where the tool panels sit in each mode. **Left** or **Right**: stacked at that side of the viewport, with the zoom slider on the free side. **Bottom**: in a row along the bottom. Changing this also puts panels you dragged back in line. |
| **Tool panel names** | Show the names on the tool buttons always, never, or automatically: they hide when the panels no longer fit in one row. |
| **Tree colors** | Bones you gave a colour of their own have it in the Tree too. |

**Viewport**

| Setting | What it does |
|---|---|
| **Background** and **Checker size** | Checkers, one colour (A), or a gradient from colour A at the top to colour B at the bottom. The size of the checkers is in units: they shrink and grow with the character when you zoom. |
| **Backface culling** | Parts of an image or mesh that face away, so they show mirrored, are not drawn. |
| **Bone scale** | How thick bones are drawn, from 25% to 300%, for very small or very large characters. |
| **Breadcrumbs** | How many parents are named above the tool panels for the selected item. |
| **Highlight images** and **Highlight smoothing** | The outline round images you hover or select. Without smoothing it follows the image's own pixels. |
| **Missing images** | Shows a red box where an image file cannot be loaded. |
| **Anti-aliasing** | Smooths the edges of images and meshes: none, 2x, 4x or 8x. |
| **Pixel grid** | Zoomed in, the character is drawn with one pixel per unit, to see how it looks as pixel art. |
| **Smoothing** | How much images are smoothed when they are drawn larger, from 0 to 10. Use 0 for pixel art. **Sharper when small** keeps images clear when you zoom out. **Keep edges** leaves the see-through edges of images crisp. |

These change only what you see in the editor, not your exports.

**Behavior**

| Setting | What it does |
|---|---|
| **Delete confirmation** | Ask before every delete. Off: Osteon asks only when other items would go too. |
| **Double click shortcuts** | Turn off what a double click does (rename an animation, deselect in the viewport, delete a key) if a pen tablet triggers it by accident. |
| **Interface animations** | Panels slide open, and zoom to fit glides. |
| **Middle mouse pans** | The middle mouse button moves the view. Off: it draws a selection box in the viewport, the dopesheet and the graph. |
| **Pan momentum** | The canvas goes on moving for a moment after a fast pan. |
| **Smooth scrolling** | Scrolling and zooming with the wheel glide instead of jumping. |
| **Tooltips** | Explain a button after you rest on it for a moment. **F1** shows the tooltip at once, also when this is off. With no tooltip to show, F1 opens the hotkeys. |
| **Zoom to mouse** | The wheel zooms at the mouse pointer. Off: at the middle of the viewport. |

**Dopesheet and Graph**

| Setting | What it does |
|---|---|
| **Box select pause** | After you draw a selection box, clicks in empty space are ignored for a moment, so you do not lose the selection by accident. |
| **Jump to frame** | A click in empty space moves the playhead there. |
| **Jump to key** | A click on a key moves the playhead to it. |
| **Drag to edit** (Graph) | With keys selected, a drag in empty space moves them up and down. Off: a drag always draws a box. |
| **Curve of new keys** (Dopesheet) | **Last chosen** gives new keys the curve you last gave to a key. |
| **Row height** (Dopesheet) | Now also sets the rows of the graph's list. |

**Defaults** at the bottom puts every setting back.

## 13. Getting help

- Bugs and ideas: [GitHub Issues](https://github.com/Divyash93/Osteon2D/issues). Please attach the crash report if Osteon closed unexpectedly.
