    CrossplayNative::RoomLobbyAdmission room_admission;
    CrossplayConfigurationReceipt::Interval room_configuration_interval;
    CrossplaySessionConfig::RoomConnections room_local_routes;
    std::vector<unsigned char> room_offer,room_expected_guest;
    unsigned room_receipts=0;
    CrossplayNativeCodec::PendingHistoryRoomReady room_ready_projection;
    bool room_consumer_seen=false,room_guest_receipt_sent=false,room_configuration_complete=false;
    bool room_primed=false;
    bool room_gold_sdk_ready_installed=false;
    bool room_gold_ready_enqueued=false;
    bool room_gold_guest_rows_bound=false;
    bool room_history_rows_confirmed=false;
    ULONGLONG room_configuration_started=0;
    unsigned char room_changed_ready_slot=0;
    std::deque<Crossplay::RoomEvent> room_ready_requests;
    std::vector<unsigned char> room_ready_before,room_ready_after;
    std::vector<unsigned char> room_held_start;
    std::vector<unsigned char> room_held_setup;
    // Root sent to the guests: the Gold host's own original Start rewrites its
    // setup root when it closes the seats (flag set, closed seats dropped from
    // the list), a form no other edition's writer produces. The guests compare
    // against the root taken before the closure; the host keeps checking its
    // own live root against room_held_setup.
    std::vector<unsigned char> room_wire_setup;
    bool room_closed_deferred=false;
    ULONGLONG room_held_start_at=0;
    ULONGLONG room_ready_started=0;
    enum class TeamPhase { Idle, AwaitingReceipts, Applying, AwaitingCommit, Confirmed, GoldConfirmingPlayers, GoldRestoringReady };
    TeamPhase room_team_phase=TeamPhase::Idle;
    CrossplayRoomTeams::Teams room_teams{};
    Crossplay::Digest room_team_config{};
    unsigned room_team_receipts=0;
    ULONGLONG room_team_started=0;
    // CPU seats as 1u<<slot, their choices by slot, and which of them this
    // client has applied. Guests apply added seats one at a time.
    uint32_t room_ai_seats=0,room_ai_applied=0;
    std::array<CrossplayRoomAI::Value,Crossplay::RoomSnapshot::MaximumMembers> room_ai{};
    CrossplayAIProfile::ContextSnapshot room_ai_context{};
    ULONGLONG room_ai_adoption_started=0;
    bool room_teams_reopened=false;
    uint32_t room_closing_seat=0;

    bool ValidateRoomSnapshot(const std::vector<unsigned char>& wire) {
        CrossplaySessionConfig::Layout layout;
        if(!CrossplaySessionConfig::InspectRoom(wire,room_local_routes,layout))return CrossplayDiag::Snap(30);
        return layout.map==launch.room.map || CrossplayDiag::Snap(31);
    }

    bool ReadRoomSnapshot(std::vector<unsigned char>& wire) {
        return CrossplayConfigurationNative::SnapshotRoom(launch.channel.edition,original,room_admission,
            room_local_routes,room_configuration_interval,wire) && ValidateRoomSnapshot(wire);
    }

    bool RoomReadySnapshot(const std::vector<unsigned char>& wire) const {
        CrossplaySessionConfig::Layout layout;
        if(!CrossplaySessionConfig::InspectRoom(wire,room_local_routes,layout))return CrossplayDiag::Mark(__LINE__);
        for(size_t i=0;i<room_local_routes.capacity;++i)
            if(room_local_routes.stations[i]!=UINT32_MAX && wire[layout.slots_at+i*CrossplaySessionConfig::SlotBytes]!=1)return CrossplayDiag::Mark(__LINE__);
        return true;
    }

    bool ReadRoomAIContext(CrossplayAIProfile::ContextSnapshot& context,unsigned* stage) {
        using namespace CrossplayNativeCodec;
        context={};
        if(stage)*stage=1;
        std::vector<unsigned char> wire;
        if(!ReadRoomSnapshot(wire))return CrossplayDiag::Mark(__LINE__);
        auto* cache=CrossplayConfigurationNative::Cache(launch.channel.edition);
        const auto offset=launch.channel.edition==Crossplay::Edition::Gold?0x48:0x44;
        if(!cache || reinterpret_cast<uintptr_t>(cache)!=room_configuration_interval.cache
            || !Detail::Readable(cache+offset,sizeof(uintptr_t)))return CrossplayDiag::Mark(__LINE__);
        CrossplayAIProfile::CacheLock lock(launch.channel.edition,cache);
        if(!lock.acquired || CrossplayConfigurationNative::Cache(launch.channel.edition)!=cache)return CrossplayDiag::Mark(__LINE__);
        const auto slots=*reinterpret_cast<const uintptr_t*>(cache+offset);
        if(!Detail::Readable(reinterpret_cast<const void*>(slots),8*0x18))return CrossplayDiag::Mark(__LINE__);
        context={session,reinterpret_cast<uintptr_t>(cache),slots};
        if(stage)*stage=0;
        return true;
    }

    bool RoomAIApplied() const { return (room_ai_applied&room_ai_seats)==room_ai_seats; }
    uint32_t RoomAIPendingSeat() const {
        for(uint32_t slot=1;slot<=room_ai.size();++slot)
            if((room_ai_seats&~room_ai_applied)&(1u<<slot))return slot;
        return 0;
    }

    bool RoomAIRows(uint32_t slot,unsigned char*& rows,CrossplayAIProfile::ContextSnapshot& context) {
        rows=nullptr;
        CrossplayAIPreparationSource::View view;
        unsigned stage=0;
        if(!slot || slot>room_ai.size() || !(room_ai_seats&(1u<<slot)) || !ReadRoomAIContext(context,nullptr) || !CrossplayAIProfile::Same(context,room_ai_context)
            || !CrossplayAIPreparationSource::CaptureView(launch.channel.edition,room_local_routes.capacity,view,stage)
            || view.rows!=view.getrows || CrossplayAIPreparationSource::ReadRow(view,slot,true).controller!=1
            || !view.Stable())return CrossplayDiag::Mark(__LINE__);
        rows=view.rows;
        return true;
    }

    bool RoomAIMatches(const std::vector<unsigned char>& observed) {
        if(!room_ai_seats)return true;
        uint32_t seats=0;
        if(!RoomAIApplied() || !CrossplayRoomAI::Seats(observed,room_local_routes,seats) || seats!=room_ai_seats)return CrossplayDiag::Mark(__LINE__);
        for(uint32_t slot=1;slot<=room_ai.size();++slot){
            if(!(seats&(1u<<slot)))continue;
            CrossplayRoomAI::Value selected;
            if(!CrossplayRoomAI::ReadSelected(launch.channel.edition,room_local_routes.capacity,slot,selected)
                || !CrossplayRoomAI::Same(selected,room_ai[slot-1]))return CrossplayDiag::Mark(__LINE__);
        }
        return true;
    }

    bool OfferAddedRoomAI(const Crossplay::RoomSnapshot& room,bool& choosing) {
        choosing=false;
        if(!launch.host || !room_ready_requests.empty() || !room_ready_after.empty())return true;
        CrossplaySessionConfig::RoomConnections source;
        std::vector<unsigned char> before,actual;
        if(!CrossplayRoomConfiguration::Decode(room_offer,source,before)
            || source.host!=room_local_routes.host || source.stations!=room_local_routes.stations)return CrossplayDiag::Mark(__LINE__);
        if(!ReadRoomSnapshot(actual))return true;
        if(actual==before)return true;
        // The original chooser closes its neutral seat while the dialog is
        // open. Keep the last committed roster until Cancel or a native CPU
        // selection. Ready events must not apply to those provisional bytes.
        if(CrossplayRoomAI::ChoosingSeat(before,actual,room_local_routes)){
            choosing=true;return true;
        }
        uint32_t slot=0;
        if(!CrossplayRoomAI::AddedSeat(before,actual,room_local_routes,slot))return CrossplayDiag::Mark(__LINE__);
        const auto now=GetTickCount64();
        if(!room_ai_adoption_started)room_ai_adoption_started=now;
        CrossplayRoomAI::Value choice;
        if(!CrossplayRoomAI::ReadSelected(launch.channel.edition,room_local_routes.capacity,slot,choice))
            return now-room_ai_adoption_started<=10000;
        std::vector<unsigned char> offer,option;
        Crossplay::Digest config{};
        if(!CrossplayRoomConfiguration::Encode(room_local_routes,actual,offer)
            || !CrossplaySetupSignatureNative::Hash(offer,config) || !CrossplayRoomAI::Frame(choice,config,option)
            || !channel.BroadcastRoom(offer) || !channel.BroadcastRoom(option))return CrossplayDiag::Mark(__LINE__);
        room_ai_seats|=1u<<slot;room_ai[slot-1]=choice;room_ai_applied|=1u<<slot;
        room_offer=std::move(offer);room_configuration_complete=false;
        room_receipts=1u<<(room.local_slot-1);room_configuration_started=now;
        return true;
    }

    void ResetRoomTeams() {
        room_team_phase=TeamPhase::Idle;
        room_teams={};room_team_config={};
        room_team_receipts=0;room_team_started=0;
    }

    // The original host lobby still lets the host pick a CPU after every human
    // is Ready and the teams were committed. Until an original Start is held,
    // return to the pre-commit path: offer the CPU like before Ready, then
    // synchronize the teams again for the new roster. The host lobby asks for
    // that synchronization only once, so the reopened room does it itself.
    bool ReopenRoomTeamsForAddedAI() {
        if(!launch.host || room_team_phase!=TeamPhase::Confirmed || !room_held_start.empty()
            || !room_ready_requests.empty() || !room_ready_after.empty())return CrossplayDiag::Mark(__LINE__);
        CrossplaySessionConfig::RoomConnections source;
        std::vector<unsigned char> before,actual;
        uint32_t slot=0;
        if(!CrossplayRoomConfiguration::Decode(room_offer,source,before)
            || source.host!=room_local_routes.host || source.stations!=room_local_routes.stations
            || !ReadRoomSnapshot(actual) || !CrossplayRoomAI::AddedSeat(before,actual,room_local_routes,slot))return CrossplayDiag::Mark(__LINE__);
        ResetRoomTeams();
        room_teams_reopened=true;
        return true;
    }

    // The original Start closes every open seat after the held Start was
    // captured. Commit that roster like any other configuration change: offer
    // it, wait for every receipt, synchronize the teams again and capture the
    // setup root from the closed roster. pending stops the root until then.
    bool PumpRoomStartClosure(const Crossplay::RoomSnapshot& room,bool& pending) {
        pending=false;
        if(!launch.host || room_held_start.empty() || room_root_phase!=RoomRootPhase::Idle)return true;
        CrossplaySessionConfig::RoomConnections source;
        std::vector<unsigned char> before,actual,closed;
        if(!CrossplayRoomConfiguration::Decode(room_offer,source,before)
            || source.host!=room_local_routes.host || source.stations!=room_local_routes.stations)return CrossplayDiag::Mark(__LINE__);
        const auto now=GetTickCount64();
        if(ReadRoomSnapshot(actual) && actual==before)return true;
        pending=true;
        if(actual.empty() || !CrossplaySessionConfig::RoomStartClosed(before,room_local_routes,closed) || actual!=closed)
            return now-room_held_start_at<=10000;
        if(!RoomAIMatches(actual) || !CrossplayRoomConfiguration::Encode(room_local_routes,actual,room_offer)
            || !channel.BroadcastRoom(room_offer))return CrossplayDiag::Mark(__LINE__);
        ResetRoomTeams();
        room_teams_reopened=true;
        room_wire_setup.clear();
        if(launch.channel.edition==Crossplay::Edition::Gold)room_wire_setup=room_held_setup;
        room_held_setup.clear();
        room_receipts=1u<<(room.local_slot-1);
        room_configuration_complete=false;
        room_configuration_started=room_held_start_at=now;
        return true;
    }

    // Give every closed seat of the applied roster the neutral preparation
    // identity the host's original lobby wrote with the closure.
    bool ApplyRoomClosedSeats(const std::vector<unsigned char>& roster,bool gold_host) {
        CrossplaySessionConfig::Layout layout;
        if(launch.host || !CrossplaySessionConfig::InspectRoom(roster,room_local_routes,layout,true))return CrossplayDiag::Mark(__LINE__);
        for(uint32_t i=0;i<room_local_routes.capacity;++i){
            if(room_local_routes.stations[i]!=UINT32_MAX || (room_ai_seats&(1u<<(i+1)))
                || roster[layout.slots_at+i*CrossplaySessionConfig::SlotBytes+10]!=2)continue;
            // A Gold host closes its seats in its own root after the exchange;
            // the root it sends still lists them open with its closed flag set.
            if(gold_host && launch.channel.edition!=Crossplay::Edition::Gold){room_closed_deferred=true;continue;}
            bool changed=false;
            if(!CrossplayRoomClosedSeat::Apply(launch.channel.edition,room_local_routes.capacity,i+1,changed))return CrossplayDiag::Mark(__LINE__);
        }
        return true;
    }

    bool PumpRoomAI(const Crossplay::RoomSnapshot& room,const std::vector<unsigned char>& observed) {
        const auto slot=RoomAIPendingSeat();
        if(!slot)return true;
        auto& choice=room_ai[slot-1];
        if(!choice.slot){
            Crossplay::RoomEvent event;
            if(!channel.ReceiveRoom(event))return true;
            Crossplay::Digest config{};
            if(event.source_slot!=room.host_slot || !CrossplaySetupSignatureNative::Hash(room_offer,config)
                || !CrossplayRoomAI::Decode(event.bytes,config,slot,choice))return CrossplayDiag::Mark(__LINE__);
            std::vector<unsigned char> wire(CrossplayAIProfile::WireSize);
            CrossplayChat::Put(wire.data(),CrossplayAIProfile::Class);
            CrossplayChat::Put(wire.data()+4,CrossplayAIProfile::Type);
            CrossplayChat::Put(wire.data()+8,room_local_routes.host);
            wire[12]=1;
            CrossplayChat::Put(wire.data()+13,choice.slot);
            CrossplayChat::Put(wire.data()+17,choice.profile);
            return CrossplayAIProfile::DeliverBound(launch.channel.edition,room_local_routes.host,wire,room_ai_context,
                [&](CrossplayAIProfile::ContextSnapshot& view,unsigned* stage){return ReadRoomAIContext(view,stage);},
                nullptr,launch.channel.edition==Crossplay::Edition::Gold);
        }
        uint32_t native_seats=0;
        if(!CrossplayRoomAI::Seats(observed,room_local_routes,native_seats))return CrossplayDiag::Mark(__LINE__);
        if(!(native_seats&(1u<<slot)))return true;
        CrossplayRoomAI::Value selected;
        if(CrossplayRoomAI::ReadSelected(launch.channel.edition,room_local_routes.capacity,slot,selected)
            && CrossplayRoomAI::Same(selected,choice)){
            room_ai_applied|=1u<<slot;
            return true;
        }
        const auto read_rows=[&,slot](unsigned char*& rows,CrossplayAIProfile::ContextSnapshot& view){
            return RoomAIRows(slot,rows,view);
        };
        if(launch.channel.edition==Crossplay::Edition::Gold)
            return CrossplayRoomAI::ApplyGoldIdentity(choice,read_rows);
        unsigned stage=0;
        if(!CrossplayAIPreparation::ApplyBound(launch.channel.edition,choice,read_rows,stage))return CrossplayDiag::Mark(__LINE__);
        room_ai_applied|=1u<<slot;
        return true;
    }

    bool ReadRoomTeams(CrossplayRoomTeams::Teams& teams) {
        return CrossplayRoomTeams::Capture(launch.channel.edition,original,room_admission,
            room_local_routes,session,teams,room_ai_seats);
    }
    bool RoomSetupConfigurationCurrent() {
        std::vector<unsigned char> observed,expected;
        if(!ReadRoomSnapshot(observed) || !RoomAIMatches(observed))return CrossplayDiag::Mark(__LINE__);
        if(!launch.host)return observed==room_expected_guest;
        CrossplaySessionConfig::RoomConnections source;
        return CrossplayRoomConfiguration::Decode(room_offer,source,expected)
            && source.host==room_local_routes.host && source.stations==room_local_routes.stations && observed==expected;
    }

    bool BeginRoomTeams(const Crossplay::RoomSnapshot& room) {
        if(!launch.host || room_team_phase!=TeamPhase::Idle || !RoomAllHumansReadyObserved()
            || !RoomSetupConfigurationCurrent())return CrossplayDiag::Mark(__LINE__);
        std::vector<unsigned char> frame;
        if(!CrossplaySetupSignatureNative::Hash(room_offer,room_team_config) || !ReadRoomTeams(room_teams)
            || !CrossplayRoomTeams::Frame(CrossplayRoomTeams::Offer,room_team_config,room_local_routes,room_teams,frame,room_ai_seats))return CrossplayDiag::Mark(__LINE__);
        if(!channel.BroadcastRoom(frame)){Fail();return CrossplayDiag::Mark(__LINE__);}
        room_team_receipts=1u<<(room.local_slot-1);
        room_team_started=GetTickCount64();
        room_team_phase=TeamPhase::AwaitingReceipts;
        return true;
    }

    bool DeliverRoomTeams() {
        if(!CrossplayRoomTeams::Deliver(launch.channel.edition,original,room_admission,room_local_routes,session,room_teams,room_ai_seats))return CrossplayDiag::Mark(__LINE__);
        room_team_phase=TeamPhase::Applying;
        return true;
    }

    bool ReceiveRoomTeams(const Crossplay::RoomEvent& event,const Crossplay::RoomSnapshot& room) {
        if(launch.host || room_team_phase!=TeamPhase::Idle || event.source_slot!=room.host_slot
            || !RoomAllHumansReadyObserved() || !RoomSetupConfigurationCurrent()
            || !CrossplaySetupSignatureNative::Hash(room_offer,room_team_config)
            || !CrossplayRoomTeams::Decode(CrossplayRoomTeams::Offer,event.bytes,room_team_config,room_local_routes,room_teams,room_ai_seats))return CrossplayDiag::Mark(__LINE__);
        room_team_started=GetTickCount64();
#ifdef S7_CROSSPLAY_ROOM_WORLD
        if(launch.channel.edition==Crossplay::Edition::Gold){
            if(!CrossplayRoomGoldPreparation::Apply(original,room_admission,room_local_routes,session,
                CrossplayRoomGoldPreparation::Completion::QueueConfirmations))return CrossplayDiag::Mark(__LINE__);
            room_team_phase=TeamPhase::GoldConfirmingPlayers;
            return true;
        }
#endif
        return DeliverRoomTeams();
    }

