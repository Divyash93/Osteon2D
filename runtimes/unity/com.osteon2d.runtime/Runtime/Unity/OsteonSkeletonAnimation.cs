using System;
using System.Collections.Generic;
using UnityEngine;
using UnityEngine.Rendering;

namespace Osteon2D
{
    /// <summary>
    /// Draws and animates an Osteon2D skeleton with a MeshRenderer. Add it to a GameObject, assign a Skeleton Data asset and an
    /// initial animation, or drive it from code through <see cref="State"/> and <see cref="Skeleton"/>.
    /// </summary>
    [ExecuteAlways]
    [DisallowMultipleComponent]
    [RequireComponent(typeof(MeshFilter), typeof(MeshRenderer))]
    [AddComponentMenu("Osteon2D/Skeleton Animation")]
    public class OsteonSkeletonAnimation : MonoBehaviour
    {
        public enum UpdateMode { Update, LateUpdate, FixedUpdate, Manual }

        [Header("Skeleton")]
        public OsteonSkeletonDataAsset skeletonDataAsset;
        public string initialSkin = "default";
        public string animationName;
        public bool loop = true;
        public float timeScale = 1f;
        [Tooltip("Play the state machine of the Skeleton Data asset instead of one animation. Set its parameters with SetFloat, SetBool, SetInt and SetTrigger.")]
        public bool useStateMachine = false;
        [Tooltip("How much physics constraints (hair, clothes) react when this object moves in the scene. 0: only to the animation.")]
        [Range(0f, 1f)] public float movementPhysics = 1f;
        [Tooltip("When playing in the editor outside play mode the pose is built from the setup pose or the chosen animation at time 0.")]
        public bool previewInEditMode = true;

        [Header("Rendering")]
        public UpdateMode updateMode = UpdateMode.Update;
        public bool tintBlack = false;
        public bool clipping = true;
        public bool flipX, flipY;
        [Tooltip("Sorting layer / order of the MeshRenderer.")]
        public string sortingLayerName = "Default";
        public int sortingOrder = 0;

        /// <summary>Fired for every animation event the playhead passes: (track index, event).</summary>
        public event Action<int, FiredEvent> AnimationEvent;
        /// <summary>Fired when an animation reaches its end: (track index, animation name). Once for an animation that does not loop, every pass for one that does.</summary>
        public event Action<int, string> AnimationCompleted;
        /// <summary>Fired when the state machine enters or leaves a state, with the state's name.</summary>
        public event Action<string> StateEntered, StateExited;
        /// <summary>Called after the pose and world transforms were updated, before the mesh is built. Use it to move bones.</summary>
        public event Action<OsteonSkeletonAnimation> UpdateWorld;
        /// <summary>Called after the animations were applied, before the world transforms: change local bone transforms here (OsteonRootMotion does).</summary>
        public event Action<OsteonSkeletonAnimation> UpdateLocal;
        /// <summary>Called right before the world transforms, with the time that passed (OsteonRagdoll moves the body here).</summary>
        public event Action<OsteonSkeletonAnimation, float> BeforeWorldTransform;
        /// <summary>While true the animation or state machine waits (OsteonRagdoll sets it while the body is limp).</summary>
        [NonSerialized] public bool holdAnimation;
        /// <summary>Called after the mesh was rebuilt.</summary>
        public event Action<OsteonSkeletonAnimation> MeshRebuilt;

        public Skeleton Skeleton { get; private set; }
        public AnimationState State { get; private set; }
        /// <summary>The running state machine, or null (see <see cref="useStateMachine"/>).</summary>
        public StateMachineRunner StateMachine { get; private set; }
        public SkeletonData Data { get { return Skeleton != null ? Skeleton.data : null; } }

        Mesh mesh;
        MeshFilter meshFilter;
        MeshRenderer meshRenderer;
        MeshBuilder builder;
        readonly List<Vector3> verts = new List<Vector3>();
        readonly List<Vector2> uvList = new List<Vector2>();
        readonly List<Vector2> dark1 = new List<Vector2>();
        readonly List<Vector2> dark2 = new List<Vector2>();
        readonly List<Color32> cols = new List<Color32>();
        readonly List<int> tris = new List<int>();
        Material[] materialCache = new Material[0];
        Vector3 lastPosition;
        bool hasLastPosition;

        void OnEnable() { Initialize(false); }
        void Start() { if (Application.isPlaying && Skeleton == null) Initialize(true); }

        void OnDestroy()
        {
            if (mesh != null) { if (Application.isPlaying) Destroy(mesh); else DestroyImmediate(mesh); }
        }

