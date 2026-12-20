#include "AnimationController.h"

#include "Skeleton.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace minefade {
namespace {

ModelVec3 Lerp(const ModelVec3& a,const ModelVec3& b,float t) {
    return {a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,a.z+(b.z-a.z)*t};
}

ModelQuaternion Multiply(const ModelQuaternion& a,const ModelQuaternion& b) {
    return {
        a.w*b.x+a.x*b.w+a.y*b.z-a.z*b.y,
        a.w*b.y-a.x*b.z+a.y*b.w+a.z*b.x,
        a.w*b.z+a.x*b.y-a.y*b.x+a.z*b.w,
        a.w*b.w-a.x*b.x-a.y*b.y-a.z*b.z
    };
}

float ClipTime(const ModelAnimationClip& clip,float time) {
    if (clip.duration<=0.0f) return 0.0f;
    if (clip.playbackMode==AnimationPlaybackMode::Loop || clip.loop) {
        float wrapped=std::fmod(time,clip.duration);
        if (wrapped<0.0f) wrapped+=clip.duration;
        return wrapped;
    }
    return std::clamp(time,0.0f,clip.duration);
}

ModelKeyframe SampleTrack(const ModelTrack& track,float time) {
    if (track.keyframes.empty()) return {};
    if (time<=track.keyframes.front().time) return track.keyframes.front();
    if (time>=track.keyframes.back().time) return track.keyframes.back();
    for (std::size_t i=1;i<track.keyframes.size();++i) {
        const ModelKeyframe& b=track.keyframes[i];
        const ModelKeyframe& a=track.keyframes[i-1u];
        if (time>b.time) continue;
        const float t=(time-a.time)/std::max(b.time-a.time,1e-6f);
        ModelKeyframe result;
        result.time=time;
        result.translation=Lerp(a.translation,b.translation,t);
        result.rotation=Skeleton::Slerp(a.rotation,b.rotation,t);
        result.scale=Lerp(a.scale,b.scale,t);
        return result;
    }
    return track.keyframes.back();
}

bool BoneAllowed(const ModelData& model,const ModelAnimationClip& clip,std::uint32_t bone) {
    if (clip.boneMaskIndex==0xFFFFFFFFu) return true;
    if (clip.boneMaskIndex>=model.boneMasks.size()) return false;
    const auto& indices=model.boneMasks[clip.boneMaskIndex].boneIndices;
    return std::find(indices.begin(),indices.end(),bone)!=indices.end();
}

void EvaluateClip(const ModelData& model,std::uint32_t clipIndex,float time,
                  std::vector<AnimatedBonePose>& output,std::vector<std::uint8_t>& touched) {
    if (clipIndex>=model.clips.size()) return;
    const ModelAnimationClip& clip=model.clips[clipIndex];
    // Once releases its tracks after a single pass; Hold keeps the final pose; Loop wraps.
    if (clip.playbackMode==AnimationPlaybackMode::Once && time>clip.duration) return;
    const float localTime=ClipTime(clip,time);
    const std::size_t end=std::min<std::size_t>(
        static_cast<std::size_t>(clip.firstTrack)+clip.trackCount,model.tracks.size());
    for (std::size_t i=clip.firstTrack;i<end;++i) {
        const ModelTrack& track=model.tracks[i];
        if (track.boneIndex>=output.size() || !BoneAllowed(model,clip,track.boneIndex)) continue;
        const ModelKeyframe key=SampleTrack(track,localTime);
        auto& pose=output[track.boneIndex];
        pose.translation=key.translation;
        pose.rotation=key.rotation;
        pose.scale=key.scale;
        touched[track.boneIndex]=1u;
    }
}

void BlendPose(AnimatedBonePose& target,const AnimatedBonePose& source,float weight) {
    const float bounded=std::clamp(weight,0.0f,1.0f);
    target.translation=Lerp(target.translation,source.translation,bounded);
    target.rotation=Skeleton::Slerp(target.rotation,source.rotation,bounded);
    target.scale=Lerp(target.scale,source.scale,bounded);
}

float ClipBlendWeight(const ModelAnimationClip& clip,float time) {
    float weight=1.0f;
    if (clip.blendIn>1.0e-4f && time<clip.blendIn)
        weight=std::min(weight,std::clamp(time/clip.blendIn,0.0f,1.0f));
    if (clip.playbackMode==AnimationPlaybackMode::Once &&
        clip.blendOut>1.0e-4f && time>clip.duration-clip.blendOut) {
        weight=std::min(weight,std::clamp(
            (clip.duration-time)/clip.blendOut,0.0f,1.0f));
    }
    return weight;
}

bool EvaluateCondition(const ModelData& model,std::uint8_t condition,float time,
                       std::vector<AnimatedBonePose>& output,
                       std::uint32_t* primaryClip=nullptr,float* primaryBlend=nullptr) {
    std::vector<const ModelAnimationState*> matching;
    for (const ModelAnimationState& state:model.states) {
        if (static_cast<std::uint32_t>(state.condition)==condition &&
            state.clipIndex<model.clips.size()) matching.push_back(&state);
    }
    if (matching.empty()) return false;
    std::stable_sort(matching.begin(),matching.end(),[&](const auto* a,const auto* b) {
        const auto& ca=model.clips[a->clipIndex];
        const auto& cb=model.clips[b->clipIndex];
        if (ca.layer!=cb.layer) return static_cast<std::uint8_t>(ca.layer)<static_cast<std::uint8_t>(cb.layer);
        if (ca.priority!=cb.priority) return ca.priority<cb.priority;
        return a->name<b->name;
    });
    output.assign(model.bones.size(),AnimatedBonePose{});
    std::vector<std::uint8_t> accumulated(model.bones.size(),0u);
    bool baseFound=false;
    for (const ModelAnimationState* definition:matching) {
        const std::uint32_t clipIndex=definition->clipIndex;
        const ModelAnimationClip& clip=model.clips[clipIndex];
        std::vector<AnimatedBonePose> sampled(model.bones.size(),AnimatedBonePose{});
        std::vector<std::uint8_t> touched(model.bones.size(),0u);
        EvaluateClip(model,clipIndex,time,sampled,touched);
        const float layerWeight=ClipBlendWeight(clip,time);
        if (layerWeight<=1.0e-4f) continue;
        for (std::size_t bone=0;bone<sampled.size();++bone) {
            if (touched[bone]==0u) continue;
            if (clip.layer==AnimationLayer::Additive) {
                output[bone].translation.x+=sampled[bone].translation.x*layerWeight;
                output[bone].translation.y+=sampled[bone].translation.y*layerWeight;
                output[bone].translation.z+=sampled[bone].translation.z*layerWeight;
                const ModelQuaternion identity{};
                const ModelQuaternion weightedRotation=Skeleton::Slerp(
                    identity,sampled[bone].rotation,layerWeight);
                output[bone].rotation=Multiply(output[bone].rotation,weightedRotation);
                output[bone].scale.x*=1.0f+(sampled[bone].scale.x-1.0f)*layerWeight;
                output[bone].scale.y*=1.0f+(sampled[bone].scale.y-1.0f)*layerWeight;
                output[bone].scale.z*=1.0f+(sampled[bone].scale.z-1.0f)*layerWeight;
            } else {
                BlendPose(output[bone],sampled[bone],layerWeight);
            }
            accumulated[bone]=1u;
        }
        if (clip.layer==AnimationLayer::Base && !baseFound) {
            baseFound=true;
            if (primaryClip) *primaryClip=clipIndex;
            if (primaryBlend) *primaryBlend=std::max(definition->blendDuration,clip.blendIn);
        } else if (!baseFound && primaryClip) {
            *primaryClip=clipIndex;
            if (primaryBlend) *primaryBlend=std::max(definition->blendDuration,clip.blendIn);
        }
    }
    return true;
}

float GetTransitionDuration(const ModelData& model,std::uint32_t fromClip,
                            std::uint32_t toClip,float fallback) {
    for (const ModelAnimationTransition& item:model.transitions) {
        if (item.fromClip==fromClip && item.toClip==toClip) return item.duration;
    }
    return fallback;
}

} // namespace

