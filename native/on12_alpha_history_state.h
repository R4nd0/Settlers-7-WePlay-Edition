#pragma once
#include <cstdint>
namespace On12Graphics {
// Recording a copy means it was queued on the same GPU timeline as sampling.
// A snapshot represents reads, not the source's possibly newer end-frame data.
class AlphaHistoryState {
public:
    struct Read {bool copy=false,previous=false;unsigned current_slot=0,previous_slot=0;};
    Read Observe(std::uint64_t frame,std::uint64_t epoch,std::uint64_t source,std::uint64_t version)noexcept{
        if(!frame||!epoch||!source||!version){Reset();return{};}
        if(frame!=frame_||epoch!=epoch_||source!=source_){
            const bool before=source==source_&&epoch==epoch_&&frame>frame_&&frame-frame_==1&&recorded_&&consistent_;
            prior_slot_=slot_;slot_=before?(slot_^1u):static_cast<unsigned>(frame&1u);
            frame_=frame;epoch_=epoch;source_=source;version_=version;recorded_=false;consistent_=true;previous_=before;
            return {true,previous_,slot_,prior_slot_};
        }
        if(version!=version_)consistent_=false;
        return {false,previous_,slot_,prior_slot_};
    }
    bool CopyRecorded(std::uint64_t frame,std::uint64_t epoch,std::uint64_t source,std::uint64_t version)noexcept{
        if(frame!=frame_||epoch!=epoch_||source!=source_||version!=version_||!consistent_)return false;
        recorded_=true;return true;
    }
    void Reset()noexcept{*this={};}
private:
    std::uint64_t frame_=0,epoch_=0,source_=0,version_=0;
    unsigned slot_=0,prior_slot_=0;bool recorded_=false,consistent_=false,previous_=false;
};
}
