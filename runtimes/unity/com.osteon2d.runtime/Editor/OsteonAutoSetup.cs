using System.Collections.Generic;
using System.IO;
using UnityEditor;
using UnityEngine;

namespace Osteon2D.Editor
{
    /// <summary>
    /// Osteon2D's File > Export to Game Engine writes name.json, name.atlas, the atlas page PNGs and a small
    /// name.osteonexport file into the project. When Unity imports that file, this sets the character up:
    /// a Skeleton Data asset (created once, refreshed by later exports) and a prefab ready to drag into a scene
    /// (created once and never overwritten, so changes made to it are kept). Nothing else is touched.
    /// </summary>
    public class OsteonAutoSetup : AssetPostprocessor
    {
        const string MarkerExtension = ".osteonexport";

        static void OnPostprocessAllAssets(string[] importedAssets, string[] deletedAssets, string[] movedAssets, string[] movedFromAssetPaths)
        {
            var markers = new List<string>();
            foreach (var p in importedAssets)
                if (p.ToLowerInvariant().EndsWith(MarkerExtension)) markers.Add(p);
            if (markers.Count == 0) return;
            // Assets cannot be created while an import is running: do it right after.
            EditorApplication.delayCall += () => { foreach (var m in markers) Setup(m); };
        }

        /// <summary>The marker is "key=value" lines: skeleton, atlas, states, animation, skin. Lines starting with # are comments.</summary>
        static Dictionary<string, string> ReadMarker(string path)
        {
            var values = new Dictionary<string, string>();
            foreach (var raw in File.ReadAllLines(path))
            {
                string line = raw.Trim();
                if (line.Length == 0 || line[0] == '#') continue;
                int eq = line.IndexOf('=');
                if (eq > 0) values[line.Substring(0, eq).Trim()] = line.Substring(eq + 1).Trim();
            }
            return values;
        }

        static string Value(Dictionary<string, string> values, string key, string fallback)
        {
            string v;
            return values.TryGetValue(key, out v) && v.Length > 0 ? v : fallback;
        }

        /// <summary>Creates or refreshes the Skeleton Data asset next to the marker, and creates the prefab if there is none.</summary>
        public static void Setup(string markerPath)
        {
            if (!File.Exists(markerPath)) return;
            Dictionary<string, string> values;
            try { values = ReadMarker(markerPath); }
            catch (IOException e) { Debug.LogWarning("[Osteon2D] Cannot read " + markerPath + ": " + e.Message); return; }
            string dir = Path.GetDirectoryName(markerPath).Replace('\\', '/');
            string baseName = Path.GetFileNameWithoutExtension(markerPath);
            string skeletonPath = dir + "/" + Value(values, "skeleton", baseName + ".json");
            string atlasPath = dir + "/" + Value(values, "atlas", baseName + ".atlas");
            var skeleton = AssetDatabase.LoadAssetAtPath<TextAsset>(skeletonPath);
            var atlas = AssetDatabase.LoadAssetAtPath<TextAsset>(atlasPath);
            if (skeleton == null || atlas == null)
            {
                Debug.LogWarning("[Osteon2D] " + markerPath + ": " + (skeleton == null ? skeletonPath : atlasPath) + " was not found. Export again from Osteon2D.");
                return;
            }
            var shader = Shader.Find(OsteonSkeletonDataAsset.DefaultShaderName);
            var tintShader = Shader.Find(OsteonSkeletonDataAsset.TintBlackShaderName);
            if (shader == null)
            {
                Debug.LogWarning("[Osteon2D] The shader '" + OsteonSkeletonDataAsset.DefaultShaderName + "' was not found yet; select " + markerPath + " and use Reimport once the package has compiled.");
                return;
            }

            string dataPath = dir + "/" + baseName + "_SkeletonData.asset";
            var asset = AssetDatabase.LoadAssetAtPath<OsteonSkeletonDataAsset>(dataPath);
            bool created = asset == null;
            if (created)
            {
                asset = ScriptableObject.CreateInstance<OsteonSkeletonDataAsset>();
                AssetDatabase.CreateAsset(asset, dataPath);
            }
            int fixedTextures;
            var missing = OsteonCreateAssets.FillSkeletonData(asset, skeleton, atlas, shader, tintShader, baseName, out fixedTextures);
            if (missing.Count > 0)
                Debug.LogWarning("[Osteon2D] These atlas page images were not found next to " + atlasPath + ": " + string.Join(", ", missing.ToArray()));

            var states = AssetDatabase.LoadAssetAtPath<TextAsset>(dir + "/" + Value(values, "states", baseName + ".states.json"));
            if (states != null && asset.stateMachineJson != states) { asset.stateMachineJson = states; EditorUtility.SetDirty(asset); AssetDatabase.SaveAssets(); }
            if (asset.stateMachineJson != null) asset.GetStateMachine(true);
            var ragdoll = AssetDatabase.LoadAssetAtPath<TextAsset>(dir + "/" + Value(values, "ragdoll", baseName + ".ragdoll.json"));
            if (ragdoll != null && asset.ragdollJson != ragdoll) { asset.ragdollJson = ragdoll; EditorUtility.SetDirty(asset); AssetDatabase.SaveAssets(); }
            if (asset.ragdollJson != null) asset.GetRagdoll(true);

            string prefabPath = dir + "/" + baseName + ".prefab";
            bool prefabCreated = false;
            if (AssetDatabase.LoadAssetAtPath<GameObject>(prefabPath) == null)
            {
                var go = new GameObject(baseName);
                var anim = go.AddComponent<OsteonSkeletonAnimation>();
                anim.skeletonDataAsset = asset;
                anim.initialSkin = Value(values, "skin", "default");
                anim.animationName = Value(values, "animation", "");
                anim.useStateMachine = asset.stateMachineJson != null;
                if (asset.ragdollJson != null) go.AddComponent<OsteonRagdoll>();
                PrefabUtility.SaveAsPrefabAsset(go, prefabPath);
                Object.DestroyImmediate(go);
                prefabCreated = true;
            }
            else
            {
                // Characters already in open scenes keep the skeleton they loaded; rebuild them from the new files.
                foreach (var a in Object.FindObjectsOfType<OsteonSkeletonAnimation>())
                    if (a.skeletonDataAsset == asset) a.Initialize(true);
            }
            Debug.Log("[Osteon2D] " + (created ? "Created " : "Updated ") + dataPath + (prefabCreated ? " and " + prefabPath + ". Drag the prefab into a scene." : "."));
        }
    }
}