bool AnimationController::Evaluate(const ModelData& model,const EntityAnimationState& state,
                                   std::vector<AnimatedBonePose>& output) {
    if (model.bones.empty() || model.clips.empty() || model.states.empty()) return false;
    std::vector<AnimatedBonePose> current;
    std::uint32_t currentClip=0u;
    float blendDuration=0.0f;
    if (!EvaluateCondition(model,state.condition,state.time,current,&currentClip,&blendDuration)) return false;

    std::vector<AnimatedBonePose> previous;
    std::uint32_t previousClip=0u;
    const bool hasPrevious=state.previousCondition!=state.condition &&
        EvaluateCondition(model,state.previousCondition,state.previousTime,previous,&previousClip,nullptr);
    if (hasPrevious) {
        const float blendOut=model.clips[previousClip].blendOut;
        blendDuration=GetTransitionDuration(model,previousClip,currentClip,
            std::max(blendDuration,blendOut));
        if (blendDuration>1e-4f) {
            const float blend=std::clamp(state.transitionSeconds/blendDuration,0.0f,1.0f);
            for (std::size_t i=0;i<current.size();++i) {
                current[i].translation=Lerp(previous[i].translation,current[i].translation,blend);
                current[i].rotation=Skeleton::Slerp(previous[i].rotation,current[i].rotation,blend);
                current[i].scale=Lerp(previous[i].scale,current[i].scale,blend);
            }
        }
    }
    output=std::move(current);
    return true;
}

void AnimationController::CollectEvents(const ModelData& model,std::uint32_t clipIndex,
                                        float previousTime,float currentTime,
                                        std::vector<ModelAnimationEvent>& output) {
    if (clipIndex>=model.clips.size() || !std::isfinite(previousTime) ||
        !std::isfinite(currentTime) || currentTime<=previousTime) return;
    const ModelAnimationClip& clip=model.clips[clipIndex];
    if (clip.duration<=0.0f) return;
    for (const ModelAnimationEvent& event:model.animationEvents) {
        if (event.clipIndex!=clipIndex || event.time<0.0f || event.time>clip.duration) continue;
        bool crossed = previousTime <= 0.0f && event.time == 0.0f && currentTime > 0.0f;
        if (!crossed && (clip.playbackMode==AnimationPlaybackMode::Loop || clip.loop)) {
            const double start=previousTime, end=currentTime, duration=clip.duration;
            const auto first=static_cast<std::int64_t>(std::floor(start/duration));
            const auto last=static_cast<std::int64_t>(std::floor(end/duration));
            for (std::int64_t cycle=first;cycle<=last && cycle-first<=64;++cycle) {
                const double eventTime=static_cast<double>(cycle)*duration+event.time;
                if (eventTime>start && eventTime<=end) { crossed=true; break; }
            }
        } else if (!crossed) {
            crossed=(event.time>previousTime || (previousTime<=0.0f && event.time==0.0f)) &&
                    event.time<=std::min(currentTime,clip.duration);
        }
        if (crossed) output.push_back(event);
    }
}

} // namespace minefade