        /// <summary>(Re)builds the skeleton, animation state and mesh from the data asset.</summary>
        public void Initialize(bool overwrite)
        {
            if (!overwrite && Skeleton != null) return;
            if (skeletonDataAsset == null || skeletonDataAsset.skeletonJson == null || skeletonDataAsset.atlasText == null) return;
            try
            {
                var data = skeletonDataAsset.GetSkeletonData();
                Skeleton = new Skeleton(data) { scaleX = flipX ? -1 : 1, scaleY = flipY ? -1 : 1 };
                if (!string.IsNullOrEmpty(initialSkin) && data.FindSkin(initialSkin) >= 0) Skeleton.SetSkin(initialSkin);
                State = new AnimationState(data) { defaultMix = skeletonDataAsset.defaultMix };
                State.onEvent = (track, e) => { if (AnimationEvent != null) AnimationEvent(track, e); };
                State.onComplete = (track, e) => { if (AnimationCompleted != null) AnimationCompleted(track, data.animations[e.animation].name); };
                var machine = useStateMachine ? skeletonDataAsset.GetStateMachine() : null;
                StateMachine = machine != null ? new StateMachineRunner(machine) : null;
                if (StateMachine != null)
                {
                    StateMachine.onEnter = n => { if (StateEntered != null) StateEntered(n); };
                    StateMachine.onExit = n => { if (StateExited != null) StateExited(n); };
                }
                hasLastPosition = false;
                if (StateMachine == null && !string.IsNullOrEmpty(animationName) && data.FindAnimation(animationName) >= 0) State.SetAnimation(0, animationName, loop);
                builder = new MeshBuilder(skeletonDataAsset.GetAtlas()) { tintBlack = tintBlack, useClipping = clipping };
                meshFilter = GetComponent<MeshFilter>();
                meshRenderer = GetComponent<MeshRenderer>();
                if (mesh == null) { mesh = new Mesh { name = "Osteon2D Mesh" }; mesh.MarkDynamic(); mesh.indexFormat = IndexFormat.UInt32; }
                meshFilter.sharedMesh = mesh;
                meshRenderer.sortingLayerName = sortingLayerName;
                meshRenderer.sortingOrder = sortingOrder;
                Skeleton.SetToSetupPose();
                if (StateMachine != null) StateMachine.Update(0, State); else State.Update(0);
                State.Apply(Skeleton);
                Skeleton.UpdateWorldTransform();
                RebuildMesh();
            }
            catch (Exception e)
            {
                Debug.LogError("[Osteon2D] Could not load '" + skeletonDataAsset.name + "': " + e.Message, this);
                Skeleton = null;
            }
        }

        void Update()
        {
            if (!Application.isPlaying) { if (previewInEditMode && Skeleton == null) Initialize(true); return; }
            if (updateMode == UpdateMode.Update) Advance(Time.deltaTime);
        }
        void LateUpdate() { if (Application.isPlaying && updateMode == UpdateMode.LateUpdate) Advance(Time.deltaTime); }
        void FixedUpdate() { if (Application.isPlaying && updateMode == UpdateMode.FixedUpdate) Advance(Time.fixedDeltaTime); }

        /// <summary>Advances the animation by <paramref name="delta"/> seconds and refreshes the mesh.</summary>
        public void Advance(float delta)
        {
            if (Skeleton == null) { Initialize(false); if (Skeleton == null) return; }
            delta *= timeScale;
            if (!holdAnimation) { if (StateMachine != null) StateMachine.Update(delta, State); else State.Update(delta); }
            Skeleton.Update(delta);
            if (Skeleton.physics.Length > 0)
            {
                Vector3 position = transform.position;
                if (hasLastPosition && movementPhysics > 0)
                {
                    Vector3 moved = transform.InverseTransformVector(position - lastPosition);
                    float k = movementPhysics / skeletonDataAsset.scale;
                    Skeleton.PhysicsTranslate(moved.x * k, moved.y * k);
                }
                lastPosition = position; hasLastPosition = true;
            }
            Skeleton.SetBonesToSetupPose();
            Skeleton.SetSlotsToSetupPose();
            State.Apply(Skeleton);
            if (UpdateLocal != null) UpdateLocal(this);
            foreach (var kv in attachmentOverrides) Skeleton.slots[kv.Key].attachment = kv.Value;
            if (BeforeWorldTransform != null) BeforeWorldTransform(this, delta);
            Skeleton.UpdateWorldTransform();
            if (UpdateWorld != null) UpdateWorld(this);
            RebuildMesh();
        }

        /// <summary>Plays <paramref name="name"/> on a track, crossfading from what was playing there.</summary>
        public AnimationState.Entry Play(string name, bool loopAnimation = true, int track = 0)
        {
            if (Skeleton == null) Initialize(true);
            return State.SetAnimation(track, name, loopAnimation);
        }

        /// <summary>Queues <paramref name="name"/> after the animations already on the track. A delay of 0 starts it when the last one ends.</summary>
        public AnimationState.Entry PlayNext(string name, bool loopAnimation = true, int track = 0, float delay = 0)
        {
            if (Skeleton == null) Initialize(true);
            return State.AddAnimation(track, name, loopAnimation, delay);
        }

        /// <summary>The crossfade, in seconds, from one animation to another (the asset's default mix is used otherwise).</summary>
        public void SetMix(string from, string to, float duration) { State.SetMix(from, to, duration); }

