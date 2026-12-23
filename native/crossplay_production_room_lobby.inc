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
    bool room_teams_reopened=false;
    ULONGLONG room_teams_refused_at=0;
    // Gold host: its own Ready went away and is on its way back (RestoreRoomHostReady).
    ULONGLONG room_host_ready_since=0,room_host_ready_sent=0;
    bool room_host_ready_reported=false;
    static constexpr ULONGLONG RoomHostReadyWait=5000,RoomHostReadyRetry=500;
    bool room_teams_refusal_reported=false;
    // Guest: the seats whose record (CPU choice or closed-seat values) follows the received offer, the closed seats'
    // values, and the seat and original event (54 open, 55 closed, 57 CPU) that is on its way to the native lobby.
    uint32_t room_seat_records=0,room_seat_changing=0,room_row_waiting=0;
    ULONGLONG room_row_since=0;
    unsigned room_seat_event=0;
    std::array<CrossplayRoomClosedSeat::Values,Crossplay::RoomSnapshot::MaximumMembers> room_seat_values{};
    ULONGLONG room_seat_opened=0,room_seat_wait=0;
    // Host: when its lobby page last changed a seat. The change reaches the native lobby a moment later; until then the
    // seat is not given to a player.
    static constexpr ULONGLONG RoomSeatSettles=1500;
    std::array<ULONGLONG,CrossplaySessionConfig::Slots> room_seat_edited{};
    // How long a member may take to answer. A player who loads or switches windows keeps the seat, as in a LAN lobby;
    // the broker notices a lost connection by itself.
    static constexpr ULONGLONG RoomPatience=30000;
    // A START that is dropped again (a guest left meanwhile): the seats it closed are opened again.
    uint32_t room_start_open_seats=0;
    // What the lobby page tells its player ("<number>:<reason>", a new number is a new message): "left" and "again" for
    // a START that was given up because somebody left or because the settings had to be compared once more, "settings"
    // when everybody is Ready and the settings still do not match.
    unsigned room_notice_number=0;const char* room_notice="";
    void RoomNotice(const char* reason){++room_notice_number;room_notice=reason;}
    // Guest: Ready as the last committed roster shows it (-1: none yet), and the Ready the player asked for that no
    // roster shows yet. It survives a restart of the synchronization and is sent again then.
    int room_ready_shown=-1,room_ready_wish=-1;
    uint32_t room_ready_host=UINT32_MAX;
    bool room_ready_wish_sent=false;
    // Set by a hook that found the lobby between two rosters; the next pump starts the synchronization again.
    bool room_lost_step=false;

    // Before the world begins, an open room answers a problem with a new synchronization and not with its end.
    bool RoomRecoverable() const {
        const auto* room=channel.GetRoom();
        if(!launch.IsRoom() || !room || !room->serial || channel.GetState()!=Crossplay::State::Connected
            || (phase!=Phase::RosterBound && phase!=Phase::Admitting))return false;
#ifdef S7_CROSSPLAY_ROOM_WORLD
        return !room_world_arming && !room_world_queued && !room_world_running && !room_saved_started;
#else
        return true;
#endif
    }
    void LoseRoomStep(unsigned line=__builtin_LINE()){
        CrossplayDiag::Mark(line);
        if(RoomRecoverable())room_lost_step=true;else Fail(line);
    }
    // The lobby step failed here. The admission counts these restarts: a game that never gets through leaves the room.
    bool RecoverRoom() {
        room_lost_step=false;
        char text[96]{};
        const bool named=CrossplayDiag::RestartLine(text,sizeof(text),!room_held_start.empty());
        if(phase!=Phase::RosterBound || !RoomRecoverable() || !room_admission.Repair() || !ResetRoomForGrowth())return false;
        if(named)ReportFailureLine(text);
        phase=Phase::Admitting;
        return true;
    }
    // Host: a guest broke the protocol. The room goes on without it.
    bool BlameRoomGuest(unsigned char slot,unsigned line) {
        CrossplayDiag::Mark(line);
        return launch.host && RoomRecoverable() && room_admission.Blame(slot);
    }
    // Host: these guests did not answer in time.
    bool BlameRoomMissing(unsigned received,unsigned line) {
        const auto* room=channel.GetRoom();
        const unsigned missing=room?room->Mask()&~received:0;
        CrossplayDiag::Mark(line);
        if(!missing)return false;
        for(unsigned char slot=1;slot<=room->member_count;++slot)
            if((missing&(1u<<(slot-1))) && !BlameRoomGuest(slot,line))return false;
        return true;
    }
    // The next frame that counts: not from a guest that is already out, and a guest listens to the other guests only
    // about the world.
    bool ReceiveRoomFrame(Crossplay::RoomEvent& event) {
        const auto* room=channel.GetRoom();
        while(channel.ReceiveRoom(event)){
            if(room_admission.Expelled(event.source_slot) || TakeRoomOptions(event))continue;
#ifdef S7_CROSSPLAY_ROOM_WORLD
            if(room && room->serial && !launch.host && event.source_slot!=room->host_slot
                && CrossplayWorldEvents::Identify(event.bytes)==CrossplayWorldEvents::Kind::Unknown)continue;
#else
            if(room && room->serial && !launch.host && event.source_slot!=room->host_slot)continue;
#endif
            return true;
        }
        return false;
    }