#ifdef S7_CROSSPLAY_ROOM_WORLD
    bool PumpGoldTeamReady(){
        std::vector<unsigned char> observed;
        CrossplaySessionConfig::Layout layout;
        if(!ReadRoomSnapshot(observed) || !RoomAIMatches(observed)
            || !CrossplaySessionConfig::InspectRoom(observed,room_local_routes,layout)
            || observed.size()!=room_expected_guest.size() || !RoomReadySnapshot(room_expected_guest))return CrossplayDiag::Mark(__LINE__);
        unsigned humans=0,pending=0;
        for(unsigned i=0;i<room_local_routes.capacity;++i){
            if(room_local_routes.stations[i]==UINT32_MAX)continue;
            const auto at=layout.slots_at+i*CrossplaySessionConfig::SlotBytes;
            ++humans;
            if(!observed[at])++pending;
            observed[at]=1;
        }
        if(!humans || observed!=room_expected_guest)return CrossplayDiag::Mark(__LINE__);
        if(room_team_phase==TeamPhase::GoldRestoringReady)return pending || DeliverRoomTeams();
        // Wait for the original Confirmed events to clear every human's Ready
        // before restoring the exact, already committed configuration.
        if(pending!=humans)return true;
        for(unsigned i=0;i<room_local_routes.capacity;++i){
            const auto station=room_local_routes.stations[i];
            if(station!=UINT32_MAX && !EnqueueRoomGoldReadyState(station,static_cast<unsigned char>(i+1),1))return CrossplayDiag::Mark(__LINE__);
        }
        room_team_phase=TeamPhase::GoldRestoringReady;
        return true;
    }
