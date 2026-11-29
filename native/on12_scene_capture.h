#pragma once
#include <cstdint>
namespace On12Graphics {
struct SceneCaptureCommand {std::uint32_t size=20,version=1,sequence=0,frames=0,warmup=0;};
static_assert(sizeof(SceneCaptureCommand)==20,"Bounded scene capture command ABI");
// Diagnostic readbacks never restart motion, jitter or SDK history.
class SceneCaptureBurst {
public:
    bool Arm(const SceneCaptureCommand& c,std::uint64_t generation)noexcept {
        if(c.size!=sizeof(c)||c.version!=1||!c.sequence||c.sequence<=sequence||c.frames<2||c.frames>4||c.warmup<8||c.warmup>256||!generation||remaining)return false;
        sequence=c.sequence;remaining=c.frames;warmup=c.warmup;generation_=generation;frame_=0;return true;
    }
    bool Begin(std::uint64_t frame,std::uint64_t generation,std::uint64_t submitted)noexcept {
        if(!remaining)return false;
        if(generation!=generation_||!frame||(frame_&&frame_!=frame)){Cancel();return false;}
        if(submitted<warmup)return false;frame_=frame;return true;
    }
    bool Current(std::uint64_t frame)const noexcept{return remaining&&frame_==frame&&frame!=0;}
    void Complete(std::uint64_t frame)noexcept{if(Current(frame)){--remaining;frame_=0;}}
    void Cancel()noexcept{remaining=0;frame_=0;}
    std::uint32_t sequence=0,remaining=0,warmup=0;
private:std::uint64_t generation_=0,frame_=0;
};
}
