    enum class RoomRootPhase { Idle, Receiving, AwaitingReceipts, AwaitingCommit, Confirmed };
    RoomRootPhase room_root_phase=RoomRootPhase::Idle;
    CrossplaySetupRootStream::Receiver room_root_receiver;
    Crossplay::Digest room_root_digest{};
    unsigned room_root_receipts=0;
    ULONGLONG room_root_started=0;
    bool room_history_save_roster=false;
    inline static constexpr unsigned char RoomRootApplied[]={'S','7','R','R','O','K',0,1};
    inline static constexpr unsigned char RoomRootCommitted[]={'S','7','R','R','O','K',1,1};

    bool CaptureCurrentRoomRoot(std::vector<unsigned char>& serialized) {
        return CrossplaySetupRootCapture::CaptureRoom(launch.channel.edition,room_local_routes.capacity,
            [&]{return RoomTeamsConfirmed() && RoomAllHumansReadyObserved();},serialized);
    }

    bool RoomRootSignal(const unsigned char (&kind)[8],const std::vector<unsigned char>& frame) const {
        return frame.size()==sizeof(kind)+room_root_digest.size() && !memcmp(frame.data(),kind,sizeof(kind))
            && !memcmp(frame.data()+sizeof(kind),room_root_digest.data(),room_root_digest.size());
    }

    std::vector<unsigned char> RoomRootSignal(const unsigned char (&kind)[8]) const {
        std::vector<unsigned char> frame(kind,kind+sizeof(kind));
        frame.insert(frame.end(),room_root_digest.begin(),room_root_digest.end());
        return frame;
    }

    bool SendRoomRoot(const Crossplay::RoomSnapshot& room) {
        std::vector<unsigned char> current_root;
        if(room_held_setup.empty() || !CaptureCurrentRoomRoot(current_root) || current_root!=room_held_setup)return CrossplayDiag::Mark(CrossplayDiag::RootFile+__LINE__);
        const auto& wire_root=room_wire_setup.empty()?current_root:room_wire_setup;
        if(!CrossplaySetupSignatureNative::Hash(wire_root,room_root_digest))return CrossplayDiag::Mark(CrossplayDiag::RootFile+__LINE__);
        for(unsigned char slot=1;slot<=room.member_count;++slot){
            if(slot==room.host_slot)continue;
            CrossplayNative::RoomRoute guest;
            std::vector<std::vector<unsigned char>> frames;
            if(!room_admission.Resolve(slot,false,guest) || guest.local || guest.host
                || !CrossplaySetupRootStream::Encode(guest.peer,1,2,wire_root,frames))return CrossplayDiag::Mark(CrossplayDiag::RootFile+__LINE__);
            for(const auto& frame:frames)if(!channel.SendRoom(frame,slot))return CrossplayDiag::Mark(CrossplayDiag::RootFile+__LINE__);
        }
        room_root_receipts=1u<<(room.local_slot-1);
        room_root_started=GetTickCount64();
        room_root_phase=RoomRootPhase::AwaitingReceipts;
        return true;
    }

    // A Gold host's root carries a closed-seat flag no History writer sets
    // (whether it is set depends on the map). Find the flag's byte by
    // serializing the own root with it clear and set, and take the host's value
    // from the first chunk. The whole root is still compared byte for byte.
    bool AdoptHostRootFlag(const std::vector<unsigned char>& first_chunk) {
        const auto edition=launch.channel.edition;
        bool changed=false;
        std::vector<unsigned char> clear,set;
        if(!CrossplayRoomClosedSeat::SetRootClosedFlag(edition,room_local_routes.capacity,0,changed) || !CaptureCurrentRoomRoot(clear)
            || !CrossplayRoomClosedSeat::SetRootClosedFlag(edition,room_local_routes.capacity,1,changed) || !CaptureCurrentRoomRoot(set)
            || clear.size()!=set.size())return CrossplayDiag::Mark(CrossplayDiag::RootFile+__LINE__);
        size_t at=0,differing=0;
        for(size_t i=0;i<clear.size();++i)if(clear[i]!=set[i]){at=i;++differing;}
        if(differing!=1 || first_chunk.size()<=CrossplaySetupRootStream::Header+at
            || first_chunk[CrossplaySetupRootStream::Header+at]>1)return CrossplayDiag::Mark(CrossplayDiag::RootFile+__LINE__);
        return CrossplayRoomClosedSeat::SetRootClosedFlag(edition,room_local_routes.capacity,first_chunk[CrossplaySetupRootStream::Header+at],changed);
    }

    bool ReceiveRoomRoot(const Crossplay::RoomSnapshot& room,const Crossplay::RoomEvent& event) {
        if(event.source_slot!=room.host_slot)return CrossplayDiag::Mark(CrossplayDiag::RootFile+__LINE__);
        if(room_root_phase==RoomRootPhase::Idle) {
            CrossplayNative::RoomRoute host;
            if(!room_admission.Resolve(room.host_slot,false,host) || !host.host || host.local
                || (room_closed_deferred && !AdoptHostRootFlag(event.bytes))
                || !CaptureCurrentRoomRoot(room_held_setup)
                || !CrossplaySetupSignatureNative::Hash(room_held_setup,room_root_digest)
                || !room_root_receiver.Bind(host.peer,{1,2,static_cast<uint32_t>(room_held_setup.size()),room_root_digest}))return CrossplayDiag::Mark(CrossplayDiag::RootFile+__LINE__);
            room_root_phase=RoomRootPhase::Receiving;
            room_root_started=GetTickCount64();
        }
        if(room_root_receiver.GetState()==CrossplaySetupRootStream::Receiver::State::Receiving)
            CrossplayDiag::RootDifference(room_held_setup,event.bytes,CrossplaySetupRootStream::Header);
        if(!room_root_receiver.Accept(event.bytes))return CrossplayDiag::Mark(CrossplayDiag::RootFile+__LINE__);
        if(room_root_receiver.GetState()!=CrossplaySetupRootStream::Receiver::State::Complete)return true;
        CrossplaySetupRootStream::Complete input;
        CrossplayAIPreparationSource::View view;
        CrossplaySetupRootReader::Detail::Result native;
        unsigned stage=0;
        std::vector<unsigned char> current_root;
        if(!room_root_receiver.Take(input) || input.bytes!=room_held_setup
            || !CrossplayAIPreparationSource::CaptureView(launch.channel.edition,room_local_routes.capacity,view,stage)
            || !CrossplaySetupRootReader::Detail::Probe(launch.channel.edition,reinterpret_cast<uintptr_t>(view.rows),input.bytes,2,native)
            || !CaptureCurrentRoomRoot(current_root) || current_root!=room_held_setup
            || !channel.SendRoom(RoomRootSignal(RoomRootApplied),room.host_slot))return CrossplayDiag::Mark(CrossplayDiag::RootFile+__LINE__);
        room_root_phase=RoomRootPhase::AwaitingCommit;
        return true;
    }

    bool PumpRoomRoot(const Crossplay::RoomSnapshot& room) {
        if(room_root_phase==RoomRootPhase::Confirmed)return true;
        if(room_root_phase==RoomRootPhase::Idle && launch.host){
            if(room_held_start.empty())return true;
#ifdef S7_CROSSPLAY_ROOM_WORLD
            if(launch.channel.edition!=Crossplay::Edition::Gold && !room_history_save_roster)
                // The roster can be persisted only after an original Start.
                // Time spent in the ready lobby belongs to the host.
                return GetTickCount64()-room_held_start_at<=10000;
#endif
            if(room_held_setup.empty() && !CaptureCurrentRoomRoot(room_held_setup))return CrossplayDiag::Mark(CrossplayDiag::RootFile+__LINE__);
            return SendRoomRoot(room);
        }
        if(room_root_phase!=RoomRootPhase::Idle
            && GetTickCount64()-room_root_started>CrossplaySetupCheckpoint::Lifetime)return CrossplayDiag::Mark(CrossplayDiag::RootFile+__LINE__);
        Crossplay::RoomEvent event;
        if(!launch.host){
            if(!channel.ReceiveRoom(event))return true;
            if(room_root_phase!=RoomRootPhase::AwaitingCommit)return ReceiveRoomRoot(room,event);
            std::vector<unsigned char> current_root;
            if(event.source_slot!=room.host_slot || !RoomRootSignal(RoomRootCommitted,event.bytes)
                || !CaptureCurrentRoomRoot(current_root) || current_root!=room_held_setup)return CrossplayDiag::Mark(CrossplayDiag::RootFile+__LINE__);
            room_root_phase=RoomRootPhase::Confirmed;
            if(room_closed_deferred){
                // The root now matched the Gold host's byte for byte. Only now
                // give the closed seats their neutral rows, as the host did when
                // its original Start closed them, and hold the result.
                std::vector<unsigned char> roster;
                if(!ReadRoomSnapshot(roster) || !ApplyRoomClosedSeats(roster,false) || !CaptureCurrentRoomRoot(room_held_setup))return CrossplayDiag::Mark(CrossplayDiag::RootFile+__LINE__);
                room_closed_deferred=false;
            }
            return true;
        }
        while(channel.ReceiveRoom(event)){
            if(!event.source_slot || event.source_slot>room.member_count
                || (room_root_receipts&(1u<<(event.source_slot-1))) || !RoomRootSignal(RoomRootApplied,event.bytes))return CrossplayDiag::Mark(CrossplayDiag::RootFile+__LINE__);
            room_root_receipts|=1u<<(event.source_slot-1);
        }
        if(room_root_receipts!=((1u<<room.member_count)-1))return true;
        std::vector<unsigned char> current_root;
        if(!CaptureCurrentRoomRoot(current_root) || current_root!=room_held_setup
            || !channel.BroadcastRoom(RoomRootSignal(RoomRootCommitted)))return CrossplayDiag::Mark(CrossplayDiag::RootFile+__LINE__);
        room_root_phase=RoomRootPhase::Confirmed;
        return true;
    }