#endif

    bool PumpRoomTeams(const Crossplay::RoomSnapshot& room) {
        if(GetTickCount64()-room_team_started>10000)return CrossplayDiag::Mark(__LINE__);
#ifdef S7_CROSSPLAY_ROOM_WORLD
        if(room_team_phase==TeamPhase::GoldConfirmingPlayers || room_team_phase==TeamPhase::GoldRestoringReady)
            return PumpGoldTeamReady();
#endif
        if(!RoomSetupConfigurationCurrent())return CrossplayDiag::Mark(__LINE__);
        Crossplay::RoomEvent event;
        CrossplayRoomTeams::Teams observed;
        std::vector<unsigned char> frame;
        if(room_team_phase==TeamPhase::AwaitingReceipts) {
            while(channel.ReceiveRoom(event)){
                if(!event.source_slot || event.source_slot>room.member_count
                    || (room_team_receipts&(1u<<(event.source_slot-1)))
                    || !CrossplayRoomTeams::Decode(CrossplayRoomTeams::Applied,event.bytes,room_team_config,room_local_routes,observed,room_ai_seats)
                    || observed!=room_teams)return CrossplayDiag::Mark(__LINE__);
                room_team_receipts|=1u<<(event.source_slot-1);
            }
            if(room_team_receipts!=((1u<<room.member_count)-1))return true;
            if(!ReadRoomTeams(observed) || observed!=room_teams
                || !CrossplayRoomTeams::Frame(CrossplayRoomTeams::Committed,room_team_config,room_local_routes,room_teams,frame,room_ai_seats)
                || !channel.BroadcastRoom(frame))return CrossplayDiag::Mark(__LINE__);
            room_team_phase=TeamPhase::Confirmed;
            // A held Start waits for the root from the recommitted roster.
            if(!room_held_start.empty())room_held_start_at=GetTickCount64();
            return true;
        }
        if(room_team_phase==TeamPhase::Applying){
            if(!ReadRoomTeams(observed) || observed!=room_teams)return true;
            if(!CrossplayRoomTeams::Frame(CrossplayRoomTeams::Applied,room_team_config,room_local_routes,room_teams,frame,room_ai_seats)
                || !channel.SendRoom(frame,room.host_slot))return CrossplayDiag::Mark(__LINE__);
            room_team_phase=TeamPhase::AwaitingCommit;
            return true;
        }
        if(!channel.ReceiveRoom(event))return true;
        if(event.source_slot!=room.host_slot
            || !CrossplayRoomTeams::Decode(CrossplayRoomTeams::Committed,event.bytes,room_team_config,room_local_routes,observed,room_ai_seats)
            || observed!=room_teams || !ReadRoomTeams(observed) || observed!=room_teams)return CrossplayDiag::Mark(__LINE__);
        room_team_phase=TeamPhase::Confirmed;
        return true;
    }

    bool ReadyRoomSupported(const Crossplay::RoomSnapshot& room) const {
        if(!room.host_slot || room.host_slot>room.member_count)return CrossplayDiag::Mark(__LINE__);
        const auto edition=room.members[room.host_slot-1].edition;
#ifdef S7_CROSSPLAY_ROOM_WORLD
        if(edition!=Crossplay::Edition::Gold)
            return edition==Crossplay::Edition::SteamHistory || edition==Crossplay::Edition::UbisoftHistory;
#else
        if(edition!=Crossplay::Edition::Gold)return CrossplayDiag::Mark(__LINE__);
#endif
        for(unsigned i=0;i<room.member_count;++i)
            if(i+1!=room.host_slot && room.members[i].edition==Crossplay::Edition::Gold)return CrossplayDiag::Mark(__LINE__);
        return true;
    }

    bool PrepareRoomHistoryRows(bool saved=false){
        using namespace CrossplayNative;
        using namespace CrossplayNative::HistoryClaimDetail;
        const auto edition=launch.channel.edition;
        if(edition==Crossplay::Edition::Gold || room_history_rows_confirmed)return true;
        Pin pin;
        Interval preparation;
        LobbySnapshot lobby;
        CrossplaySessionConfig::Layout layout;
        std::vector<unsigned char> configuration;
        if(!Layout(edition,pin) || !Methods(edition) || !original.CaptureLobby(lobby) || lobby.host!=launch.host
            || lobby.instance!=session || !HistoryClaimDetail::Capture(pin,lobby,preparation,room_local_routes.capacity)
            || (saved?(launch.host || !resume_stream_observed)
                :(!ReadRoomSnapshot(configuration) || !CrossplaySessionConfig::InspectRoom(configuration,room_local_routes,layout))))return CrossplayDiag::Mark(__LINE__);
        ParticipantEvent confirmed;
        if(!saved && !confirmed.Bind(edition))return CrossplayDiag::Mark(__LINE__);
        for(const auto& member:lobby.members){
            if(member.player.host)continue;
            const auto slot=member.player.slot;
            Participant player;
            CrossplayCastleSetup::Value castle;
            uint32_t member_extra=0;
            if(!room_admission.CaptureMemberSetup(slot,player,castle,member_extra) || player.host
                || player.local!=member.player.local
                || player.connection!=member.player.connection)return CrossplayDiag::Mark(__LINE__);
            const auto* row=reinterpret_cast<const unsigned char*>(preparation.rows)+slot*0x5a8;
            if(CrossplayChat::Word(row+0x5c)==UINT32_MAX && !ClaimOpenHumanRow(pin,preparation,player))return CrossplayDiag::Mark(__LINE__);
            if(CrossplayChat::Word(row+0x5c)!=slot || CrossplayChat::Word(row+0x60)!=3
                || CrossplayChat::Word(row+0x64)!=1)return CrossplayDiag::Mark(__LINE__);
            // Saved castles and player identities come from the resident
            // archive. The lobby may bind an open native row for its controls,
            // while a previously populated saved row keeps its saved data.
            if(saved)continue;
            if(CrossplayChat::Word(row+0x18)!=(player.principal?player.principal:slot))return CrossplayDiag::Mark(__LINE__);
            const bool ready=configuration[layout.slots_at+(slot-1)*CrossplaySessionConfig::SlotBytes]!=0;
            if(!confirmed.ConstructConfirmedSetup(player,castle,member_extra,ready) || !confirmed.EnqueueLocal() || !confirmed.Reset())return CrossplayDiag::Mark(__LINE__);
        }
        LobbySnapshot after;
        Interval owned;
        if(!original.CaptureLobby(after) || !HistoryClaimDetail::Capture(pin,after,owned,room_local_routes.capacity)
            || !Same(preparation,owned))return CrossplayDiag::Mark(__LINE__);
        room_history_rows_confirmed=true;return true;
    }

