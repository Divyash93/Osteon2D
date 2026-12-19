// Animation playback: applying timelines to a Skeleton, and AnimationState mixing.
#pragma once
#include "Skeleton.h"
#include <functional>
#include <memory>

namespace osteon {

/** How a timeline's value combines with the current pose (Spine's MixBlend semantics). */
enum class MixBlend { Setup, First, Replace, Add };

struct FiredEvent {
    int event = -1; // index into SkeletonData::events
    float time = 0;
    int intValue = 0;
    float floatValue = 0;
    std::string stringValue;
    float volume = 1, balance = 0;
};

/** Events whose keys the playhead passed moving forward from lastTime to time (lastTime < key <= time). With `loop`, a time that
 *  is smaller than lastTime means the animation wrapped: the keys after lastTime and up to `time` both count. */
std::vector<FiredEvent> eventsBetween(const SkeletonData& data, const Animation& anim, float lastTime, float time, bool loop);

/** Interpolated value `valueIndex` of a curve timeline at `time` (clamped to the key range). */
float timelineValue(const Timeline& tl, int valueIndex, float time);
/** Index of the key at or before `time`, or -1 if before the first key. */
int keyBefore(const Timeline& tl, float time);

/**
 * Applies `anim` to `sk`. Time wraps when `loop`. Events with lastTime < t <= time are appended
 * to `events` (if non-null). `alpha` blends between the current pose and the animation.
 */
void applyAnimation(const Animation& anim, Skeleton& sk, float lastTime, float time, bool loop,
                    std::vector<FiredEvent>* events, float alpha, MixBlend blend, const std::vector<char>* mask = nullptr);

/** A bone mask for applyAnimation and AnimationState tracks: 1 for each named bone and, with `children`, every bone below it.
 *  With a mask only those bones and the slots on them are animated; draw order and constraint keys are left out, events fire. */
std::vector<char> boneMask(const SkeletonData& data, const std::vector<std::string>& bones, bool children = true);

/** Everything an animation can change on a skeleton, for mixing whole poses. */
struct SkeletonPose {
    struct BonePose { float x, y, rotation, scaleX, scaleY, shearX, shearY; Inherit inherit; };
    std::vector<BonePose> bones;
    std::vector<Slot> slots;
    std::vector<int> drawOrder;
    std::vector<IkConstraint> ik;
    std::vector<TransformConstraint> transforms;
    struct PathPose { float position, spacing, mixRotate, mixX, mixY; };
    std::vector<PathPose> paths;
    std::vector<PhysicsConstraint> physics;
    std::vector<SliderConstraint> sliders;
    void save(const Skeleton& sk);
    void restore(Skeleton& sk) const; // physics resets asked for since save() are kept
    /** sk = from (this pose) + (sk - from) * w. Rotations take the short way; `turns` (per bone, empty at first) remembers
     *  the way chosen so it does not flip half way. Things that cannot be mixed (attachments, draw order) are sk's. */
    void mixInto(Skeleton& sk, float w, std::vector<float>& turns) const;
};

/** Track-based playback with crossfade mixing (used by the Preview view and playback). */
class AnimationState {
public:
    struct Entry {
        int animation = -1;
        bool loop = true;
        float trackTime = 0, lastTime = -1, timeScale = 1, alpha = 1;
        float mixTime = 0, mixDuration = 0, delay = 0;
        float animationStart = 0, animationEnd = 0;
        /** A 1D blend: clips at positions along a value (idle at 0, walk at 1, run at 3). The two clips around blendValue are
         *  mixed and kept in step, so feet land together. Empty for an ordinary animation. Set it with setBlend. */
        struct BlendClip { int animation; float at; };
        std::vector<BlendClip> blend;
        float blendValue = 0;
        std::vector<float> mixTurns, blendTurns; // see SkeletonPose::mixInto
        int blendPair = -1;
        std::shared_ptr<Entry> from;
        std::shared_ptr<Entry> next;
    };

    explicit AnimationState(const SkeletonData* data = nullptr) : data(data) {}
    const SkeletonData* data;
    float timeScale = 1;
    float defaultMix = 0.2f;
    std::map<std::pair<int, int>, float> mixes; // (from, to) -> duration
    std::vector<std::shared_ptr<Entry>> tracks;
    std::function<void(int track, const FiredEvent&)> onEvent;

    std::shared_ptr<Entry> setAnimation(int track, int animation, bool loop);
    std::shared_ptr<Entry> addAnimation(int track, int animation, bool loop, float delay);
    void clearTrack(int track);
    /** Fades the track out over `mix` seconds, back to the pose of the tracks below it (the setup pose for track 0). */
    std::shared_ptr<Entry> setEmpty(int track, float mix);
    /** Plays a 1D blend on a track, crossfading like setAnimation. */
    std::shared_ptr<Entry> setBlend(int track, std::vector<Entry::BlendClip> clips, float value, bool loop);
    /** Moves a blend to another value, keeping its place in the cycle. */
    void setBlendValue(Entry& e, float value) const;
    /** How long one pass of the entry lasts now, in seconds. */
    float entryDuration(const Entry& e) const;
    /** An additive track adds its animations to the tracks below instead of replacing them. */
    void setTrackAdditive(int track, bool additive);
    /** Limits a track to some bones (see boneMask); an empty mask means all. Kept when the track's animation changes. */
    void setTrackMask(int track, std::vector<char> mask);
    void clearTracks() { tracks.clear(); }
    void update(float delta);
    void apply(Skeleton& sk);
    float mixDuration(int from, int to) const;

private:
    struct TrackOptions { bool additive = false; std::vector<char> mask; };
    std::vector<TrackOptions> options;
    SkeletonPose base, mixed, blendStart, blendLow; // kept between frames so mixing does not allocate
    void applyEntry(Entry& e, Skeleton& sk, MixBlend blend, const std::vector<char>* mask, std::vector<FiredEvent>* events);
    void blendClips(const Entry& e, int& a, int& b, float& w) const;
};

} // namespace osteon