        /// <summary>The state machine's current state, or an empty string.</summary>
        public string CurrentState { get { return StateMachine != null ? StateMachine.CurrentState : ""; } }
        public void SetBool(string parameter, bool value) { if (StateMachine != null) StateMachine.SetBool(parameter, value); }
        public void SetFloat(string parameter, float value) { if (StateMachine != null) StateMachine.SetFloat(parameter, value); }
        public void SetInt(string parameter, int value) { if (StateMachine != null) StateMachine.SetInt(parameter, value); }
        public void SetTrigger(string parameter) { if (StateMachine != null) StateMachine.SetTrigger(parameter); }

        /// <summary>Stops physics motion. Call it after teleporting the character, so its hair does not whip across the screen.</summary>
        public void ResetPhysics() { hasLastPosition = false; if (Skeleton != null) Skeleton.ResetPhysics(); }

        public void SetSkin(string name) { if (Skeleton != null) { Skeleton.SetSkin(name); } }
        /// <summary>Forces a slot's attachment (null or empty clears the override and lets the animation decide again).</summary>
        public void SetAttachment(string slotName, string attachmentName)
        {
            int i = Skeleton.data.FindSlot(slotName);
            if (i < 0) throw new ArgumentException("Slot not found: " + slotName);
            if (string.IsNullOrEmpty(attachmentName)) attachmentOverrides.Remove(i); else attachmentOverrides[i] = attachmentName;
        }
        readonly Dictionary<int, string> attachmentOverrides = new Dictionary<int, string>();

        /// <summary>Re-reads flip and scale options (call after changing flipX / flipY).</summary>
        public void ApplyFlip() { if (Skeleton != null) { Skeleton.scaleX = flipX ? -1 : 1; Skeleton.scaleY = flipY ? -1 : 1; } }

        /// <summary>Position of a bone's origin in world space.</summary>
        public Vector3 BoneWorldPosition(string boneName)
        {
            int i = Skeleton.data.FindBone(boneName);
            if (i < 0) throw new ArgumentException("Bone not found: " + boneName);
            var b = Skeleton.bones[i];
            float s = skeletonDataAsset.scale;
            return transform.TransformPoint(new Vector3(b.worldX * s, b.worldY * s, 0));
        }

        public void RebuildMesh()
        {
            if (builder == null || mesh == null) return;
            builder.tintBlack = tintBlack; builder.useClipping = clipping;
            builder.Build(Skeleton);
            float s = skeletonDataAsset.scale;
            int vc = builder.vertexCount;
            verts.Clear(); uvList.Clear(); cols.Clear(); dark1.Clear(); dark2.Clear();
            for (int i = 0; i < vc; i++)
            {
                verts.Add(new Vector3(builder.positions[i * 2] * s, builder.positions[i * 2 + 1] * s, 0f));
                uvList.Add(new Vector2(builder.uvs[i * 2], builder.uvs[i * 2 + 1]));
                var c = builder.colors[i];
                cols.Add(new Color32(ToByte(c.r), ToByte(c.g), ToByte(c.b), ToByte(c.a)));
                if (tintBlack) { var d = builder.darks[i]; dark1.Add(new Vector2(d.r, d.g)); dark2.Add(new Vector2(d.b, 1f)); }
            }
            mesh.Clear();
            mesh.SetVertices(verts);
            mesh.SetUVs(0, uvList);
            mesh.SetColors(cols);
            if (tintBlack) { mesh.SetUVs(1, dark1); mesh.SetUVs(2, dark2); }
            int sc = Math.Max(1, builder.subMeshes.Count);
            mesh.subMeshCount = sc;
            bool newMaterials = materialCache.Length != sc;
            if (newMaterials) materialCache = new Material[sc];
            for (int m = 0; m < builder.subMeshes.Count; m++)
            {
                var sm = builder.subMeshes[m];
                tris.Clear();
                for (int k = 0; k < sm.indexCount; k++) tris.Add(builder.indices[sm.startIndex + k]);
                mesh.SetTriangles(tris, m, false);
                newMaterials |= SetMaterial(m, skeletonDataAsset.GetMaterial(sm.page, sm.blend, tintBlack));
            }
            if (builder.subMeshes.Count == 0) { tris.Clear(); mesh.SetTriangles(tris, 0, false); newMaterials |= SetMaterial(0, skeletonDataAsset.GetMaterial(0, BlendMode.Normal, tintBlack)); }
            mesh.RecalculateBounds();
            if (newMaterials) meshRenderer.sharedMaterials = materialCache;
            if (MeshRebuilt != null) MeshRebuilt(this);
        }

        bool SetMaterial(int i, Material m) { if (materialCache[i] == m) return false; materialCache[i] = m; return true; }

        static byte ToByte(float v) { return (byte)Mathf.Clamp(Mathf.RoundToInt(v * 255f), 0, 255); }
    }
}
