    std::array<CrossplayFreshStart::Barrier,Crossplay::RoomSnapshot::MaximumMembers> room_start_barriers;
    std::array<CrossplayNeo::Agreement,Crossplay::RoomSnapshot::MaximumMembers> room_neo_agreements;
    static constexpr auto RoomWorldKinds=CrossplayWorldEvents::Kinds;
    std::array<std::array<uint32_t,RoomWorldKinds>,Crossplay::RoomSnapshot::MaximumMembers> room_world_sent{};
    CrossplayWorldEvents::Inbox room_world_events;
    ULONGLONG room_start_started=0,room_world_queued_at=0,room_leaver_seen=0;
    bool room_world_arming=false,room_world_queued=false,room_world_running=false;
    // The 3D main menu runs its own world. Its replay clock keeps ticking after
    // the room start is queued, until the room's map replaces it: the NEO ledger
    // must not begin on it. The simple menu has no world and a standing clock
    // (crossplay_room_clock.h).
    static constexpr ULONGLONG RoomWorldLoadLimit=10ULL*60*1000;
    CrossplayRoomClock::Menu room_menu_clock;
    bool room_world_clock_fresh=false,room_world_refusal_reported=false;

    void CaptureRoomMenuClock(){
        CrossplayNativeClock::Snapshot clock{};
        room_world_clock_fresh=room_world_refusal_reported=false;
        const bool readable=CrossplayNativeClock::Read(CrossplayNativeClock::Pin(launch.channel.edition),clock);
        room_menu_clock=CrossplayRoomClock::Capture(readable,clock.root,clock.turn);
    }

    bool RoomWorldClockFresh(){
        if(room_world_clock_fresh)return true;
        if(!room_world_queued)return false;
        CrossplayNativeClock::Snapshot clock{};
        if(!CrossplayNativeClock::Read(CrossplayNativeClock::Pin(launch.channel.edition),clock)){
            room_menu_clock.gone=true;return false;
        }
        if(!CrossplayRoomClock::Replaced(room_menu_clock,clock.root,clock.turn,CrossplayLogisticsActive::resume_armed,
            CrossplayLogisticsActive::resume_replay_turn))return false;
        CrossplayDiag::Mark(__LINE__);
        return room_world_clock_fresh=true;
    }
    bool room_neo_selected=false,room_neo_offer_received=false;
    Crossplay::Digest room_lobby_neo_context{};
    CrossplayNeoSelection::Value room_lobby_neo_choice;
    bool room_lobby_neo_context_bound=false;
    static constexpr uint32_t RoomNeoFeatures=CrossplayNeoSelection::Features;

    bool BindRoomLobbyNeo(){
        if(room_lobby_neo_context_bound)return true;
        if(room_offer.empty() || !CrossplaySetupSignatureNative::Hash(room_offer,room_lobby_neo_context))return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
        room_lobby_neo_context_bound=true;
        return true;
    }

    bool SendRoomLobbyNeo(const Crossplay::RoomSnapshot& room){
        if(!BindRoomLobbyNeo())return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
        if(!launch.host || (room_lobby_neo_choice.revision && room_lobby_neo_choice.enabled==neo_choice))return true;
        if(room_lobby_neo_choice.revision==UINT32_MAX || !NeoModules())return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
        const CrossplayNeoSelection::Value next{room_lobby_neo_choice.revision+1,neo_choice,
            launch.channel.content,room_lobby_neo_context};
        for(unsigned char slot=1;slot<=room.member_count;++slot){
            if(!room.Has(slot) || slot==room.local_slot)continue;
            CrossplayNative::RoomRoute guest;
            std::vector<unsigned char> frame;
            if(!room_admission.Resolve(slot,false,guest) || guest.local || guest.host
                || !CrossplayNeoSelection::Encode(guest.peer,next,frame) || !channel.SendRoom(frame,slot))return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
        }
        room_lobby_neo_choice=next;
        return true;
    }

    bool ReceiveRoomLobbyNeo(const Crossplay::RoomSnapshot& room,const Crossplay::RoomEvent& event){
        CrossplayNative::RoomRoute host;
        CrossplayNeoSelection::Value next;
        if(launch.host || event.source_slot!=room.host_slot || !BindRoomLobbyNeo()
            || !room_admission.Resolve(room.host_slot,false,host) || host.local || !host.host
            || !CrossplayNeoSelection::Decode(host.peer,event.bytes,room_lobby_neo_choice.revision,
                launch.channel.content,room_lobby_neo_context,next))return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
        room_lobby_neo_choice=next;
        return true;
    }

    bool RoomStarted() const {
        const auto* room=channel.GetRoom();
        CrossplayNative::RoomRoute local;
        return Owned() && phase==Phase::RosterBound && room_world_queued && room
            && room_admission.Resolve(room->local_slot,true,local) && local.local;
    }

    bool RoomNeoSelectable(){
        if(!launch.host || !room_held_start.empty() || !NeoModules()
            || !room_ready_requests.empty() || !room_ready_after.empty())return false;
        // Map selection comes before the first room offer, as in a LAN session:
        // no guest holds a configuration it could be Ready for yet. The lobby
        // sends the staged choice with its first offer.
        if(room_offer.empty() && !room_configuration_complete && !room_world_queued)return true;
        if(!room_configuration_complete)return false;
        std::vector<unsigned char> configuration;
        CrossplaySessionConfig::Layout layout;
        if(!ReadRoomSnapshot(configuration) || !CrossplaySessionConfig::InspectRoom(configuration,room_local_routes,layout))return false;
        for(size_t i=0;i<room_local_routes.capacity;++i){
            const auto station=room_local_routes.stations[i];
            if(station!=UINT32_MAX && station!=room_local_routes.host
                && configuration[layout.slots_at+i*CrossplaySessionConfig::SlotBytes])return false;
        }
        return true;
    }

    bool RoomNeoCommand(const std::string& command,std::string& output) {
        // The map screen asks before the roster binds. Install the same hooks
        // the roster step installs; InstallNeo is idempotent.
        if((command=="capabilities" || command=="selectable" || command=="stage:0" || command=="stage:1")
            && !neo_installed && !InstallNeo())return false;
        if(command=="capabilities"){
            if(!NeoModules())return false;
            output="NEO-FIFO-INTENT-1";return true;
        }
        if(command=="selectable"){output=RoomNeoSelectable()?"1":"0";return true;}
        if(command=="stage:0" || command=="stage:1"){
            if(!RoomNeoSelectable())return false;
            neo_choice=command.back()=='1';output="1";return true;
        }
        if(!room_world_queued && room_saved_started && (command=="network-state" || command=="selection")){
            if(!CrossplayResumeTransfer::Valid(room_saved_checkpoint)
                || (launch.host?!RoomSavedHostCurrent():!room_saved_guest_prepared || !resume_neo_admitted))return false;
            output=room_saved_checkpoint.enabled?"1":"0";return true;
        }
        if(!room_world_queued && launch.host && (command=="network-state" || command=="selection")
            && RoomConfigurationApplied()){
            output=neo_choice?"1":"0";return true;
        }
        if(!room_world_queued && !launch.host && (command=="network-state" || command=="selection")
            && RoomConfigurationApplied() && room_lobby_neo_choice.revision){
            output=room_lobby_neo_choice.enabled?"1":"0";return true;
        }
        if(!RoomStarted() || !NeoModules())return false;
        if(command=="network-state" || command=="selection") {output=room_neo_selected?"1":"0";return true;}
        if(command=="start-event") {output="1";return true;}
        if(command=="load"){
            if(!room_saved_started || !room_saved_world_prepared)return false;
            world_lua_begin=true;output="1";return true;
        }
        if(command=="restore-network"){
            if(!room_saved_started || !room_saved_world_prepared || !world_lua_begin
                || !CrossplayLogisticsActive::Advance() || !CrossplayLogisticsActive::begun
                || !CrossplayLogisticsActive::resume_restored || CrossplayLogisticsActive::resume_unrestored_comparisons
                || CrossplayLogisticsActive::ledger.enabled!=room_neo_selected)return false;
            world_lua_ready=true;output="1";return true;
        }
        if(command=="begin:0" || command=="begin:1"){
            if(room_saved_started || (command.back()=='1')!=room_neo_selected)return false;
            world_lua_begin=true;output="1";return true;
        }
        if(command=="ready" && world_lua_begin && CrossplayLogisticsActive::Advance()
            && CrossplayLogisticsActive::begun && CrossplayLogisticsActive::ledger.enabled==room_neo_selected){
            world_lua_ready=true;output="1";return true;
        }
        if(command=="ready" && !room_world_refusal_reported){
            // The scripts stop here without any message: leave the reason in the support package.
            room_world_refusal_reported=true;
            char text[96]{};
            if(CrossplayRoomClock::RefusedLine(text,sizeof(text),room_world_clock_fresh,CrossplayLogisticsActive::begun,
                CrossplayLogisticsActive::pending_reason,CrossplayLogisticsActive::pending_turn,room_menu_clock))ReportFailureLine(text);
        }
        if(command=="status" && world_lua_ready && CrossplayLogisticsActive::Advance()
            && CrossplayLogisticsActive::begun && CrossplayLogisticsActive::ledger.enabled==room_neo_selected){
            output=room_neo_selected?"1":"0";return true;
        }
        uint32_t turn=0;
        if(world_lua_ready && CrossplayNeoSnapshot::LogicTurn(command,turn))
            return CrossplayNeoSnapshot::Capture(launch.channel.edition,owner,turn,output);
        return false;
    }

    CrossplayNeo::Selection RoomNeoSelection(bool enabled)const{
        return {RoomNeoFeatures,enabled,launch.channel.content,room_root_digest,{}};
    }

    bool OfferRoomNeo(unsigned char slot,const CrossplayNative::RoomRoute& route,bool enabled) {
        auto& agreement=room_neo_agreements[slot-1];
        std::vector<unsigned char> output;
        return agreement.Bind(route.peer,RoomNeoSelection(enabled))
            && agreement.Offer(output) && channel.SendRoom(output,slot);
    }

    bool ReceiveRoomNeo(const Crossplay::RoomSnapshot& room,const Crossplay::RoomEvent& event,ULONGLONG now) {
        const auto slot=event.source_slot;
        auto& agreement=room_neo_agreements[slot-1];
        auto& barrier=room_start_barriers[slot-1];
        CrossplayNative::RoomRoute remote;
        if(agreement.Ready() || !room_admission.Resolve(slot,false,remote) || remote.local)return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
        if(!launch.host && !room_neo_offer_received){
            uint32_t kind=0;
            CrossplayNeo::Selection offer;
            if(slot!=room.host_slot || !CrossplayNeo::Decode(remote.peer,event.bytes,kind,offer) || kind!=1
                || !room_lobby_neo_choice.revision || offer.enabled!=room_lobby_neo_choice.enabled
                || !CrossplayNeo::Same(offer,RoomNeoSelection(offer.enabled)) || !OfferRoomNeo(slot,remote,offer.enabled))return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
            room_neo_offer_received=true;
        }
        std::vector<unsigned char> output;
        if(!agreement.Consume(event.bytes,output) || (!output.empty() && !channel.SendRoom(output,slot)))return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
        if(!agreement.Ready())return true;
        return barrier.Bind(remote.peer,launch.host,{room.generation,room_root_digest},launch.channel.content,now)
            && barrier.Ready(now,output) && channel.SendRoom(output,slot) && barrier.Sent(now);
    }

    bool PrepareRoomWorld(const Crossplay::RoomSnapshot& room,ULONGLONG now) {
        std::vector<unsigned char> actual;
        const auto edition=launch.channel.edition;
        if(!PrepareEngineMode() || !SharedEngineMode::Verify(edition,owner)
            || !InstallWorldMath() || !InstallNeo()
            || !CaptureCurrentRoomRoot(actual) || actual!=room_held_setup)return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
        if(!outgoing_installed){
            if(!OutgoingObserver::Install(edition,owner,&CaptureOutgoing))return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
            outgoing_installed=true;
        }
        if(launch.host){
            for(unsigned char slot=1;slot<=room.member_count;++slot){
                if(!room.Has(slot) || slot==room.local_slot)continue;
                CrossplayNative::RoomRoute remote;
                if(!room_admission.Resolve(slot,false,remote) || remote.local || !OfferRoomNeo(slot,remote,neo_choice))return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
            }
        }
        room_start_started=now;
        return true;
    }

    bool QueueRoomWorld(const std::vector<unsigned char>& wire,bool neo_enabled) {
        if(room_gold_sdk_ready_installed){
            if(launch.host || !CrossplayNativeReady::GoldSdkReadyHold::Release())return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
            room_gold_sdk_ready_installed=false;
        }
        if(launch.host){
            if(!start_hold_installed)return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
            if(launch.channel.edition==Crossplay::Edition::Gold){
                const auto& hold=CrossplayNativeStart::GoldStartHold::Current();
                if(!hold.attempted || !hold.captured || hold.failed || hold.roots.owner!=owner
                    || hold.roots.session!=session || hold.host!=room_local_routes.host)return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
            }else{
                const auto& hold=CrossplayNativeStart::HistoryStartHold::Current();
                if(!hold.attempted || !hold.captured || hold.failed || hold.owner!=owner
                    || hold.roots.session!=session || hold.host_connection!=room_local_routes.host
                    || hold.room!=&room_admission)return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
            }
            if(!ReleaseStartHold())return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
        }
        start_hold_installed=false;
        room_neo_selected=neo_enabled;
        CrossplayLogisticsActive::selected=neo_enabled;
        CaptureRoomMenuClock();
        room_world_arming=true;
        const bool queued=CrossplayNativeCodec::GameStartDetail::DecodeAndEnqueue(launch.channel.edition,wire,room_local_routes.host);
        room_world_arming=false;
        if(!queued)return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
        room_world_queued=true;
        room_world_queued_at=GetTickCount64();
        return true;
    }

    bool PumpRoomStart(const Crossplay::RoomSnapshot& room) {
        using StartPhase=CrossplayFreshStart::Phase;
        const auto now=GetTickCount64();
        if(!room_start_started && !PrepareRoomWorld(room,now))return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
        if(now-room_start_started>CrossplayFreshStart::Lifetime)return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
        Crossplay::RoomEvent event;
        while(ReceiveRoomFrame(event)){
            if(!room.Has(event.source_slot) || event.source_slot==room.local_slot)return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
            auto& barrier=room_start_barriers[event.source_slot-1];
            if(CrossplayWorldEvents::Identify(event.bytes)!=CrossplayWorldEvents::Kind::Unknown){
                if((launch.host && !barrier.CanBufferWorldEvents(now)) || !room_world_events.PushRoom(event))return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
                continue;
            }
            if(!launch.host && event.source_slot!=room.host_slot)return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
            if(Magic(event.bytes,CrossplayNeo::Magic)){
                if(!ReceiveRoomNeo(room,event,now))return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
                continue;
            }
            if(Magic(event.bytes,CrossplayFreshStart::ReadyMagic)){
                if(!barrier.ReceiveReady(now,event.bytes))return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
                continue;
            }
            if(launch.host){
                if(!barrier.HostAttempt(now,event.bytes))return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
                continue;
            }
            CrossplayNative::RoomRoute host;
            std::vector<unsigned char> actual,wire,receipt;
            return room_admission.Resolve(room.host_slot,false,host) && host.host && !host.local
                && CaptureCurrentRoomRoot(actual) && actual==room_held_setup
                && barrier.GuestAttempt(now,event.bytes,host.source_cid,host.receiver_cid,wire)
                && QueueRoomWorld(wire,room_neo_agreements[room.host_slot-1].Value().enabled)
                && barrier.GuestQueued(now,true,receipt)
                && channel.SendRoom(receipt,room.host_slot) && barrier.Sent(now);
        }
        if(!launch.host)return true;
        bool agreed=true,guest_queued=true;
        for(unsigned char slot=1;slot<=room.member_count;++slot){
            if(!room.Has(slot) || slot==room.local_slot)continue;
            const auto state=room_start_barriers[slot-1].GetPhase();
            agreed=agreed && state==StartPhase::Agreed;
            guest_queued=guest_queued && state==StartPhase::HostAttempt;
        }
        if(!agreed && !guest_queued)return true;
        std::vector<unsigned char> actual;
        if(!CaptureCurrentRoomRoot(actual) || actual!=room_held_setup)return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
        if(guest_queued && !QueueRoomWorld(room_held_start,neo_choice))return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
        // From here on nobody can leave without ending the match. A guest that is just leaving has a new roster on its
        // way to everybody, ahead of these frames: they are dropped then, and so is this START.
        if(agreed && room.serial && !channel.ControlRoom(Crossplay::RoomControl::Started))
            return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
        for(unsigned char slot=1;slot<=room.member_count;++slot){
            if(!room.Has(slot) || slot==room.local_slot)continue;
            auto& barrier=room_start_barriers[slot-1];
            std::vector<unsigned char> frame;
            if(guest_queued){
                if(!barrier.HostQueued(now,true))return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
            }else if(!barrier.Start(now,room_held_start,room_local_routes.host,frame)
                || !channel.SendRoom(frame,slot) || !barrier.Sent(now))return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
        }
        return true;
    }

    void OutgoingRoomWorld(void* manager,const void* event,uint32_t mode,uint32_t target) {
        using namespace CrossplayNativeCodec;
        using CrossplayWorldEvents::Kind;
        if(!Owned() || phase!=Phase::RosterBound || (mode!=1 && mode!=2) || !Detail::Readable(event,4))return;
        const auto edition=launch.channel.edition;
        const auto table=*static_cast<const uintptr_t*>(event);
        Kind kind=Kind::Unknown;
        if(table==LoadProgressDetail::Pin(edition).event_vt)kind=Kind::Progress;
        else if(table==TurnBatchDetail::Pin(edition).event_vt)kind=Kind::Turn;
        else if(table==DesyncTurnDetail::Pin(edition).event_vt)kind=Kind::Desync;
        else if(table==LeaveTurnDetail::Pin(edition).event_vt)kind=Kind::Leave;
        const bool logic=table==PriorityCommandDetail::Pin(edition).event_vt;
        if(kind==Kind::Unknown && !logic)return;
        uintptr_t send=0;
        const auto* room=channel.GetRoom();
        CrossplayNative::RoomRoute own;
        if(!room || manager!=Detail::Transport(edition,send)
            || !room_admission.Resolve(room->local_slot,true,own) || !own.local){Fail();return;}
        if(logic){
            // Every own player command goes to the room (dev.20 sent only the
            // priority command; buildings and roads stayed local and split the
            // worlds). Commands of other players are the ones delivered here.
            if(PriorityCommandDetail::Source(edition,event,own.receiver_cid,own.player_slot))kind=Kind::Priority;
            else if(LogicCommandDetail::Source(edition,event,own.receiver_cid,own.player_slot))kind=Kind::Logic;
            else return;
        }
        for(unsigned char slot=1;slot<=room->member_count;++slot){
            if(!room->Has(slot) || slot==room->local_slot || room_admission.Departed(slot))continue;
            CrossplayNative::RoomRoute remote;
            if(!room_admission.Resolve(slot,true,remote) || remote.local){Fail();return;}
            if(mode==1 && target!=remote.receiver_cid)continue;
            auto& sequence=room_world_sent[slot-1][static_cast<unsigned>(kind)];
            std::vector<unsigned char> frame;
            bool encoded=false;
            if(kind==Kind::Progress && sequence<256)
                encoded=LoadProgressDetail::EncodeRoom(edition,own,remote,sequence+1,event,frame);
            if(kind==Kind::Turn && sequence<UINT32_MAX)
                encoded=TurnBatchDetail::EncodeRoom(edition,room_admission,room->local_slot,slot,sequence+1,event,frame);
            if(kind==Kind::Desync && sequence<CrossplayDesyncTurn::MaxSequence)
                encoded=DesyncTurnDetail::EncodeRoom(edition,own,remote,sequence+1,event,frame);
            if(kind==Kind::Leave && sequence<CrossplayLeaveTurn::MaxSequence)
                encoded=LeaveTurnDetail::EncodeRoom(edition,own,remote,sequence+1,event,frame);
            if(kind==Kind::Priority && sequence<UINT32_MAX)
                encoded=PriorityCommandDetail::EncodeRoom(edition,own,remote,sequence+1,event,frame);
            if(kind==Kind::Logic && sequence<UINT32_MAX)
                encoded=LogicCommandDetail::EncodeRoom(edition,own,remote,sequence+1,event,frame);
            if(!encoded || !channel.SendRoom(frame,slot)){Fail();return;}
            ++sequence;
        }
    }

    // The last turns of a leaver are in the original queue when its departure comes up here. The original asks at once
    // which turn of it is the last one known, so it gets a few frames to take them in.
    bool RoomLeaverSettled() {
        if(!room_leaver_seen)room_leaver_seen=GetTickCount64();
        if(GetTickCount64()-room_leaver_seen<250)return false;
        room_leaver_seen=0;
        return true;
    }

    bool PumpRoomWorld() {
        Crossplay::RoomEvent event;
        while(channel.ReceiveRoom(event))if(!room_world_events.PushRoom(event))return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
        if(!RoomStarted())return !room_world_running && GetTickCount64()-room_world_queued_at<=30000;
        room_world_running=true;
        if(!RoomWorldClockFresh()){
            // Still the menu world: keep delivering load progress, start the
            // ledger only on the room's own clock.
            if(GetTickCount64()-room_world_queued_at>RoomWorldLoadLimit)return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
        }else if(!CrossplayLogisticsActive::Advance()){
            const auto reason=CrossplayLogisticsActive::pending_reason;
            if(CrossplayLogisticsActive::begun || (reason!=3 && reason!=4))return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
        }
        const auto edition=launch.channel.edition;
        using CrossplayWorldEvents::Kind;
        using namespace CrossplayNativeCodec;
        const auto* members=channel.GetRoom();
        const unsigned most=(std::max)(16u,members?4u*members->member_count:0u);
        for(unsigned budget=0;budget<most && !room_world_events.Empty();++budget){
            if(room_world_events.Front()==Kind::Departed){
                if(!RoomLeaverSettled())break;
                if(!room_world_events.DeliverDeparture([&](unsigned char source){return room_admission.Depart(source);}))
                    return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
                continue;
            }
            const auto front=static_cast<unsigned>(room_world_events.Front());bool reached=false;
            if(!room_world_events.DeliverRoom(room_admission,[&](unsigned char source,Kind kind,const auto& wire){
                reached=true;
                switch(kind){
                case Kind::Progress:return LoadProgressDetail::EnqueueRoom(edition,room_admission,source,wire);
                case Kind::Turn:return TurnBatchDetail::EnqueueRoom(edition,room_admission,source,wire);
                case Kind::Desync:return DesyncTurnDetail::EnqueueRoom(edition,room_admission,source,wire);
                case Kind::Priority:return PriorityCommandDetail::EnqueueRoom(edition,room_admission,source,wire);
                case Kind::Logic:return LogicCommandDetail::EnqueueRoom(edition,room_admission,source,wire);
                // Before it goes, a game also names the last turns it knows of itself and of everybody else. Nobody needs
                // that: only those who stay settle on a turn, and only about somebody who is gone.
                case Kind::Leave:return !room_admission.DepartedPosition(CrossplayLeaveTurn::Leaver(wire))
                    || LeaveTurnDetail::EnqueueRoom(edition,room_admission,source,wire);
                default:return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
                }
            })){
                CrossplayDiag::Hold(front*10+(reached?1:0));  // which kind of event, and whether it was handed over
                return CrossplayDiag::Mark(CrossplayDiag::WorldFile+__LINE__);
            }
        }
        return true;
    }