#ifdef S7_CROSSPLAY_ROOM_WORLD
    bool BindRoomGoldGuestRows(){
        if(launch.host || launch.channel.edition!=Crossplay::Edition::Gold || room_gold_guest_rows_bound)return true;
        // The original Gold lobby reads these rows to label human seats and
        // display its Ready button. Confirmations can reset Ready and belong
        // to the existing team handshake after the original Ready actions.
        if(!CrossplayRoomGoldPreparation::Apply(original,room_admission,room_local_routes,session,
            CrossplayRoomGoldPreparation::Completion::BindRows))return CrossplayDiag::Mark(__LINE__);
        room_gold_guest_rows_bound=true;return true;
    }
#endif

    bool RoomGoldReadyIntent(uint32_t source,uint32_t original_slot,const void* event,std::vector<unsigned char>& wire){
        using namespace CrossplayNativeCodec;
        constexpr auto edition=Crossplay::Edition::Gold;
        const auto* bytes=static_cast<const unsigned char*>(event);
        wire.clear();
        if(!ReadyDetail::Methods(edition) || !ReadyDetail::Source(ReadyDetail::Pin(edition),event,source)
            || !Detail::Readable(bytes,0x18) || CrossplayChat::Word(bytes+0x10)!=original_slot || bytes[0x14]>1)return CrossplayDiag::Mark(__LINE__);
        wire.resize(CrossplayReady::WireSize);
        CrossplayChat::Put(wire.data(),CrossplayReady::Class);
        memcpy(wire.data()+4,bytes+4,9);
        return CrossplayReady::Validate(wire,source);
    }

    bool EnqueueRoomGoldReadyState(uint32_t source,unsigned char slot,unsigned char ready){
        std::vector<unsigned char> state(CrossplayReady::NativeStateSize,0);
        CrossplayChat::Put(state.data(),CrossplayReady::Class);
        CrossplayChat::Put(state.data()+4,CrossplayReady::Type);
        CrossplayChat::Put(state.data()+8,source);
        state[12]=1u;
        CrossplayChat::Put(state.data()+13,slot);
        state[17]=ready;
        return CrossplayNativeCodec::ReadyDetail::EnqueueState(Crossplay::Edition::Gold,state,source,slot);
    }

    // As in a LAN lobby, a guest may change Ready until an original Start is
    // held, also after the teams were committed. The host then reopens the
    // pre-commit path for the new roster.
    inline static constexpr unsigned char RoomReadyMagic[]={'S','7','R','E','A','D','Y',1};
    bool RoomReadyChangeOpen() const {
#ifdef S7_CROSSPLAY_ROOM_WORLD
        if(room_team_phase==TeamPhase::Confirmed)return room_root_phase==RoomRootPhase::Idle && room_held_start.empty();
#endif
        return room_team_phase==TeamPhase::Idle;
    }

    bool HoldRoomGoldSdkReady(void* manager,const void* event){
        if(!Owned() || launch.host || phase!=Phase::RosterBound || !room_gold_sdk_ready_installed
            || !RoomReadyChangeOpen() || launch.channel.edition!=Crossplay::Edition::Gold)return CrossplayDiag::Mark(__LINE__);
        const auto* room=channel.GetRoom();
        if(!room)return CrossplayDiag::Mark(__LINE__);
        CrossplayNative::RoomRoute own,host;
        if(!room_admission.Resolve(room->local_slot,false,own) || !own.local || own.host
            || !room_admission.Resolve(room->host_slot,false,host) || host.local || !host.host)return CrossplayDiag::Mark(__LINE__);
#ifdef S7_CROSSPLAY_ROOM_WORLD
        if(room_saved_started)return CaptureRoomSavedReady(*room,manager,event,2,host.receiver_cid,true);
#endif
        if(!room_primed || !ReadyRoomSupported(*room))return CrossplayDiag::Mark(__LINE__);
        uintptr_t send=0;
        std::vector<unsigned char> intent,frame;
        return manager==CrossplayNativeCodec::Detail::Transport(launch.channel.edition,send)
            && RoomGoldReadyIntent(own.receiver_cid,1,event,intent) && CrossplayReady::Encode(host.peer,intent,own.receiver_cid,frame)
            && channel.SendRoom(frame,room->host_slot);
    }

    void RoomOutgoing(void* manager,const void* event,uint32_t mode,uint32_t target) {
        using namespace CrossplayNativeCodec;
        if(!Owned() || launch.host || !room_primed || phase!=Phase::RosterBound || !RoomReadyChangeOpen())return;
        const auto* room=channel.GetRoom();
        if(!room || !ReadyRoomSupported(*room))return;
        const auto edition=launch.channel.edition;
        if(!Detail::Readable(event,4) || *static_cast<const uintptr_t*>(event)!=ReadyDetail::Pin(edition).event_vt)return;
        CrossplayNative::RoomRoute own,host;
        if(!room_admission.Resolve(room->local_slot,false,own) || !own.local || own.host
            || !room_admission.Resolve(room->host_slot,false,host) || host.local || !host.host){Fail();return;}
        if(mode!=2 && (mode!=1 || target!=host.receiver_cid))return;
        uintptr_t send=0;
        std::vector<unsigned char> intent,frame;
        const bool captured=edition==Crossplay::Edition::Gold?RoomGoldReadyIntent(own.receiver_cid,own.player_slot,event,intent)
            :ReadyDetail::EncodeIntent(edition,own.receiver_cid,event,intent);
        if(manager!=Detail::Transport(edition,send) || !captured
            || !CrossplayReady::Encode(host.peer,intent,own.receiver_cid,frame)
            || !channel.SendRoom(frame,room->host_slot))Fail();
    }

    bool QueueRoomReady(const Crossplay::RoomEvent& event) {
        CrossplayNative::RoomRoute guest;
        std::vector<unsigned char> intent;
        if(!room_held_start.empty() || room_ready_requests.size()>=Crossplay::RoomSnapshot::MaximumMembers
            || !room_admission.Resolve(event.source_slot,false,guest) || guest.local || guest.host
            || !CrossplayReady::Decode(guest.peer,event.bytes,guest.source_cid,guest.receiver_cid,intent))return CrossplayDiag::Mark(__LINE__);
        room_ready_requests.push_back(event);
        return true;
    }

    bool BeginRoomReady(const Crossplay::RoomEvent& event) {
        using namespace CrossplayNativeCodec;
        const auto* original_session=reinterpret_cast<const unsigned char*>(session);
        if(launch.channel.edition==Crossplay::Edition::Gold
            && (!Detail::Readable(original_session,0x34) || CrossplayChat::Word(original_session+0x30)!=2))return CrossplayDiag::Mark(__LINE__);
        CrossplayNative::RoomRoute guest;
        CrossplaySessionConfig::RoomConnections source;
        CrossplaySessionConfig::Layout layout;
        std::vector<unsigned char> intent,previous,native;
        if(!room_admission.Resolve(event.source_slot,false,guest) || guest.local || guest.host
            || !CrossplayReady::Decode(guest.peer,event.bytes,guest.source_cid,guest.receiver_cid,intent)
            || !CrossplayRoomConfiguration::Decode(room_offer,source,previous) || source.capacity!=room_local_routes.capacity
            || source.host!=room_local_routes.host || source.stations!=room_local_routes.stations
            || !CrossplaySessionConfig::InspectRoom(previous,source,layout) || !ReadRoomSnapshot(native) || native!=previous
            || !guest.player_slot || guest.player_slot>source.capacity
            || source.stations[guest.player_slot-1]!=guest.receiver_cid)return CrossplayDiag::Mark(__LINE__);
        const auto ready_at=layout.slots_at+(guest.player_slot-1)*CrossplaySessionConfig::SlotBytes;
        auto desired=previous;
        desired[ready_at]=static_cast<unsigned char>(!previous[ready_at]);
        intent.resize(CrossplayReady::NativeStateSize);
        CrossplayChat::Put(intent.data()+13,guest.player_slot);
        intent[17]=desired[ready_at];
        if(launch.channel.edition==Crossplay::Edition::Gold){
            if(!ReadyDetail::EnqueueState(Crossplay::Edition::Gold,intent,guest.receiver_cid,guest.player_slot))return CrossplayDiag::Mark(__LINE__);
        }else{
            const auto* room=channel.GetRoom();
            intent.resize(CrossplayReady::WireSize);
            if(!room || !CrossplayHistoryHostReady::EnqueueRoom(launch.channel.edition,original,room_admission,
                room->local_slot,event.source_slot,room_local_routes,intent))return CrossplayDiag::Mark(__LINE__);
        }
        room_ready_before=std::move(previous);
        room_ready_after=std::move(desired);
        room_ready_started=GetTickCount64();
        return true;
    }

    bool ReceiveRoomOffer(Crossplay::RoomEvent& event,const Crossplay::RoomSnapshot& room) {
        if(event.source_slot!=room.host_slot)return CrossplayDiag::Mark(__LINE__);
        CrossplaySessionConfig::RoomConnections source;
        std::vector<unsigned char> wire,expected;
        if(!CrossplayRoomConfiguration::Decode(event.bytes,source,wire) || source.capacity!=launch.room.capacity
            || !CrossplaySessionConfig::ProjectRoom(wire,source,room_local_routes,expected)
            || !ValidateRoomSnapshot(expected))return CrossplayDiag::Mark(__LINE__);
        uint32_t cpu=0;
        if(!CrossplayRoomAI::Seats(expected,room_local_routes,cpu))return CrossplayDiag::Mark(__LINE__);
#ifndef S7_CROSSPLAY_ROOM_WORLD
        if(cpu && (room.members[room.host_slot-1].edition!=Crossplay::Edition::Gold
                  || launch.channel.edition==Crossplay::Edition::Gold))return CrossplayDiag::Mark(__LINE__);
#endif
        room_changed_ready_slot=0;
        if(room_primed) {
            if(cpu!=room_ai_seats){
                uint32_t added=0;
                if(!CrossplayRoomAI::AddedSeat(room_expected_guest,expected,room_local_routes,added)
                    || cpu!=(room_ai_seats|(1u<<added)))return CrossplayDiag::Mark(__LINE__);
                room_ai[added-1]={};room_ai_context={};room_ai_applied&=~(1u<<added);
            }else if(std::vector<unsigned char> closed;
                     CrossplaySessionConfig::RoomStartClosed(room_expected_guest,room_local_routes,closed) && closed==expected){
                // The host's original Start closed the open seats: apply the
                // same closed roster before the setup root is compared.
            }else{
                CrossplayConfigurationReadiness::RoomSeatReady change;
                if(!CrossplayConfigurationReadiness::RoomReadyChange(room_expected_guest,expected,room_local_routes,change)
                    || room_local_routes.stations[change.player_slot-1]==room_local_routes.host)return CrossplayDiag::Mark(__LINE__);
                room_changed_ready_slot=change.player_slot;
            }
        }
        room_ai_seats=cpu;
        room_expected_guest=std::move(expected);
        room_offer=std::move(event.bytes);
        room_consumer_seen=room_guest_receipt_sent=room_configuration_complete=false;
        room_gold_ready_enqueued=false;
        room_closing_seat=0;
        room_ready_projection={};
        room_configuration_started=GetTickCount64();
        event.bytes=std::move(wire);
        return CrossplayNativeCodec::EnqueueRoomSessionConfig(room_admission,event,source,launch.room.capacity,launch.room.map);
    }

    bool HoldRoomGoldStart(const void* event) {
        using namespace CrossplayNativeCodec;
#ifdef S7_CROSSPLAY_ROOM_WORLD
        if(room_saved_started)return HoldRoomSavedStart(event);
#endif
        if(!launch.host || !room_held_start.empty())return CrossplayDiag::Hold(1);
        bool deferred=false;
        if(!RoomAllHumansReadyObserved()){
#ifdef S7_CROSSPLAY_ROOM_WORLD
            // History can produce its original start as soon as the final
            // Ready is consumed, before the room commits the new roster.
            std::vector<unsigned char> ready;
            if(launch.channel.edition==Crossplay::Edition::Gold || room_team_phase!=TeamPhase::Idle
                || !room_configuration_complete || room_ready_after.empty() || !room_ready_requests.empty()
                || !ReadRoomSnapshot(ready) || ready!=room_ready_after || !RoomReadySnapshot(ready)
                || !RoomAIMatches(ready))return CrossplayDiag::Hold(2);
            deferred=true;
#else
            return CrossplayDiag::Hold(3);
#endif
        }
        if(!deferred && room_team_phase!=TeamPhase::Idle){
            CrossplayRoomTeams::Teams actual;
            if(room_team_phase!=TeamPhase::Confirmed || !ReadRoomTeams(actual) || actual!=room_teams)return CrossplayDiag::Hold(4);
        }
        const auto p=GameStartDetail::Pin(launch.channel.edition);
        std::vector<unsigned char> wire;
        if(!GameStartDetail::Source(p,event,room_local_routes.host)
            || !Detail::Encode(p,event,wire) || !CrossplayGameStart::Inspect(wire,room_local_routes.host))return CrossplayDiag::Hold(5);
#ifdef S7_CROSSPLAY_ROOM_WORLD
        const bool needs_root=true;
#else
        const bool needs_root=room_ai_seats!=0;
#endif
        if(needs_root && !deferred && !CrossplaySetupRootCapture::CaptureRoom(launch.channel.edition,room_local_routes.capacity,
            [&]{return RoomTeamsConfirmed() && RoomAllHumansReadyObserved();},room_held_setup))return CrossplayDiag::Hold(6);
        room_held_start=std::move(wire);
        room_held_start_at=GetTickCount64();
        return true;
    }