#include "crossplay_production_room_options.inc"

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

    // The roster the guests hold (or are receiving), from the host's last offer.
    bool RoomOfferedRoster(std::vector<unsigned char>& roster) const {
        CrossplaySessionConfig::RoomConnections source;
        return CrossplayRoomConfiguration::Decode(room_offer,source,roster)
            && source.host==room_local_routes.host && source.stations==room_local_routes.stations;
    }

    // The host's native lobby with the free seats of the offered roster: the host may change those at any time.
    bool ReadRoomHumans(const std::vector<unsigned char>& offered,std::vector<unsigned char>& wire) {
        std::vector<unsigned char> actual;
        return ReadRoomSnapshot(actual) && CrossplaySessionConfig::RoomFreeSeatsFrom(actual,offered,room_local_routes,wire);
    }

    using RoomAIChoices=std::array<CrossplayRoomAI::Value,Crossplay::RoomSnapshot::MaximumMembers>;
    bool ReadRoomAIChoices(uint32_t seats,RoomAIChoices& choices) {
        choices={};
        for(uint32_t slot=1;slot<=choices.size();++slot)
            if((seats&(1u<<slot)) && !CrossplayRoomAI::ReadSelected(launch.channel.edition,room_local_routes.capacity,
                slot,choices[slot-1]))return false;
        return true;
    }

    // Offer a roster and, in seat order, the record of every seat that is a CPU or closed in it.
    bool OfferRoomRoster(const Crossplay::RoomSnapshot& room,const std::vector<unsigned char>& roster,const RoomAIChoices& choices) {
        std::vector<unsigned char> offer;
        std::vector<std::vector<unsigned char>> records;
        Crossplay::Digest config{};
        uint32_t cpu=0,closed=0;
        if(!CrossplayRoomConfiguration::Encode(room_local_routes,roster,offer)
            || !CrossplaySetupSignatureNative::Hash(offer,config) || !CrossplayRoomAI::Seats(roster,room_local_routes,cpu)
            || !CrossplaySessionConfig::RoomClosedSeats(roster,room_local_routes,closed))return CrossplayDiag::Mark(__LINE__);
        for(uint32_t slot=1;slot<=room_local_routes.capacity;++slot){
            if(!((cpu|closed)&(1u<<slot)))continue;
            records.emplace_back();
            if(cpu&(1u<<slot)){
                if(!CrossplayRoomAI::Frame(choices[slot-1],config,records.back()))return CrossplayDiag::Mark(__LINE__);
                continue;
            }
            CrossplayRoomClosedSeat::Values values;
            if(!CrossplayRoomClosedSeat::Read(launch.channel.edition,room_local_routes.capacity,slot,values)
                || !CrossplayRoomClosedSeat::Frame(values,config,records.back()))return CrossplayDiag::Mark(__LINE__);
        }
        if(!channel.BroadcastRoom(offer))return CrossplayDiag::Mark(__LINE__);
        for(const auto& record:records)if(!channel.BroadcastRoom(record))return CrossplayDiag::Mark(__LINE__);
        room_ai_seats=room_ai_applied=cpu;room_ai=choices;
        room_offer=std::move(offer);
        room_receipts=1u<<(room.local_slot-1);
        room_configuration_complete=false;
        room_configuration_started=GetTickCount64();
        return true;
    }

    // The host's free seats as the guests should see them, when they differ from the offered roster: a CPU added,
    // removed or changed, in any number. The original chooser closes its seat while the dialog is open; that is not
    // a change. Returns false while nothing changed, or while a CPU's choice is not readable yet.
    bool RoomSeatsEdited(std::vector<unsigned char>& roster,RoomAIChoices& choices) {
        std::vector<unsigned char> before,actual;
        uint32_t cpu=0;
        if(!RoomOfferedRoster(before) || !ReadRoomSnapshot(actual)
            || !CrossplaySessionConfig::RoomOffered(actual,room_local_routes,true,roster)
            || !CrossplayRoomAI::Seats(roster,room_local_routes,cpu) || !ReadRoomAIChoices(cpu,choices))return false;
        std::vector<unsigned char> opened;
        if(!CrossplaySessionConfig::RoomOffered(before,room_local_routes,true,opened)
            || !CrossplaySessionConfig::RoomFreeSeatsFrom(before,roster,room_local_routes,roster))return false;
        if(roster!=opened)return true;
        for(size_t i=0;i<choices.size();++i)
            if((cpu&(1u<<(i+1))) && !CrossplayRoomAI::Same(choices[i],room_ai[i]))return true;
        return false;
    }

    bool OfferRoomSeats(const Crossplay::RoomSnapshot& room) {
        if(!launch.host || !room_ready_requests.empty() || !room_ready_after.empty())return true;
        std::vector<unsigned char> before,humans,roster;
        RoomAIChoices choices;
        if(!RoomOfferedRoster(before))return CrossplayDiag::Mark(__LINE__);
        if(!ReadRoomHumans(before,humans))return true;
        if(humans!=before)return CrossplayDiag::Mark(__LINE__);
        return !RoomSeatsEdited(roster,choices) || OfferRoomRoster(room,roster,choices);
    }

    void ResetRoomTeams() {
        room_team_phase=TeamPhase::Idle;
        room_teams={};room_team_config={};
        room_team_receipts=0;room_team_started=0;
    }

    // The original host lobby still lets the host change free seats and teams after every human is Ready and the
    // teams were committed or are being committed. Return to the pre-commit path: offer the seats, then synchronize
    // the teams again. The host lobby asks for that only once, so the reopened room does it itself.
    bool RoomTeamsEdited() {
        std::vector<unsigned char> roster;
        RoomAIChoices choices;
        CrossplayRoomTeams::Teams teams;
        return RoomSeatsEdited(roster,choices)
            || (room_held_start.empty() && RoomSetupConfigurationCurrent() && ReadRoomTeams(teams) && teams!=room_teams);
    }
    void ReopenRoomTeams() {
        ResetRoomTeams();
        room_teams_reopened=true;
    }

    // The original Start closes every open seat after the held Start was
    // captured. Commit that roster like any other configuration change: offer
    // it, wait for every receipt, synchronize the teams again and capture the
    // setup root from the closed roster. pending stops the root until then.
    bool PumpRoomStartClosure(const Crossplay::RoomSnapshot& room,bool& pending) {
        pending=false;
        if(!launch.host || room_held_start.empty() || room_root_phase!=RoomRootPhase::Idle)return true;
        std::vector<unsigned char> before,actual,closing,closed,edited;
        RoomAIChoices choices;
        if(!RoomOfferedRoster(before))return CrossplayDiag::Mark(__LINE__);
        const auto now=GetTickCount64();
        const bool readable=ReadRoomSnapshot(actual) && CrossplaySessionConfig::RoomOffered(actual,room_local_routes,false,closing);
        // A CPU picked right before Start is offered first, then the closure.
        if(readable && RoomSeatsEdited(edited,choices)){
            pending=true;
            room_held_start_at=now;
            ReopenRoomTeams();
            return OfferRoomRoster(room,edited,choices);
        }
        if(readable && closing==before)return true;
        pending=true;
        uint32_t seats=0;
        CrossplayRoomClosedSeat::Values values;
        bool ready=readable && CrossplaySessionConfig::RoomStartClosed(before,room_local_routes,closed) && closing==closed
            && CrossplaySessionConfig::RoomClosedSeats(closed,room_local_routes,seats) && ReadRoomAIChoices(room_ai_seats,choices);
        for(uint32_t slot=1;ready && slot<=room_local_routes.capacity;++slot)
            if(seats&(1u<<slot))ready=CrossplayRoomClosedSeat::Read(launch.channel.edition,room_local_routes.capacity,slot,values);
        if(!ready)return now-room_held_start_at<=RoomPatience || CrossplayDiag::Mark(__LINE__);
        ReopenRoomTeams();
        room_held_setup.clear();
        room_held_start_at=now;
        return OfferRoomRoster(room,closing,choices);
    }

    // Give every closed seat of the applied roster the neutral preparation
    // identity the host's original lobby wrote with the closure.
    bool ApplyRoomClosedSeats(const std::vector<unsigned char>& roster) {
        CrossplaySessionConfig::Layout layout;
        if(launch.host || !CrossplaySessionConfig::InspectRoom(roster,room_local_routes,layout,true))return CrossplayDiag::Mark(__LINE__);
        for(uint32_t i=0;i<room_local_routes.capacity;++i){
            if(room_local_routes.stations[i]!=UINT32_MAX || (room_ai_seats&(1u<<(i+1)))
                || roster[layout.slots_at+i*CrossplaySessionConfig::SlotBytes+10]!=2)continue;
            bool changed=false;
            if(!CrossplayRoomClosedSeat::Apply(launch.channel.edition,room_local_routes.capacity,i+1,changed)
                || (room_seat_values[i].slot && !CrossplayRoomClosedSeat::Write(launch.channel.edition,
                    room_local_routes.capacity,room_seat_values[i])))return CrossplayDiag::Mark(__LINE__);
        }
        return true;
    }

    // Guest: the record of one CPU or closed seat of the received offer.
    bool ReceiveRoomSeat(const Crossplay::RoomSnapshot& room,const Crossplay::RoomEvent& event,uint32_t slot) {
        Crossplay::Digest config{};
        if(event.source_slot!=room.host_slot || !CrossplaySetupSignatureNative::Hash(room_offer,config))return CrossplayDiag::Mark(__LINE__);
        if(!(room_ai_seats&(1u<<slot)))
            return CrossplayRoomClosedSeat::Decode(event.bytes,config,slot,room_seat_values[slot-1]) || CrossplayDiag::Mark(__LINE__);
        CrossplayRoomAI::Value choice;
        if(!CrossplayRoomAI::Decode(event.bytes,config,slot,choice))return CrossplayDiag::Mark(__LINE__);
        if(!(room_ai_applied&(1u<<slot)) || !CrossplayRoomAI::Same(choice,room_ai[slot-1])){
            room_ai[slot-1]=choice;
            room_ai_applied&=~(1u<<slot);
        }
        return true;
    }

    bool DeliverRoomAI(const CrossplayRoomAI::Value& choice) {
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

    // Guest: true once the seat's preparation row is free. The player who had it may just have left: the original clears
    // the row a moment after its lobby does. When it does not, this client does the same after a second.
    bool FreeRoomRow(uint32_t slot) {
        const auto now=GetTickCount64();
        if(room_row_waiting!=slot){room_row_waiting=slot;room_row_since=now;}
        if(!CrossplayRoomClosedSeat::OpenRow(launch.channel.edition,room_local_routes.capacity,slot,now-room_row_since>=1000))return false;
        room_row_waiting=0;
        return true;
    }

    // Guest: bring every free seat to the offered roster through the original seat events, one seat at a time. pending
    // until the native lobby shows all of them; a human seat is not touched.
    bool PumpRoomSeats(const Crossplay::RoomSnapshot& room,const std::vector<unsigned char>& observed,bool& pending) {
        pending=true;
        for(uint32_t slot=1;slot<=room_local_routes.capacity;++slot){
            if(!(room_seat_records&(1u<<slot)))continue;
            Crossplay::RoomEvent event;
            if(!ReceiveRoomFrame(event))return true;
            if(!ReceiveRoomSeat(room,event,slot))return CrossplayDiag::Mark(__LINE__);
            room_seat_records&=~(1u<<slot);
        }
        CrossplaySessionConfig::Layout layout,wanted_layout;
        if(!CrossplaySessionConfig::InspectRoom(observed,room_local_routes,layout)
            || !CrossplaySessionConfig::InspectRoom(room_expected_guest,room_local_routes,wanted_layout)
            || layout.slots_at!=wanted_layout.slots_at)return CrossplayDiag::Mark(__LINE__);
        const auto edition=launch.channel.edition;
        const unsigned capacity=room_local_routes.capacity;
        for(uint32_t slot=1;slot<=capacity;++slot){
            if(room_local_routes.stations[slot-1]!=UINT32_MAX)continue;
            const auto at=layout.slots_at+(slot-1)*CrossplaySessionConfig::SlotBytes+10;
            const unsigned native=observed[at],wanted=room_expected_guest[at];
            const uint32_t bit=1u<<slot;
            const bool moving=room_seat_changing==slot;
            if(wanted==4){
                if(room_ai_applied&bit)continue;
                const auto& choice=room_ai[slot-1];
                CrossplayRoomAI::Value selected;
                if(native==4 && CrossplayRoomAI::ReadSelected(edition,capacity,slot,selected) && CrossplayRoomAI::Same(selected,choice)){
                    room_ai_applied|=bit;room_seat_changing=0;
                    continue;
                }
                if(!moving || room_seat_event!=57){
                    if(!FreeRoomRow(slot))return CrossplayDiag::Wait(__LINE__);
                    if(!DeliverRoomAI(choice))return CrossplayDiag::Mark(__LINE__);
                    room_seat_changing=slot;room_seat_event=57;
                    return true;
                }
                if(native!=4)return true;
                const auto read_rows=[&,slot](unsigned char*& rows,CrossplayAIProfile::ContextSnapshot& view){
                    return RoomAIRows(slot,rows,view);
                };
                if(edition==Crossplay::Edition::Gold)
                    return CrossplayRoomAI::ApplyGoldIdentity(choice,read_rows) || CrossplayDiag::Mark(__LINE__);
                unsigned stage=0;
                if(!CrossplayAIPreparation::ApplyBound(edition,choice,read_rows,stage))return CrossplayDiag::Mark(__LINE__);
                room_ai_applied|=bit;room_seat_changing=0;
                continue;
            }
            if(wanted!=1 && wanted!=2)continue;
            if(native!=wanted){
                const unsigned event=wanted==1?54:55;
                if(moving && room_seat_event==event)return true;
                if(!CrossplayRoomClosedSeat::DeliverSlot(edition,room_local_routes.host,slot,wanted==1))return CrossplayDiag::Mark(__LINE__);
                room_seat_changing=slot;room_seat_event=event;
                return true;
            }
            if(moving)room_seat_changing=0;
            // A removed CPU or closed seat leaves its identity; ApplyRoomClosedSeats gives a closed seat its own.
            if(!FreeRoomRow(slot))return CrossplayDiag::Wait(__LINE__);
        }
        pending=false;
        return true;
    }

    // A free place in this client's native lobby for a joining player. The host chooses the position (RoomSeatChooser);
    // a guest frees the position the host chose (RoomSeatPreparer) when its lobby still shows an earlier CPU there.
    bool ReadRoomSeatStates(std::array<unsigned,CrossplaySessionConfig::Slots>& states,std::array<bool,CrossplaySessionConfig::Slots>& invited) const {
        using namespace CrossplayNativeCodec;
        auto* cache=CrossplayConfigurationNative::Cache(launch.channel.edition);
        const auto offset=launch.channel.edition==Crossplay::Edition::Gold?0x48:0x44;
        if(!cache || !Detail::Readable(cache+offset,sizeof(uintptr_t)))return false;
        CrossplayAIProfile::CacheLock lock(launch.channel.edition,cache);
        if(!lock.acquired)return false;
        const auto* rows=*reinterpret_cast<const unsigned char* const*>(cache+offset);
        if(!Detail::Readable(rows,states.size()*0x18))return false;
        for(size_t i=0;i<states.size();++i){
            states[i]=CrossplayChat::Word(rows+i*0x18);
            invited[i]=rows[i*0x18+12]!=0;
        }
        return true;
    }
    bool OpenRoomSeat(uint32_t slot,uint32_t host) {
        const auto now=GetTickCount64();
        if(room_seat_changing==slot && room_seat_event==54 && now-room_seat_opened<2000)return true;
        room_seat_changing=slot;room_seat_event=54;room_seat_opened=now;
        return CrossplayRoomClosedSeat::DeliverSlot(launch.channel.edition,host,slot,true);
    }
    // A seat belongs to a player from the moment the host gives it away, as in a LAN lobby, also while the player does
    // not show in it yet. The host's page may not put a CPU there or close it any more.
    bool RoomSeatFree(unsigned slot,bool edit) {
        if(!slot || slot>room_seat_edited.size())return true;
        for(unsigned member=1;member<=Crossplay::RoomSnapshot::MaximumMembers;++member)
            if(room_admission.MapSlot(static_cast<unsigned char>(member))==slot)return false;
        if(edit)room_seat_edited[slot-1]=GetTickCount64();
        return true;
    }
    unsigned char ChooseRoomSeat(uint32_t taken,const std::string& name) {
        std::array<unsigned,CrossplaySessionConfig::Slots> states{};
        std::array<bool,CrossplaySessionConfig::Slots> invited{};
        if(!ReadRoomSeatStates(states,invited))return 0;
        const auto free=[&](uint32_t slot,unsigned state){return !(taken&(1u<<slot)) && states[slot-1]==state;};
        // A saved game brings its own seats: everybody gets the one it had, by name; somebody else the first free one.
        if(!resume_ui_token.empty()){
#ifdef S7_CROSSPLAY_ROOM_WORLD
            if(room_saved_seats){
                for(uint32_t slot=2;slot<=launch.room.capacity;++slot)
                    if((room_saved_seats&(1u<<slot)) && !(taken&(1u<<slot)) && room_saved_players.rows[slot].name==name)return static_cast<unsigned char>(slot);
                for(uint32_t slot=2;slot<=launch.room.capacity;++slot)
                    if((room_saved_seats&(1u<<slot)) && !(taken&(1u<<slot)))return static_cast<unsigned char>(slot);
                return 0;
            }
#endif
            for(uint32_t slot=2;slot<=launch.room.capacity;++slot)if(free(slot,1))return static_cast<unsigned char>(slot);
            for(uint32_t slot=2;slot<=launch.room.capacity;++slot)if(!(taken&(1u<<slot)))return static_cast<unsigned char>(slot);
            return 0;
        }
        const auto now=GetTickCount64();
        if(!room_seat_wait)room_seat_wait=now;
        bool settling=false;
        for(const bool private_seat:{false,true})
            for(uint32_t slot=2;slot<=launch.room.capacity;++slot)
                if(free(slot,1) && invited[slot-1]==private_seat){
                    if(room_seat_edited[slot-1] && now-room_seat_edited[slot-1]<RoomSeatSettles
                        && now-room_seat_wait<RoomPatience){settling=true;continue;}
                    CrossplayRoomClosedSeat::OpenRow(launch.channel.edition,launch.room.capacity,slot);
                    room_seat_wait=0;
                    return static_cast<unsigned char>(slot);
                }
        if(settling)return 0;
        // No open seat is left, but the player was let in before the host took the last one: the last CPU makes room,
        // after a while also a closed seat (its chooser may still be open).
        for(const unsigned state:{4u,2u}){
            if(state==2 && now-room_seat_wait<RoomPatience)break;
            for(uint32_t slot=launch.room.capacity;slot>=2;--slot)
                if(free(slot,state)){
                    OpenRoomSeat(slot,captured_player.connection);
                    return 0;
                }
        }
        return 0;
    }

    // Guest: true once the position is open here.
    bool PrepareRoomSeat(uint32_t slot,uint32_t host) {
        std::array<unsigned,CrossplaySessionConfig::Slots> states{};
        std::array<bool,CrossplaySessionConfig::Slots> invited{};
        if(!slot || slot>launch.room.capacity || !ReadRoomSeatStates(states,invited))return false;
        if(states[slot-1]==2 || states[slot-1]==4){OpenRoomSeat(slot,host);return false;}
        CrossplayRoomClosedSeat::OpenRow(launch.channel.edition,launch.room.capacity,slot);
        return true;
    }

    // Closed seats of the offered configuration; their teams are committed with the players' (crossplay_room_teams.h).
    uint32_t RoomClosedSeats() const {
        CrossplaySessionConfig::RoomConnections source;
        std::vector<unsigned char> roster;
        uint32_t seats=0;
        return CrossplayRoomConfiguration::Decode(room_offer,source,roster)
            && CrossplaySessionConfig::RoomClosedSeats(roster,source,seats)?seats:0;
    }
    bool ReadRoomTeams(CrossplayRoomTeams::Teams& teams) {
        return CrossplayRoomTeams::Capture(launch.channel.edition,original,room_admission,
            room_local_routes,session,teams,room_ai_seats,RoomClosedSeats());
    }
    // Host: the native lobby still is the offered roster (an open chooser or a private seat does not count). Guest: it
    // is exactly the received one.
    bool RoomSetupConfigurationCurrent() {
        std::vector<unsigned char> observed,expected,seats;
        if(!ReadRoomSnapshot(observed) || !RoomAIMatches(observed))return CrossplayDiag::Mark(__LINE__);
        if(!launch.host)return observed==room_expected_guest;
        if(!RoomOfferedRoster(expected))return CrossplayDiag::Mark(__LINE__);
        for(const bool open_closed:{false,true})
            if(CrossplaySessionConfig::RoomOffered(observed,room_local_routes,open_closed,seats) && seats==expected)return true;
        return false;
    }

    bool BeginRoomTeams(const Crossplay::RoomSnapshot& room) {
        CrossplayDiag::teams={};
        if(!launch.host || room_team_phase!=TeamPhase::Idle)return CrossplayDiag::Mark(__LINE__) || CrossplayDiag::Teams(1);
        if(!RoomAllHumansReadyObserved()){
            // A guest can still press READY. The host cannot: name its seat (RestoreRoomHostReady gave up).
            std::vector<unsigned char> observed;
            unsigned host_slot=0;
            if(ReadRoomSnapshot(observed))CrossplaySessionConfig::RoomHostUnready(observed,room_local_routes,host_slot);
            return CrossplayDiag::Mark(__LINE__) || CrossplayDiag::Teams(2,host_slot);
        }
        CrossplayDiag::last=0;
        if(!RoomSetupConfigurationCurrent())return CrossplayDiag::Teams(3);
        std::vector<unsigned char> frame;
        if(!CrossplaySetupSignatureNative::Hash(room_offer,room_team_config))return CrossplayDiag::Mark(__LINE__) || CrossplayDiag::Teams(4);
        if(!ReadRoomTeams(room_teams)
            || !CrossplayRoomTeams::Frame(CrossplayRoomTeams::Offer,room_team_config,room_local_routes,room_teams,frame,room_ai_seats,RoomClosedSeats()))return CrossplayDiag::Mark(__LINE__);
        if(!channel.BroadcastRoom(frame)){Fail();return CrossplayDiag::Mark(__LINE__);}
        room_team_receipts=1u<<(room.local_slot-1);
        room_team_started=GetTickCount64();
        room_team_phase=TeamPhase::AwaitingReceipts;
        return true;
    }

    // Everyone is Ready, but the exchange does not begin: the reason goes into the support package once.
    bool StartRoomTeams(const Crossplay::RoomSnapshot& room) {
        if(BeginRoomTeams(room)){room_teams_refused_at=0;return true;}
        if(CrossplayDiag::teams.code<=2 && !CrossplayDiag::teams.slot){room_teams_refused_at=0;return false;}
        const auto now=GetTickCount64();
        if(!room_teams_refused_at)room_teams_refused_at=now;
        char text[96]{};
        if(!room_teams_refusal_reported && now-room_teams_refused_at>5000 && CrossplayDiag::TeamsLine(text,sizeof(text))){
            room_teams_refusal_reported=true;ReportFailureLine(text);RoomNotice("settings");
        }
        return false;
    }

    bool DeliverRoomTeams() {
        if(!CrossplayRoomTeams::Deliver(launch.channel.edition,original,room_admission,room_local_routes,session,room_teams,room_ai_seats,RoomClosedSeats()))return CrossplayDiag::Mark(__LINE__);
        room_team_phase=TeamPhase::Applying;
        return true;
    }

    bool ReceiveRoomTeams(const Crossplay::RoomEvent& event,const Crossplay::RoomSnapshot& room) {
        // The host may start the synchronization again when it changed a team or a seat meanwhile.
        if(!launch.host)ResetRoomTeams();
        if(launch.host || event.source_slot!=room.host_slot || !RoomAllHumansReadyObserved() || !RoomSetupConfigurationCurrent()
            || !CrossplaySetupSignatureNative::Hash(room_offer,room_team_config)
            || !CrossplayRoomTeams::Decode(CrossplayRoomTeams::Offer,event.bytes,room_team_config,room_local_routes,room_teams,room_ai_seats,RoomClosedSeats()))return CrossplayDiag::Mark(__LINE__);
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
        if(GetTickCount64()-room_team_started>RoomPatience)
            return room_team_phase==TeamPhase::AwaitingReceipts && BlameRoomMissing(room_team_receipts,__LINE__);
#ifdef S7_CROSSPLAY_ROOM_WORLD
        if(room_team_phase==TeamPhase::GoldConfirmingPlayers || room_team_phase==TeamPhase::GoldRestoringReady)
            return PumpGoldTeamReady();
#endif
        Crossplay::RoomEvent event;
        CrossplayRoomTeams::Teams observed;
        std::vector<unsigned char> frame;
        if(room_team_phase==TeamPhase::AwaitingReceipts) {
            bool changed=false;
            while(ReceiveRoomFrame(event)){
                if(Magic(event.bytes,RoomReadyMagic)){
                    // A guest took back its Ready while the teams were on their way. After Start it is too late.
                    if(!room_held_start.empty())continue;
                    if(QueueRoomReady(event))changed=true;
                    else if(!BlameRoomGuest(event.source_slot,__LINE__))return false;
                    continue;
                }
                if(!Magic(event.bytes,CrossplayRoomTeams::Applied)){
                    if(!BlameRoomGuest(event.source_slot,__LINE__))return false;
                    continue;
                }
                // A receipt for teams that were replaced before it arrived says nothing about these.
                if(!CrossplayRoomTeams::Decode(CrossplayRoomTeams::Applied,event.bytes,room_team_config,room_local_routes,observed,room_ai_seats,RoomClosedSeats())
                    || observed!=room_teams)continue;
                room_team_receipts|=1u<<(event.source_slot-1);
            }
            if(changed || RoomTeamsEdited()){ReopenRoomTeams();return true;}
            if(!RoomSetupConfigurationCurrent())return true;
            if(room_team_receipts!=room.Mask())return true;
            if(!ReadRoomTeams(observed) || observed!=room_teams
                || !CrossplayRoomTeams::Frame(CrossplayRoomTeams::Committed,room_team_config,room_local_routes,room_teams,frame,room_ai_seats,RoomClosedSeats())
                || !channel.BroadcastRoom(frame))return CrossplayDiag::Mark(__LINE__);
            room_team_phase=TeamPhase::Confirmed;
            // A held Start waits for the root from the recommitted roster.
            if(!room_held_start.empty())room_held_start_at=GetTickCount64();
            return true;
        }
        if(!RoomSetupConfigurationCurrent())return CrossplayDiag::Mark(__LINE__);
        if(room_team_phase==TeamPhase::Applying){
            if(!ReadRoomTeams(observed) || observed!=room_teams)return true;
            if(!CrossplayRoomTeams::Frame(CrossplayRoomTeams::Applied,room_team_config,room_local_routes,room_teams,frame,room_ai_seats,RoomClosedSeats())
                || !channel.SendRoom(frame,room.host_slot))return CrossplayDiag::Mark(__LINE__);
            room_team_phase=TeamPhase::AwaitingCommit;
            return true;
        }
        if(!ReceiveRoomFrame(event))return true;
        if(Magic(event.bytes,CrossplayRoomConfiguration::Offer)){
            ResetRoomTeams();
            return ReceiveRoomOffer(event,room);
        }
        if(Magic(event.bytes,CrossplayRoomTeams::Offer))return ReceiveRoomTeams(event,room);
        if(event.source_slot!=room.host_slot
            || !CrossplayRoomTeams::Decode(CrossplayRoomTeams::Committed,event.bytes,room_team_config,room_local_routes,observed,room_ai_seats,RoomClosedSeats())
            || observed!=room_teams || !ReadRoomTeams(observed) || observed!=room_teams)return CrossplayDiag::Mark(__LINE__);
        room_team_phase=TeamPhase::Confirmed;
        return true;
    }

    bool ReadyRoomSupported(const Crossplay::RoomSnapshot& room) const {
        if(!room.Has(room.host_slot))return CrossplayDiag::Mark(__LINE__);
        const auto edition=room.members[room.host_slot-1].edition;
#ifdef S7_CROSSPLAY_ROOM_WORLD
        if(edition!=Crossplay::Edition::Gold)
            return edition==Crossplay::Edition::SteamHistory || edition==Crossplay::Edition::UbisoftHistory;
#else
        if(edition!=Crossplay::Edition::Gold)return CrossplayDiag::Mark(__LINE__);
#endif
        for(unsigned i=0;i<room.member_count;++i)
            if(room.Has(i+1) && i+1!=room.host_slot && room.members[i].edition==Crossplay::Edition::Gold)return CrossplayDiag::Mark(__LINE__);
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

    // Guest: the player pressed Ready. True when the host cannot be told right now (the lobby is between two rosters,
    // or the teams are on their way): PumpRoomReadyWish sends it as soon as it can.
    bool WishRoomReady() {
        if(launch.host || room_ready_shown<0 || !RoomRecoverable())return false;
        room_ready_wish=(room_ready_wish<0?room_ready_shown:room_ready_wish)?0:1;
        room_ready_wish_sent=phase==Phase::RosterBound && room_primed && RoomReadyChangeOpen()
            && room_admission.GetState()==CrossplayNative::AdmissionState::RosterBound;
        return !room_ready_wish_sent;
    }
    bool PumpRoomReadyWish(const Crossplay::RoomSnapshot& room) {
        if(launch.host || room_ready_wish<0)return true;
        if(room_ready_shown==room_ready_wish){room_ready_wish=-1;return true;}
        if(room_ready_wish_sent || !room_primed || !room_configuration_complete || !RoomReadyChangeOpen())return true;
        CrossplayNative::RoomRoute own,host;
        std::vector<unsigned char> intent(CrossplayReady::WireSize),frame;
        if(!room_admission.Resolve(room.local_slot,false,own) || !own.local || own.host
            || !room_admission.Resolve(room.host_slot,false,host) || host.local || !host.host)return CrossplayDiag::Mark(__LINE__);
        CrossplayChat::Put(intent.data(),CrossplayReady::Class);
        CrossplayChat::Put(intent.data()+4,CrossplayReady::Type);
        CrossplayChat::Put(intent.data()+8,own.receiver_cid);
        intent[12]=1;
        if(!CrossplayReady::Validate(intent,own.receiver_cid) || !CrossplayReady::Encode(host.peer,intent,own.receiver_cid,frame)
            || !channel.SendRoom(frame,room.host_slot))return CrossplayDiag::Mark(__LINE__);
        room_ready_wish_sent=true;
        return true;
    }

    bool HoldRoomGoldSdkReady(void* manager,const void* event){
        if(Owned() && !launch.host && room_gold_sdk_ready_installed && WishRoomReady())return true;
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
        const auto edition=launch.channel.edition;
        if(Owned() && WishRoomOption(event,mode))return;
        if(!Owned() || launch.host || (mode!=2 && (mode!=1 || target!=room_ready_host)) || !Detail::Readable(event,4)
            || *static_cast<const uintptr_t*>(event)!=ReadyDetail::Pin(edition).event_vt || WishRoomReady()
            || !room_primed || phase!=Phase::RosterBound || !RoomReadyChangeOpen())return;
        const auto* room=channel.GetRoom();
        if(!room || !ReadyRoomSupported(*room))return;
        CrossplayNative::RoomRoute own,host;
        if(!room_admission.Resolve(room->local_slot,false,own) || !own.local || own.host
            || !room_admission.Resolve(room->host_slot,false,host) || host.local || !host.host){LoseRoomStep();return;}
        if(mode!=2 && (mode!=1 || target!=host.receiver_cid))return;
        uintptr_t send=0;
        std::vector<unsigned char> intent,frame;
        const bool captured=edition==Crossplay::Edition::Gold?RoomGoldReadyIntent(own.receiver_cid,own.player_slot,event,intent)
            :ReadyDetail::EncodeIntent(edition,own.receiver_cid,event,intent);
        if(manager!=Detail::Transport(edition,send) || !captured
            || !CrossplayReady::Encode(host.peer,intent,own.receiver_cid,frame)
            || !channel.SendRoom(frame,room->host_slot))LoseRoomStep();
    }

    bool QueueRoomReady(const Crossplay::RoomEvent& event) {
        CrossplayNative::RoomRoute guest;
        std::vector<unsigned char> intent;
        // The host pressed Start before this arrived: the committed roster plays, as in a LAN lobby.
        if(!room_held_start.empty())return true;
        if(room_ready_requests.size()>=4*Crossplay::RoomSnapshot::MaximumMembers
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
            || !CrossplaySessionConfig::InspectRoom(previous,source,layout) || !ReadRoomHumans(previous,native) || native!=previous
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
        uint32_t closed=0;
        CrossplayConfigurationReadiness::RoomSeatReady change;
        if(room_primed && CrossplayConfigurationReadiness::RoomReadyChange(room_expected_guest,expected,room_local_routes,change)) {
            if(room_local_routes.stations[change.player_slot-1]==room_local_routes.host)return CrossplayDiag::Mark(__LINE__);
            room_changed_ready_slot=change.player_slot;
        } else {
            // Free seats changed (or this is the first roster): a record follows for every CPU and closed seat. The
            // humans keep what was committed.
            std::vector<unsigned char> humans;
            if((room_primed && (!CrossplaySessionConfig::RoomFreeSeatsFrom(expected,room_expected_guest,room_local_routes,humans)
                    || humans!=room_expected_guest))
                || !CrossplaySessionConfig::RoomClosedSeats(expected,room_local_routes,closed))return CrossplayDiag::Mark(__LINE__);
            room_seat_records=cpu|closed;
            room_seat_values={};
            room_ai_applied&=cpu;
            for(uint32_t slot=1;slot<=room_ai.size();++slot)if(!(cpu&(1u<<slot)))room_ai[slot-1]={};
        }
        room_ai_seats=cpu;
        room_expected_guest=std::move(expected);
        room_offer=std::move(event.bytes);
        room_consumer_seen=room_guest_receipt_sent=room_configuration_complete=false;
        room_gold_ready_enqueued=false;
        room_seat_changing=0;room_seat_event=0;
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
                || !ReadRoomHumans(room_ready_after,ready) || ready!=room_ready_after
                || !RoomReadySnapshot(ready))return CrossplayDiag::Hold(2);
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
        std::array<unsigned,CrossplaySessionConfig::Slots> states{};
        std::array<bool,CrossplaySessionConfig::Slots> invited{};
        room_start_open_seats=0;
        if(ReadRoomSeatStates(states,invited))
            for(uint32_t slot=1;slot<=room_local_routes.capacity;++slot)if(states[slot-1]==1)room_start_open_seats|=1u<<slot;
        room_held_start=std::move(wire);
        room_held_start_at=GetTickCount64();
        return true;
    }

    // The host has no READY button: the original host lobby always counts it as ready. Gold still clears the host's own
    // Ready whenever a colour, team or position event of another player arrives (0xa536d0, 0xaa81c0). That Ready is part
    // of the committed roster, so START would wait for it forever (lab run 11). Give it back with the original event,
    // before the roster is read again. True while it is on its way.
    bool RestoreRoomHostReady() {
        if(!launch.host || launch.channel.edition!=Crossplay::Edition::Gold || !room_held_start.empty()
            || (room_team_phase!=TeamPhase::Idle && room_team_phase!=TeamPhase::Confirmed))return false;
        std::vector<unsigned char> wire;
        unsigned slot=0;
        if(!ReadRoomSnapshot(wire) || !CrossplaySessionConfig::RoomHostUnready(wire,room_local_routes,slot)){
            room_host_ready_since=room_host_ready_sent=0;return false;
        }
        const auto now=GetTickCount64();
        if(!room_host_ready_since)room_host_ready_since=now;
        // Never hold the room for it: after this the roster goes on as it is and the checks name the reason.
        if(now-room_host_ready_since>RoomHostReadyWait){CrossplayDiag::Mark(__LINE__);return false;}
        const auto* original_session=reinterpret_cast<const unsigned char*>(session);
        if(!CrossplayNativeCodec::Detail::Readable(original_session,0x34) || CrossplayChat::Word(original_session+0x30)!=2
            || (room_host_ready_sent && now-room_host_ready_sent<RoomHostReadyRetry))return true;
        room_host_ready_sent=now;
        if(!EnqueueRoomGoldReadyState(room_local_routes.host,static_cast<unsigned char>(slot),1))CrossplayDiag::Mark(__LINE__);
        else if(!room_host_ready_reported){room_host_ready_reported=true;ReportFailureLine("crossplay-host-ready-restored");}
        return true;
    }

#include "crossplay_production_room_root.inc"
#ifdef S7_CROSSPLAY_ROOM_WORLD
#include "crossplay_production_room_world.inc"
#include "crossplay_production_room_saved.inc"
#endif

    bool PumpRoomReady(const Crossplay::RoomSnapshot& room) {
        if(RestoreRoomHostReady())return true;
#ifdef S7_CROSSPLAY_ROOM_WORLD
        if(room_team_phase==TeamPhase::Confirmed && room_root_phase==RoomRootPhase::Idle){
            if(launch.host){
                // Only Ready changes reach the host before its own Start is
                // held: reopen the teams and apply the change like before.
                if(room_held_start.empty()){
                    Crossplay::RoomEvent event;
                    bool changed=false;
                    while(ReceiveRoomFrame(event)){
                        if(Magic(event.bytes,CrossplayRoomTeams::Applied))continue;
                        if(!Magic(event.bytes,RoomReadyMagic) || !room_primed || !ReadyRoomSupported(room) || !QueueRoomReady(event)){
                            if(!BlameRoomGuest(event.source_slot,__LINE__))return false;
                            continue;
                        }
                        if(!changed){ReopenRoomTeams();changed=true;}
                    }
                    if(changed)return true;
                    if(RoomTeamsEdited()){ReopenRoomTeams();return true;}
                }
                bool pending=false;
                if(!PumpRoomStartClosure(room,pending))return CrossplayDiag::Mark(__LINE__);
                if(pending)return true;
            }else{
                // Before the host's Start, a committed roster can be reopened
                // by a new configuration offer or new teams.
                Crossplay::RoomEvent event;
                if(!ReceiveRoomFrame(event))return true;
                if(Magic(event.bytes,CrossplayRoomTeams::Offer))return ReceiveRoomTeams(event,room);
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
            if(!OfferRoomSeats(room))return CrossplayDiag::Mark(__LINE__);
            if(!room_configuration_complete)return true;
#ifdef S7_CROSSPLAY_ROOM_WORLD
            // Same checks as the lobby's own request: every human Ready and
            // the native roster equal to the committed configuration.
            if(room_teams_reopened && StartRoomTeams(room))room_teams_reopened=false;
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
            if(!ReceiveRoomFrame(event))return true;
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
        while(ReceiveRoomFrame(event))
            if(!Magic(event.bytes,CrossplayRoomTeams::Applied) && !QueueRoomReady(event)
                && !BlameRoomGuest(event.source_slot,__LINE__))return false;
        if(room_ready_after.empty()) {
            if(!room_held_start.empty() || room_ready_requests.empty())return true;
            if(!BeginRoomReady(room_ready_requests.front()))return CrossplayDiag::Mark(__LINE__);
            room_ready_requests.pop_front();
            return true;
        }
        const auto now=GetTickCount64();
        std::vector<unsigned char> readback;
        if(now-room_ready_started>RoomPatience)return CrossplayDiag::Mark(__LINE__);
        // The Ready change is committed with the offered seats; an edit of a free seat is offered after it.
        if(!ReadRoomHumans(room_ready_before,readback) || readback==room_ready_before)return true;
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
        if(reinterpret_cast<uintptr_t>(cache)!=room_configuration_interval.cache){LoseRoomStep();return;}
        const auto p=SessionConfigDetail::Pin(launch.channel.edition);
        std::vector<unsigned char> wire,canonical;
        if(!SessionConfigDetail::RoomSource(p,event,room_local_routes) || !Detail::Encode(p,event,wire)
            || !CrossplaySessionConfig::ProjectRoom(wire,room_local_routes,room_local_routes,canonical,true)) {
            LoseRoomStep();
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
        if(!saved && (launch.host || !room_offer.empty()) && now-room_configuration_started>RoomPatience)
            return launch.host && !room_offer.empty() && BlameRoomMissing(room_receipts,__LINE__);
        if(!room_configuration_interval.cache) {
            const auto cache=CrossplayConfigurationNative::Cache(launch.channel.edition);
            if(!cache){CrossplayDiag::Wait(__LINE__);return now-room_configuration_started<=10000;}
            if(!room_admission.CaptureConfigurationRoutes(launch.room.capacity,room_local_routes))return CrossplayDiag::Mark(__LINE__);
            // A save played earlier in this process is not part of a fresh room. A host with a chosen save keeps it; a
            // guest gets the name again with the saved offer.
            if(!saved){
                CrossplayAIProfile::CacheLock lock(launch.channel.edition,cache);
                if(!lock.acquired){CrossplayDiag::Wait(__LINE__);return true;}
                if(!CrossplayNativeCodec::SessionConfigDetail::ForgetSave(cache+0x34))return CrossplayDiag::Mark(__LINE__);
            }
            room_configuration_interval={owner,session,reinterpret_cast<uintptr_t>(cache)};
        }
#ifdef S7_CROSSPLAY_ROOM_WORLD
        if(saved)return PumpRoomSaved(room);
#endif
        std::vector<unsigned char> readback;
        if(launch.host) {
            if(RestoreRoomHostReady())return true;
            if(room_offer.empty()) {
                if(!OpenVacatedSeats())return CrossplayDiag::Mark(__LINE__);
                if(!ReadRoomSnapshot(readback))return true;
                std::vector<unsigned char> roster;
                RoomAIChoices choices;
                uint32_t cpu=0;
                if(!CrossplaySessionConfig::RoomOffered(readback,room_local_routes,true,roster)
                    || !CrossplayRoomAI::Seats(roster,room_local_routes,cpu))return CrossplayDiag::Mark(__LINE__);
#ifndef S7_CROSSPLAY_ROOM_WORLD
                if(cpu && launch.channel.edition!=Crossplay::Edition::Gold)return CrossplayDiag::Mark(__LINE__);
#endif
                return !ReadRoomAIChoices(cpu,choices) || OfferRoomRoster(room,roster,choices);
            }
            Crossplay::RoomEvent event;
            while(ReceiveRoomFrame(event)) {
                constexpr unsigned char ready_magic[]={'S','7','R','E','A','D','Y',1};
                if(event.bytes.size()>=sizeof(ready_magic) && !memcmp(event.bytes.data(),ready_magic,sizeof(ready_magic))) {
                    if((!room_primed || !ReadyRoomSupported(room) || !QueueRoomReady(event))
                        && !BlameRoomGuest(event.source_slot,__LINE__))return false;
                    continue;
                }
                if(Magic(event.bytes,CrossplayRoomTeams::Applied))continue;  // Teams given up for this offer.
                if(!room.Has(event.source_slot) || event.source_slot==room.host_slot
                    || (room_receipts&(1u<<(event.source_slot-1)))
                    || !CrossplayRoomConfiguration::MatchesReceipt(room_offer,event.bytes)){
                    if(!BlameRoomGuest(event.source_slot,__LINE__))return false;
                    continue;
                }
                room_receipts|=1u<<(event.source_slot-1);
            }
            if(room_receipts!=room.Mask())return true;
            // Commit what every guest applied. A free seat the host changed meanwhile is offered next (OfferRoomSeats).
            std::vector<unsigned char> offered,verified,commit;
            if(!RoomOfferedRoster(offered))return CrossplayDiag::Mark(__LINE__);
            if(!ReadRoomHumans(offered,readback))return true;
            if(!CrossplayRoomConfiguration::Acknowledge(room_offer,room_local_routes,readback,verified)
                || !CrossplayRoomConfiguration::Commit(room_offer,verified,commit)
                || !channel.BroadcastRoom(commit))return CrossplayDiag::Mark(__LINE__);
            room_configuration_complete=room_primed=true;
            return true;
        }
        if(room_offer.empty()) {
            Crossplay::RoomEvent event;
            if(!ReceiveRoomFrame(event))return CrossplayDiag::Wait(__LINE__);
#ifdef S7_CROSSPLAY_ROOM_WORLD
            if(Magic(event.bytes,RoomSavedOffer))return ReceiveRoomSavedConfiguration(event);
#endif
            return ReceiveRoomOffer(event,room);
        }
        if(room_guest_receipt_sent){
            Crossplay::RoomEvent event;
            if(!ReceiveRoomFrame(event))return CrossplayDiag::Wait(__LINE__);
            if(event.source_slot!=room.host_slot || !CrossplayRoomConfiguration::MatchesCommit(room_offer,event.bytes)
                || !ReadRoomSnapshot(readback) || readback!=room_expected_guest)return CrossplayDiag::Mark(__LINE__);
            if(!RoomAIMatches(readback))return CrossplayDiag::Mark(__LINE__);
            CrossplaySessionConfig::Layout layout;
            const auto own=room_admission.MapSlot(room.local_slot);
            if(!own || !CrossplaySessionConfig::InspectRoom(readback,room_local_routes,layout))return CrossplayDiag::Mark(__LINE__);
            room_ready_host=room_local_routes.host;
            room_ready_shown=readback[layout.slots_at+(own-1)*CrossplaySessionConfig::SlotBytes];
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
        {
            bool pending=false;
            if(!PumpRoomSeats(room,readback,pending))return false; // it marked the line
            if(pending)return CrossplayDiag::Wait(__LINE__);
        }
        if(!RoomAIMatches(readback))return CrossplayDiag::Mark(__LINE__);
        using namespace CrossplayNativeCodec;
        if(room_ready_projection.session) {
            const auto status=ObserveHistoryRoomReady(launch.channel.edition,original,room_admission,
                room_local_routes,room_ready_projection);
            if(status==ReadyObservation::Invalid)return CrossplayDiag::Mark(__LINE__);
            if(status!=ReadyObservation::Applied || readback!=room_expected_guest)return CrossplayDiag::Wait(__LINE__);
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
        if(!ApplyRoomClosedSeats(readback))return CrossplayDiag::Mark(__LINE__);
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
        for(unsigned i=0;i<room->member_count;++i)if(room->Has(i+1) && launch.room.map_slots[i]>capacity)return CrossplayDiag::Mark(__LINE__);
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

    // The parts of a START belong to one attempt and cannot be reused or assigned: the next attempt gets new ones.
    template<class T> static void Renew(T& value) {
        value.~T();
        new(&value) T();
    }

    // Host: a seat a guest left is open for the next one. The original frees it with the leave event; should it still
    // look taken, open it the way the host's own lobby does.
    bool OpenVacatedSeats() {
        std::array<unsigned,CrossplaySessionConfig::Slots> states{};
        std::array<bool,CrossplaySessionConfig::Slots> invited{};
        if(!ReadRoomSeatStates(states,invited))return true;
        for(uint32_t slot=1;slot<=room_local_routes.capacity;++slot)
            if(room_local_routes.stations[slot-1]==UINT32_MAX && (states[slot-1]==3 || states[slot-1]==5))
                return OpenRoomSeat(slot,room_local_routes.host);
        return true;
    }

    // The host's START is not going to happen with this roster: back to the open lobby. The seats it closed open again.
    bool DropRoomStart() {
        if(room_held_start.empty())return true;
        room_held_start.clear();room_held_setup.clear();
        for(uint32_t slot=1;slot<=room_local_routes.capacity;++slot)
            if((room_start_open_seats&(1u<<slot)) && !CrossplayRoomClosedSeat::DeliverSlot(launch.channel.edition,
                room_local_routes.host,slot,true))return CrossplayDiag::Mark(__LINE__);
        room_start_open_seats=0;
        return RearmStartHold();
    }

    // A changed roster (docs/OPEN-ROOMS-PLAN.md): a guest joined or left the open room, or somebody asked to start
    // again. The admission brings the native lobby to the new roster; the room configuration, Ready, teams and the NEO
    // choice then start again, as after the first roster. Ready flags and CPU seats stay in the native lobby and travel
    // in the new offer. A held START and a setup root are given up; a world that began cannot change any more.
    bool ResetRoomForGrowth() {
#ifdef S7_CROSSPLAY_ROOM_WORLD
        // A saved room is offered only once every human seat of the save is taken (CaptureRoomSavedSource), so it
        // changes until then like any room.
        if(room_world_arming || room_world_queued || room_saved_started)return CrossplayDiag::Mark(__LINE__);
        if(launch.host?!room_held_start.empty():room_root_phase!=RoomRootPhase::Idle){
            const auto* now=channel.GetRoom();
            unsigned before=0;
            for(const auto station:room_local_routes.stations)before+=station!=UINT32_MAX?1u:0u;
            RoomNotice(now && now->Present()<before?"left":"again");
        }
        room_root_phase=RoomRootPhase::Idle;Renew(room_root_receiver);room_root_digest={};
        room_root_receipts=0;room_root_started=0;room_history_save_roster=false;
        for(auto& barrier:room_start_barriers)Renew(barrier);
        for(auto& agreement:room_neo_agreements)Renew(agreement);
        Renew(room_world_events);
        room_start_started=0;room_neo_selected=room_neo_offer_received=false;
        room_saved_selection_wait=0;room_saved_waiting_humans=false;
        room_lobby_neo_context_bound=false;room_lobby_neo_context={};room_lobby_neo_choice={};
#endif
        if(!DropRoomStart())return CrossplayDiag::Mark(__LINE__);
        room_held_setup.clear();
        room_ready_wish_sent=false;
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
        // The host's lobby script asks for the teams only once.
        ResetRoomTeams();room_teams_reopened=launch.host;
        ResetRoomOptions();
        room_ai_context={};
        // The host reads its CPU seats again with the new offer; a guest adopts them again from it.
        room_ai_seats=room_ai_applied=0;room_ai={};
        room_seat_records=0;room_seat_changing=0;room_seat_event=0;room_seat_values={};room_seat_opened=room_seat_wait=0;
        room_row_waiting=0;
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
                || !room_admission.Begin(channel,snapshot->local_slot,launch.room.map_slots,event+0x44,extra,
                    [this](uint32_t taken,const std::string& name){return ChooseRoomSeat(taken,name);},
                    [this](unsigned char slot,uint32_t host){return PrepareRoomSeat(slot,host);}))return CrossplayDiag::Mark(__LINE__);
            if(!original.Reset())return CrossplayDiag::Mark(__LINE__);
            phase=Phase::Admitting;
        }
        if(!room_admission.Poll())return CrossplayDiag::Mark(__LINE__);
        if(room_admission.GetState()!=CrossplayNative::AdmissionState::RosterBound){
            // The admission leaves RosterBound only for another roster.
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
        if(room_lost_step)return false;
        // The host waits until a guest it gave up is out of the roster.
        for(unsigned char slot=1;launch.host && slot<=snapshot->member_count;++slot)
            if(snapshot->Has(slot) && room_admission.Expelled(slot))return true;
        if(!PumpRoomOptions(*snapshot) || !PumpRoomReadyWish(*snapshot))return false;
        if(room_configuration_complete)return PumpRoomReady(*snapshot);
        return PumpRoomConfiguration(*snapshot);
    }
