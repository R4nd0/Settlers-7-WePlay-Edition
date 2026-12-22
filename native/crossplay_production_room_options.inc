    // Colour, team and start position of an open room (crossplay_room_options.h). The host's native lobby is the truth;
    // it is sent whenever it changed. A guest's own choice is a wish the host applies like the original would.
    CrossplayRoomOptions::State room_options{};                       // host: last sent; guest: last received
    bool room_options_known=false;
    std::array<CrossplayRoomOptions::Seat,Crossplay::RoomSnapshot::MaximumMembers> room_option_wishes{};  // host, by member
    std::array<ULONGLONG,Crossplay::RoomSnapshot::MaximumMembers> room_option_applied{};
    CrossplayRoomOptions::Seat room_option_wish{};                    // guest: chosen, not yet shown by the host
    ULONGLONG room_option_wished=0,room_option_delivered=0;
    bool room_option_sent=false;
    static constexpr ULONGLONG RoomOptionWait=3000,RoomOptionPace=150,RoomTeamRetry=500;

    void ResetRoomOptions() {
        // The wish of this player stays and is sent again once the lobby is synchronized.
        room_options={};room_options_known=false;
        room_option_wishes={};room_option_applied={};
        room_option_delivered=0;room_option_sent=false;
    }
    bool RoomOptionRows(CrossplayAIPreparationSource::View& view) const {
        unsigned stage=0;
        return launch.room.capacity<=CrossplayRoomOptions::Seats
            && CrossplayAIPreparationSource::CaptureView(launch.channel.edition,launch.room.capacity,view,stage)
            && view.rows==view.getrows
            && CrossplayNative::HistoryRoleDetail::Writable(view.rows,(launch.room.capacity+1u)*view.row_size);
    }
    // The game's own palette: colour numbers from 1 on. Any other number would stop its lobby script.
    bool RoomColorKnown(const CrossplayAIPreparationSource::View& view,uint32_t color) const {
        using CrossplayNativeCodec::Detail::Readable;
        const auto* table=view.rows+(launch.channel.edition==Crossplay::Edition::Gold?0x9024:0x8d68)+0x18;
        if(!color || !Readable(table,4))return false;
        const auto* palette=reinterpret_cast<const unsigned char*>(CrossplayChat::Word(table));
        return Readable(palette,16) && color<CrossplayChat::Word(palette+8);
    }
    // An original option event in the local queue: the original applies it (team, and colour on the host) and draws
    // every seat of its lobby anew.
    bool DeliverRoomOption(uint32_t klass,uint32_t source,uint32_t slot,uint32_t value) const {
        namespace Option=CrossplayNativeCodec::PlayerOptionDetail;
        Option::Spec spec{};
        if(source==UINT32_MAX || !Option::Layout(launch.channel.edition,klass,spec))return CrossplayDiag::Mark(__LINE__);
        std::vector<unsigned char> wire(17+spec.width);
        CrossplayChat::Put(wire.data(),spec.klass);
        CrossplayChat::Put(wire.data()+4,spec.type);
        CrossplayChat::Put(wire.data()+8,source);
        wire[12]=1;
        CrossplayChat::Put(wire.data()+13,slot);
        if(spec.width==4)CrossplayChat::Put(wire.data()+17,value);else wire[17]=static_cast<unsigned char>(value);
        return Option::DeliverBound(launch.channel.edition,spec,wire,[this]{
            CrossplayAIPreparationSource::View view;
            return Owned() && RoomOptionRows(view);
        }) || CrossplayDiag::Mark(__LINE__);
    }
    void RedrawRoomOptions(const CrossplayRoomOptions::State& state,uint32_t source) const {
        for(uint32_t slot=1;slot<=launch.room.capacity;++slot)
            if(state[slot-1].color!=CrossplayRoomOptions::None && state[slot-1].color){
                DeliverRoomOption(CrossplayPlayerOption::Color,source,slot,state[slot-1].color);
                return;
            }
    }
    // A saved game brings its own colours, teams and positions.
    bool RoomOptionsOpen() const {
#ifdef S7_CROSSPLAY_ROOM_WORLD
        return room_primed && !room_saved_started && resume_ui_token.empty() && !room_world_arming && !room_world_queued;
#else
        return room_primed;
#endif
    }

    // Frames of this exchange never reach the step the lobby is waiting in. True when the frame was one.
    bool TakeRoomOptions(const Crossplay::RoomEvent& event) {
        const auto* room=channel.GetRoom();
        if(!room)return false;
        if(launch.host){
            if(!Magic(event.bytes,CrossplayRoomOptions::WishMagic))return false;
            CrossplayRoomOptions::Seat wish;
            if(!CrossplayRoomOptions::DecodeWish(event.bytes,wish) || !event.source_slot
                || event.source_slot>room_option_wishes.size())BlameRoomGuest(event.source_slot,__LINE__);
            // Only the last choice counts: a guest that sends without pause costs nothing more.
            else CrossplayRoomOptions::Merge(room_option_wishes[event.source_slot-1],wish);
            return true;
        }
        if(!Magic(event.bytes,CrossplayRoomOptions::StateMagic))return false;
        if(event.source_slot!=room->host_slot || !CrossplayRoomOptions::Decode(event.bytes,launch.room.capacity,room_options)){
            CrossplayDiag::Mark(__LINE__);
            return true;
        }
        room_options_known=true;room_option_delivered=0;
        // The next frame may already compare the rows (setup root).
        ApplyRoomOptions();
        return true;
    }

    void ApplyRoomOptions() {
        CrossplayAIPreparationSource::View view;
        if(launch.host || !room_options_known || !RoomOptionsOpen() || !RoomOptionRows(view))return;
        for(const auto& seat:room_options)
            if(seat.color!=CrossplayRoomOptions::None && seat.color && !RoomColorKnown(view,seat.color)){CrossplayDiag::Mark(__LINE__);return;}
        uint32_t teams=0;
        const bool changed=CrossplayRoomOptions::Apply(view.rows,view.row_size,launch.room.capacity,room_options,teams);
        const auto now=GetTickCount64();
        if(teams && now-room_option_delivered>RoomTeamRetry){
            room_option_delivered=now;
            for(uint32_t slot=1;slot<=launch.room.capacity;++slot)
                if(teams&(1u<<slot))DeliverRoomOption(CrossplayPlayerOption::Team,room_local_routes.host,slot,room_options[slot-1].team);
        }
        if(changed)RedrawRoomOptions(room_options,room_local_routes.host);
    }

    // Host: what the guests chose, as if their events had arrived. The original refuses a taken colour.
    void GrantRoomWishes(const Crossplay::RoomSnapshot& room) {
        if(!room_held_start.empty()){room_option_wishes={};return;}  // The committed lobby plays, as in a LAN game.
        const auto now=GetTickCount64();
        for(unsigned char member=1;member<=room.member_count && member<=room_option_wishes.size();++member){
            auto& wish=room_option_wishes[member-1];
            CrossplayNative::RoomRoute guest;
            CrossplayAIPreparationSource::View view;
            if(wish==CrossplayRoomOptions::Seat{} || now-room_option_applied[member-1]<RoomOptionPace)continue;
            if(!room.Has(member) || !room_admission.Resolve(member,false,guest) || guest.local || guest.host
                || !guest.player_slot || guest.player_slot>launch.room.capacity){wish={};continue;}
            if(!RoomOptionRows(view) || !CrossplayRoomOptions::Taken(view.rows+guest.player_slot*view.row_size,guest.player_slot))continue;
            const auto wanted=wish;
            wish={};room_option_applied[member-1]=now;
            const auto state=CrossplayRoomOptions::Read(view.rows,view.row_size,launch.room.capacity);
            const auto& seat=state[guest.player_slot-1];
            const auto open=CrossplayRoomOptions::Open(wanted,seat);
            if(open.position!=CrossplayRoomOptions::None
                && CrossplayRoomOptions::Swap(view.rows,view.row_size,launch.room.capacity,guest.player_slot,open.position))
                RedrawRoomOptions(state,guest.receiver_cid);
            if(open.color!=CrossplayRoomOptions::None && RoomColorKnown(view,open.color))
                DeliverRoomOption(CrossplayPlayerOption::Color,guest.receiver_cid,guest.player_slot,open.color);
            if(open.team!=CrossplayRoomOptions::None && open.team<=launch.room.capacity)
                DeliverRoomOption(CrossplayPlayerOption::Team,guest.receiver_cid,guest.player_slot,open.team);
        }
    }

    // Guest: a choice of this player on its way to the transport. True when the event was one.
    bool WishRoomOption(const void* event,uint32_t mode) {
        if(launch.host || mode!=2 || !CrossplayNativeCodec::Detail::Readable(event,0x18))return false;
        const auto* bytes=static_cast<const unsigned char*>(event);
        if(!CrossplayRoomOptions::IsChoice(CrossplayChat::Word(bytes+4)))return false;
        const auto* room=channel.GetRoom();
        CrossplayRoomOptions::Seat wish;
        const auto own=room?room_admission.MapSlot(room->local_slot):0;
        if(!own || !RoomRecoverable() || !CrossplayRoomOptions::Choice(bytes,own,wish))return true;
        CrossplayRoomOptions::Merge(room_option_wish,wish);
        room_option_wished=GetTickCount64();room_option_sent=false;
        return true;
    }
    bool PumpRoomWish(const Crossplay::RoomSnapshot& room) {
        if(room_option_wish==CrossplayRoomOptions::Seat{})return true;
        const auto own=room_admission.MapSlot(room.local_slot);
        if(!own || own>launch.room.capacity)return true;
        if(room_options_known)room_option_wish=CrossplayRoomOptions::Open(room_option_wish,room_options[own-1]);
        const auto now=GetTickCount64();
        if(room_option_wish==CrossplayRoomOptions::Seat{})return true;
        if(room_option_sent){
            // Refused (the colour is taken) or overtaken by another change: show again what the host has.
            if(now-room_option_wished>RoomOptionWait){
                room_option_wish={};
                RedrawRoomOptions(room_options,room_local_routes.host);
            }
            return true;
        }
#ifdef S7_CROSSPLAY_ROOM_WORLD
        // After the host's setup root nothing changes any more.
        if(room_root_phase!=RoomRootPhase::Idle){room_option_wish={};return true;}
#endif
        std::vector<unsigned char> frame;
        if(!CrossplayRoomOptions::EncodeWish(room_option_wish,frame) || !channel.SendRoom(frame,room.host_slot))return CrossplayDiag::Mark(__LINE__);
        room_option_sent=true;room_option_wished=now;
        return true;
    }

    // Once per pump, before the step the lobby is in: whatever the host's lobby shows is on its way to the guests
    // before the teams or the setup root that follow from it.
    bool PumpRoomOptions(const Crossplay::RoomSnapshot& room) {
        if(!RoomOptionsOpen())return true;
        if(!launch.host){ApplyRoomOptions();return PumpRoomWish(room);}
        GrantRoomWishes(room);
        CrossplayAIPreparationSource::View view;
        if(!RoomOptionRows(view))return true;
        const auto state=CrossplayRoomOptions::Read(view.rows,view.row_size,launch.room.capacity);
        if((room_options_known && state==room_options) || !CrossplayRoomOptions::Valid(state,launch.room.capacity))return true;
        std::vector<unsigned char> frame;
        if(!CrossplayRoomOptions::Encode(state,launch.room.capacity,frame) || !channel.BroadcastRoom(frame))return CrossplayDiag::Mark(__LINE__);
        room_options=state;room_options_known=true;
        return true;
    }