#include "crossplay_production_room_root.inc"
#ifdef S7_CROSSPLAY_ROOM_WORLD
#include "crossplay_production_room_world.inc"
#include "crossplay_production_room_saved.inc"
#endif

    bool PumpRoomReady(const Crossplay::RoomSnapshot& room) {
#ifdef S7_CROSSPLAY_ROOM_WORLD
        if(room_team_phase==TeamPhase::Confirmed && room_root_phase==RoomRootPhase::Idle){
            if(launch.host){
                // Only Ready changes reach the host before its own Start is
                // held: reopen the teams and apply the change like before.
                if(room_held_start.empty()){
                    Crossplay::RoomEvent event;
                    bool changed=false;
                    while(channel.ReceiveRoom(event)){
                        if(!Magic(event.bytes,RoomReadyMagic) || !room_primed || !ReadyRoomSupported(room))return CrossplayDiag::Mark(__LINE__);
                        if(!changed){ResetRoomTeams();room_teams_reopened=true;changed=true;}
                        if(!QueueRoomReady(event))return CrossplayDiag::Mark(__LINE__);
                    }
                    if(changed)return true;
                }
                bool pending=false;
                if(!PumpRoomStartClosure(room,pending))return CrossplayDiag::Mark(__LINE__);
                if(pending)return true;
                ReopenRoomTeamsForAddedAI();
            }else{
                // Before the host's Start, a committed roster can be reopened
                // by a new configuration offer carrying a late CPU seat.
                Crossplay::RoomEvent event;
                if(!channel.ReceiveRoom(event))return true;
                if(!Magic(event.bytes,CrossplayRoomConfiguration::Offer))return ReceiveRoomRoot(room,event);
                ResetRoomTeams();
                return ReceiveRoomOffer(event,room);
            }
        }
#endif
        if(room_team_phase==TeamPhase::Confirmed){
#ifndef S7_CROSSPLAY_ROOM_WORLD
            if(!room_ai_seats)return true;
#endif
            if(!PumpRoomRoot(room))return CrossplayDiag::Mark(__LINE__);
#ifdef S7_CROSSPLAY_ROOM_WORLD
            if(room_root_phase==RoomRootPhase::Confirmed)return PumpRoomStart(room);
#endif
            return true;
        }
        if(room_team_phase!=TeamPhase::Idle)return PumpRoomTeams(room);
        if(!ReadyRoomSupported(room))return true;
#ifdef S7_CROSSPLAY_ROOM_WORLD
        if(!BindRoomGoldGuestRows() || !PrepareRoomHistoryRows())return CrossplayDiag::Mark(__LINE__);
#endif
#ifdef S7_CROSSPLAY_ROOM_WORLD
        if(!SendRoomLobbyNeo(room))return CrossplayDiag::Mark(__LINE__);
#endif
        if(launch.host){
            bool choosing=false;
            if(!OfferAddedRoomAI(room,choosing))return CrossplayDiag::Mark(__LINE__);
            if(choosing || !room_configuration_complete)return true;
#ifdef S7_CROSSPLAY_ROOM_WORLD
            // Same checks as the lobby's own request: every human Ready and
            // the native roster equal to the committed configuration.
            if(room_teams_reopened && BeginRoomTeams(room))room_teams_reopened=false;
#endif
        }
        Crossplay::RoomEvent event;
        if(!launch.host) {
            if(launch.channel.edition==Crossplay::Edition::Gold && !room_gold_sdk_ready_installed){
                if(!CrossplayNativeReady::GoldSdkReadyHold::InstallRoomBound(original,room_admission,room.local_slot,
                    &CaptureRoomGoldSdkReady))return CrossplayDiag::Mark(__LINE__);
                room_gold_sdk_ready_installed=true;
            }
            if(!outgoing_installed) {
                if(!OutgoingObserver::Install(launch.channel.edition,owner,&CaptureOutgoing))return CrossplayDiag::Mark(__LINE__);
                outgoing_installed=true;
            }
            if(!channel.ReceiveRoom(event))return true;
#ifdef S7_CROSSPLAY_ROOM_WORLD
            if(Magic(event.bytes,CrossplayNeoSelection::Magic))return ReceiveRoomLobbyNeo(room,event);
#endif
            if(event.bytes.size()>=sizeof(CrossplayRoomTeams::Offer)
                && !memcmp(event.bytes.data(),CrossplayRoomTeams::Offer,sizeof(CrossplayRoomTeams::Offer)))
                return ReceiveRoomTeams(event,room);
            return ReceiveRoomOffer(event,room);
        }
        if(!start_hold_installed){
            const auto edition=launch.channel.edition;
            const bool installed=edition==Crossplay::Edition::Gold
                ?CrossplayNativeStart::GoldStartHold::InstallRoomBound(original,room_admission,room.local_slot,&CaptureRoomGoldStart)
                :CrossplayNativeStart::HistoryStartHold::InstallRoomBound(original,room_admission,room.local_slot,
                    room_local_routes.capacity,launch.room.map,&CaptureRoomGoldStart,edition);
            if(!installed)return CrossplayDiag::Mark(__LINE__);
            start_hold_installed=true;
        }
        while(channel.ReceiveRoom(event))
            if(!QueueRoomReady(event))return CrossplayDiag::Mark(__LINE__);
        if(room_ready_after.empty()) {
            if(!room_held_start.empty() || room_ready_requests.empty())return true;
            if(!BeginRoomReady(room_ready_requests.front()))return CrossplayDiag::Mark(__LINE__);
            room_ready_requests.pop_front();
            return true;
        }
        const auto now=GetTickCount64();
        std::vector<unsigned char> readback;
        if(now-room_ready_started>10000)return CrossplayDiag::Mark(__LINE__);
        if(!ReadRoomSnapshot(readback) || readback==room_ready_before)return true;
        if(readback!=room_ready_after || !CrossplayRoomConfiguration::Encode(room_local_routes,readback,room_offer)
            || !channel.BroadcastRoom(room_offer))return CrossplayDiag::Mark(__LINE__);
        room_ready_before.clear();room_ready_after.clear();
        room_receipts=1u<<(room.local_slot-1);
        room_configuration_complete=false;
        room_configuration_started=now;
        return true;
    }

    void RoomConfigurationConsumed(void* cache,const unsigned char* event) {
        using namespace CrossplayNativeCodec;
        if(launch.host || phase!=Phase::RosterBound || room_expected_guest.empty())return;
        if(reinterpret_cast<uintptr_t>(cache)!=room_configuration_interval.cache){Fail();return;}
        const auto p=SessionConfigDetail::Pin(launch.channel.edition);
        std::vector<unsigned char> wire,canonical;
        if(!SessionConfigDetail::RoomSource(p,event,room_local_routes) || !Detail::Encode(p,event,wire)
            || !CrossplaySessionConfig::ProjectRoom(wire,room_local_routes,room_local_routes,canonical,true)) {
            Fail();
            return;
        }
        if(canonical==room_expected_guest)room_consumer_seen=true;
    }

    bool PumpRoomConfiguration(const Crossplay::RoomSnapshot& room) {
        const auto now=GetTickCount64();
        if(!room_configuration_started)room_configuration_started=now;
        if(room_configuration_complete)return true;
        bool saved=false;
#ifdef S7_CROSSPLAY_ROOM_WORLD
        saved=room_saved_started || (launch.host && !resume_ui_token.empty());
#endif
        // A guest without an offer waits for the host like any lobby (a saved room is offered once every human
        // seat of its save is taken); each offer starts the deadline again.
        if(!saved && (launch.host || !room_offer.empty()) && now-room_configuration_started>10000)return CrossplayDiag::Mark(__LINE__);
        if(!room_configuration_interval.cache) {
            const auto cache=CrossplayConfigurationNative::Cache(launch.channel.edition);
            if(!cache){CrossplayDiag::Wait(__LINE__);return now-room_configuration_started<=10000;}
            if(!room_admission.CaptureConfigurationRoutes(launch.room.capacity,room_local_routes))return CrossplayDiag::Mark(__LINE__);
            room_configuration_interval={owner,session,reinterpret_cast<uintptr_t>(cache)};
        }
#ifdef S7_CROSSPLAY_ROOM_WORLD
        if(saved)return PumpRoomSaved(room);
#endif
        std::vector<unsigned char> readback;
        if(launch.host) {
            if(room_offer.empty()) {
                if(!ReadRoomSnapshot(readback))return true;
                if(!CrossplayRoomAI::Seats(readback,room_local_routes,room_ai_seats))return CrossplayDiag::Mark(__LINE__);
#ifndef S7_CROSSPLAY_ROOM_WORLD
                if(room_ai_seats && launch.channel.edition!=Crossplay::Edition::Gold)return CrossplayDiag::Mark(__LINE__);
#endif
                for(uint32_t slot=1;slot<=room_ai.size();++slot)
                    if((room_ai_seats&(1u<<slot)) && !CrossplayRoomAI::ReadSelected(launch.channel.edition,
                        room_local_routes.capacity,slot,room_ai[slot-1]))return true;
                if(!CrossplayRoomConfiguration::Encode(room_local_routes,readback,room_offer))return CrossplayDiag::Mark(__LINE__);
                // One AI frame per CPU seat, in seat order: guests adopt them in that order.
                std::vector<std::vector<unsigned char>> ai_offers;
                if(room_ai_seats){
                    Crossplay::Digest config{};
                    if(!CrossplaySetupSignatureNative::Hash(room_offer,config))return CrossplayDiag::Mark(__LINE__);
                    for(uint32_t slot=1;slot<=room_ai.size();++slot){
                        if(!(room_ai_seats&(1u<<slot)))continue;
                        ai_offers.emplace_back();
                        if(!CrossplayRoomAI::Frame(room_ai[slot-1],config,ai_offers.back()))return CrossplayDiag::Mark(__LINE__);
                    }
                    room_ai_applied=room_ai_seats;
                }
                if(!channel.BroadcastRoom(room_offer))return CrossplayDiag::Mark(__LINE__);
                for(const auto& ai_offer:ai_offers)if(!channel.BroadcastRoom(ai_offer))return CrossplayDiag::Mark(__LINE__);
                room_receipts=1u<<(room.local_slot-1);
                return true;
            }
            Crossplay::RoomEvent event;
            while(channel.ReceiveRoom(event)) {
                constexpr unsigned char ready_magic[]={'S','7','R','E','A','D','Y',1};
                if(event.bytes.size()>=sizeof(ready_magic) && !memcmp(event.bytes.data(),ready_magic,sizeof(ready_magic))) {
                    if(!room_primed || !ReadyRoomSupported(room) || !QueueRoomReady(event))return CrossplayDiag::Mark(__LINE__);
                    continue;
                }
                if(!event.source_slot || event.source_slot>room.member_count || event.source_slot==room.host_slot
                    || (room_receipts&(1u<<(event.source_slot-1)))
                    || !CrossplayRoomConfiguration::MatchesReceipt(room_offer,event.bytes))return CrossplayDiag::Mark(__LINE__);
                room_receipts|=1u<<(event.source_slot-1);
            }
            if(room_receipts!=(1u<<room.member_count)-1)return true;
            std::vector<unsigned char> verified,commit;
            if(!ReadRoomSnapshot(readback)
                || !RoomAIMatches(readback)
                || !CrossplayRoomConfiguration::Acknowledge(room_offer,room_local_routes,readback,verified)
                || !CrossplayRoomConfiguration::Commit(room_offer,verified,commit)
                || !channel.BroadcastRoom(commit))return CrossplayDiag::Mark(__LINE__);
            room_configuration_complete=room_primed=true;
            return true;
        }
        if(room_offer.empty()) {
            Crossplay::RoomEvent event;
            if(!channel.ReceiveRoom(event))return CrossplayDiag::Wait(__LINE__);
#ifdef S7_CROSSPLAY_ROOM_WORLD
            if(Magic(event.bytes,RoomSavedOffer))return ReceiveRoomSavedConfiguration(event);
#endif
            return ReceiveRoomOffer(event,room);
        }
        if(room_guest_receipt_sent){
            Crossplay::RoomEvent event;
            if(!channel.ReceiveRoom(event))return CrossplayDiag::Wait(__LINE__);
            if(event.source_slot!=room.host_slot || !CrossplayRoomConfiguration::MatchesCommit(room_offer,event.bytes)
                || !ReadRoomSnapshot(readback) || readback!=room_expected_guest)return CrossplayDiag::Mark(__LINE__);
            if(!RoomAIMatches(readback))return CrossplayDiag::Mark(__LINE__);
            room_configuration_complete=room_primed=true;
            return true;
        }
        if(!room_consumer_seen)return CrossplayDiag::Wait(__LINE__);
        if(!ReadRoomSnapshot(readback))return CrossplayDiag::Wait(__LINE__);
        {
            CrossplaySessionConfig::Layout layout;
            CrossplayDiag::Difference(readback,room_expected_guest,
                CrossplaySessionConfig::InspectRoom(readback,room_local_routes,layout)?layout.slots_at:0);
        }
        if(room_ai_seats && !RoomAIApplied()){CrossplayDiag::Wait(__LINE__);return PumpRoomAI(room,readback);}
        if(!RoomAIMatches(readback))return CrossplayDiag::Mark(__LINE__);
        using namespace CrossplayNativeCodec;
        if(room_ready_projection.session) {
            const auto status=ObserveHistoryRoomReady(launch.channel.edition,original,room_admission,
                room_local_routes,room_ready_projection);
            if(status==ReadyObservation::Invalid)return CrossplayDiag::Mark(__LINE__);
            if(status!=ReadyObservation::Applied || readback!=room_expected_guest)return CrossplayDiag::Wait(__LINE__);
        } else if(uint32_t closing=0;
                  readback!=room_expected_guest && CrossplaySessionConfig::RoomClosePending(readback,room_expected_guest,room_local_routes,closing)) {
            // Seats closed by the host reach History only through the
            // original seat event. One seat at a time, after its transition.
            if(room_closing_seat==closing)return CrossplayDiag::Wait(__LINE__);
            if(!CrossplayRoomClosedSeat::DeliverSlotClosed(launch.channel.edition,room_local_routes.host,closing))return CrossplayDiag::Mark(__LINE__);
            room_closing_seat=closing;
            return CrossplayDiag::Wait(__LINE__);
        } else if(readback!=room_expected_guest) {
            // Project only the held seat, after the original consumer saw the
            // exact offer. Any other change still blocks the receipt.
            CrossplayConfigurationReadiness::RoomSeatReady ready;
            if(room_changed_ready_slot) {
                if(!CrossplayConfigurationReadiness::RoomReadyChange(readback,room_expected_guest,room_local_routes,ready)
                    || ready.player_slot!=room_changed_ready_slot)return CrossplayDiag::Wait(__LINE__);
            } else if(CrossplayConfigurationReadiness::CompareRoom(room_expected_guest,readback,room_local_routes,ready)
                    !=CrossplayConfigurationReadiness::Difference::HostOnly)return CrossplayDiag::Wait(__LINE__);
            if(launch.channel.edition==Crossplay::Edition::Gold){
                if(room_gold_ready_enqueued)return CrossplayDiag::Wait(__LINE__);
                const auto source=room_local_routes.stations[ready.player_slot-1];
                if(!EnqueueRoomGoldReadyState(source,ready.player_slot,ready.value))return CrossplayDiag::Mark(__LINE__);
                room_gold_ready_enqueued=true;
                return CrossplayDiag::Wait(__LINE__);
            }
            CrossplayDiag::Wait(__LINE__);
            return ApplyHistoryRoomReady(launch.channel.edition,original,room_admission,room_local_routes,
                ready.player_slot,ready.value,room_ready_projection);
        }
        if(!ApplyRoomClosedSeats(readback,room.members[room.host_slot-1].edition==Crossplay::Edition::Gold))return CrossplayDiag::Mark(__LINE__);
        std::vector<unsigned char> receipt;
        if(!CrossplayRoomConfiguration::Acknowledge(room_offer,room_local_routes,readback,receipt)
            || !channel.SendRoom(receipt,room.host_slot))return CrossplayDiag::Mark(__LINE__);
        room_guest_receipt_sent=true;
        return true;
    }

    // A room bound without a map (the host chooses any map in the game's browser): take the host's session map and the
    // player count of its map setup before the room configuration, the start hold or the saved paths read them.
    bool ResolveRoomMap() {
        if(!launch.host || launch.room.map!=CrossplaySessionConfig::HostChoiceMap)return true;
        using namespace CrossplayNativeCodec;
        const auto edition=launch.channel.edition;
        const auto* cache=CrossplayConfigurationNative::Cache(edition);
        std::string map;
        if(!cache || !Detail::Readable(cache,0x34) || !SessionConfigDetail::NativeString(cache+0x24,map)
            || !CrossplaySessionConfig::RelativeMap(map) || map==CrossplaySessionConfig::HostChoiceMap)return CrossplayDiag::Mark(__LINE__);
        unsigned capacity=0;
        for(unsigned candidate=4;candidate>=2 && !capacity;--candidate){
            CrossplayAIPreparationSource::View view;unsigned stage=0;
            if(CrossplayAIPreparationSource::CaptureView(edition,candidate,view,stage))capacity=candidate;
        }
        const auto* room=channel.GetRoom();
        if(!room || !capacity || room->member_count>capacity)return CrossplayDiag::Mark(__LINE__);
        for(unsigned i=0;i<room->member_count;++i)if(launch.room.map_slots[i]>capacity)return CrossplayDiag::Mark(__LINE__);
        // The host bound all seats it offered; the roster grows into them while the room is open
        // (docs/OPEN-ROOMS-PLAN.md), so the positions beyond the present members stay, unless the chosen map has
        // no such position: a guest for such a seat ends the admission instead of taking a position twice.
        auto slots=launch.room.map_slots;
        for(size_t i=room->member_count;i<slots.size();++i)if(slots[i]>capacity)
            for(size_t j=i;j<slots.size();++j)slots[j]=0;
        if(!CrossplayProduction::ResolveHostChoice(map,static_cast<unsigned char>(capacity),slots))return CrossplayDiag::Mark(__LINE__);
        launch.room.map_slots=slots;launch.room.map=map;launch.room.capacity=static_cast<unsigned char>(capacity);
        return true;
    }

    // Roster growth (docs/OPEN-ROOMS-PLAN.md): a guest joined the open room. The admission binds it into the native
    // lobby; the room configuration, Ready, teams and the NEO choice then start again for the grown roster, as after
    // the first roster. Ready flags and CPU seats stay in the native lobby and travel in the new offer. A held START,
    // a setup root or a world in progress cannot grow: the host's START closes the room before it is held.
    bool ResetRoomForGrowth() {
#ifdef S7_CROSSPLAY_ROOM_WORLD
        // A saved room is offered only once every human seat of the save is taken (CaptureRoomSavedSource), so it
        // grows until then like any room.
        if(room_world_arming || room_world_queued || room_saved_started || room_root_phase!=RoomRootPhase::Idle)
            return CrossplayDiag::Mark(__LINE__);
        room_saved_selection_wait=0;room_saved_waiting_humans=false;
        room_lobby_neo_context_bound=false;room_lobby_neo_context={};room_lobby_neo_choice={};
#endif
        if(!room_held_start.empty() || !room_held_setup.empty())return CrossplayDiag::Mark(__LINE__);
        room_configuration_interval={};room_local_routes={};
        room_offer.clear();room_expected_guest.clear();room_receipts=0;
        room_ready_projection={};
        room_consumer_seen=room_guest_receipt_sent=room_configuration_complete=room_primed=false;
        room_gold_guest_rows_bound=room_history_rows_confirmed=false;
        room_gold_ready_enqueued=false;
        room_configuration_started=0;
        room_changed_ready_slot=0;
        room_ready_requests.clear();room_ready_before.clear();room_ready_after.clear();
        room_ready_started=0;
        ResetRoomTeams();room_teams_reopened=false;
        room_ai_context={};room_ai_adoption_started=0;
        // The host reads its CPU seats again with the new offer; a guest adopts them again from it.
        room_ai_seats=room_ai_applied=0;room_ai={};
        room_closing_seat=0;room_closed_deferred=false;
        room_wire_setup.clear();
        CrossplayDiag::Mark(__LINE__);
        return true;
    }

    bool PumpRoomLobby() {
#ifdef S7_CROSSPLAY_ROOM_WORLD
        if(room_world_queued)return PumpRoomWorld();
#endif
        const auto* snapshot=channel.GetRoom();
        if(phase==Phase::Connecting) {
            if(!snapshot || !lobby_captured)return true;
            if(!ResolveRoomMap())return false;
            const auto* event=static_cast<const unsigned char*>(original.Get());
            if(!event || !InstallGoldSlot()
                || !room_admission.Begin(channel,snapshot->local_slot,launch.room.map_slots,event+0x44,extra))return CrossplayDiag::Mark(__LINE__);
            if(!original.Reset())return CrossplayDiag::Mark(__LINE__);
            phase=Phase::Admitting;
        }
        if(!room_admission.Poll())return CrossplayDiag::Mark(__LINE__);
        if(room_admission.GetState()!=CrossplayNative::AdmissionState::RosterBound){
            // The admission left RosterBound only for a grown roster.
            if(phase==Phase::RosterBound){
                if(!ResetRoomForGrowth())return false;
                phase=Phase::Admitting;
            }
            return true;
        }
        phase=Phase::RosterBound;
        snapshot=channel.GetRoom();
        if(!snapshot)return CrossplayDiag::Mark(__LINE__);
#ifdef S7_CROSSPLAY_ROOM_WORLD
        if(!neo_installed && !InstallNeo())return CrossplayDiag::Mark(__LINE__);
#endif
        if(!launch.host && launch.channel.edition!=Crossplay::Edition::Gold && !backend_projected){
            if(!CrossplayNative::ProjectHistoryRoomGuestHost(original,room_admission,snapshot->local_slot,snapshot->host_slot))return CrossplayDiag::Mark(__LINE__);
            backend_projected=true;
        }
        if(room_configuration_complete)return PumpRoomReady(*snapshot);
        return PumpRoomConfiguration(*snapshot);
    }
