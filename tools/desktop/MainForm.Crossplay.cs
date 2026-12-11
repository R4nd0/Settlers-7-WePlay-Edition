using System.Text.Json;

namespace S7Desktop;

/// <summary>Crossplay lobby (docs/PUBLIC-CROSSPLAY-LOBBY.md): every edition, any mix, any host.
/// The host chooses the map and lists the lobby in the public directory; everyone waits in
/// the launcher's waiting room until the host starts. After the match the waiting room
/// stays open for the next start (for example to reload a save).</summary>
internal sealed partial class MainForm
{
    private bool crossplayAvailable;
    private readonly ComboBox crossplayMap=Combo();
    private readonly ComboBox crossplayHumans=Combo();
    private Control crossplayHumansField=null!;
    private bool lobbyOpenSeats;
    private readonly Label crossplayNotice=new() {AutoSize=true,MaximumSize=new Size(850,0)};
    private readonly Label lobbyRoster=new() {AutoSize=true,MaximumSize=new Size(850,0)};
    private Control crossplayMapField=null!;
    private TableLayoutPanel lobbyPanel=null!;
    private Button lobbyStart=null!;
    private bool lobbyStartable;
    private string lobbyState="";
    private Func<string,Task>? testLobbyCommand;
    // Same list as crossplay_lobby.ROOM_MAPS; the backend refuses any other path.
    internal static readonly (string Path,string Name)[] RoomMaps=[
        (@"Maps\Skirmish\s04_m06_Monhaim_Valley","Monhaim Valley"),
        (@"Maps\Skirmish\s02_m06_Grassland_Mesa","Grassland Mesa"),
        (@"Maps\Skirmish\s02_m05_Twin_Peaks","Twin Peaks"),
        (@"Maps\Skirmish\s00_m03_Glacier_Vale","Glacier Vale"),
        (@"Maps\Skirmish\s05_m02_Tower_Island","Tower Island")];

    private void BuildCrossplayControls(Action<Control> add)
    {
        crossplayMap.Items.AddRange(RoomMaps.Select(x=>(object)x.Name).ToArray());crossplayMap.SelectedIndex=0;
        crossplayMapField=Field("crossplayMap",crossplayMap);add(crossplayMapField);
        // Open seats: the host fixes how many humans play (2 to 4); players take free seats as they join.
        crossplayHumans.Items.AddRange(new object[]{"2","3","4"});crossplayHumans.SelectedIndex=0;
        crossplayHumansField=Field("crossplayHumans",crossplayHumans);add(crossplayHumansField);
        Bind(crossplayNotice,"crossplayScope");add(crossplayNotice);
        crossplayMap.SelectedIndexChanged+=(_,_)=>UpdateInternetControls();
        ApplyCrossplayLanguage();
    }

    private void BuildLobbyControls(Action<Control> add)
    {
        lobbyPanel=new TableLayoutPanel {AutoSize=true,Dock=DockStyle.Top,ColumnCount=1,Visible=false};
        lobbyPanel.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));
        accessibleFields[lobbyPanel]="lobbyWaitingRoom";
        var heading=Label("lobbyWaitingRoom");heading.Font=new Font(Font.FontFamily,12,FontStyle.Bold);
        Add(lobbyPanel,heading);Add(lobbyPanel,lobbyRoster);
        lobbyStart=Button("lobbyStart",()=>LobbyCommand("start"),exclusive:false);
        Add(lobbyPanel,Buttons(lobbyStart));
        add(lobbyPanel);
    }

    private void ApplyCrossplayLanguage()
    {
        if(lobbyRoster.Tag is JsonElement roster)ShowLobbyRoster(roster);
    }

    private int SelectedHumans=>Math.Clamp(crossplayHumans.SelectedIndex,0,2)+2;
    private string SelectedRoomMap=>RoomMaps[Math.Clamp(crossplayMap.SelectedIndex,0,RoomMaps.Length-1)].Path;

    private async Task LobbyCommand(string command)
    {
        if(!internetOperation||!internetCreating)return;
        if(testing&&testLobbyCommand!=null){await testLobbyCommand(command);return;}
        Backend.LobbyCommand(command);
        if(command=="start"){lobbyStartable=false;status.Text=Lang.T("lobbyStarting");UpdateInternetControls();}
    }

    /// <summary>Directory row of a crossplay lobby: join its waiting room on the public lobby tab.</summary>
    private async Task JoinCrossplayLobby(string id)
    {
        if(!crossplayAvailable)throw new BackendError("crossplay_unavailable","");
        if(!await ResolveGraphicsDraft())return;
        string name=ValidName(directoryPlayer.Text);
        if(name.Any(c=>c<32||c>126))throw new BackendError("crossplay_name_invalid","");
        if(!ConfirmInternetConnection(publicLobby:true))return;
        using var channel=testing&&testInternetChannelFactory!=null?testInternetChannelFactory():new InternetChannel();
        BeginInternetOperation(false,false,false);
        Task privateTask=channel.Run(null,_=>{});
        try
        {
            await RunUiBackend("lobby-join",new {player_name=name,channel=channel.Name,game_id=id,internet_consent=1});
            channel.Dispose();await privateTask;
            SetGameRunning(false);RestoreWindow();LoadSnapshot(await RunUiBackend("snapshot",new {}));status.Text=Lang.T("ready");
        }
        finally
        {
            channel.Dispose();
            try{await privateTask;}catch(Exception){/* No private bytes enter exception details. */}
            EndInternetOperation();
        }
    }

    private void ResetLobby()
    {
        lobbyRoster.Tag=null;lobbyRoster.Text="";lobbyStartable=false;lobbyState="";
    }

    private static string EditionName(int edition)=>Lang.T(edition switch {1=>"crossplayGold",2=>"crossplayUbisoft",_=>"crossplaySteam"});

    private void ShowLobbyRoster(JsonElement roster)
    {
        lobbyRoster.Tag=roster.Clone();
        lobbyState=roster.GetProperty("state").GetString()??"";
        lobbyStartable=roster.GetProperty("startable").GetBoolean()&&lobbyState=="open";
        lobbyOpenSeats=roster.TryGetProperty("seats",out var seatCount)&&seatCount.ValueKind==JsonValueKind.Number;
        var lines=new List<string>();
        foreach(var member in roster.GetProperty("members").EnumerateArray())
        {
            int slot=member.GetProperty("slot").GetInt32();
            lines.Add(slot+". "+member.GetProperty("name").GetString()+" – "+EditionName(member.GetProperty("edition").GetInt32())
                +(slot==roster.GetProperty("host_slot").GetInt32()?" ("+Lang.T("lobbyHost")+")":""));
        }
        string map=roster.GetProperty("map").GetString()??"";
        string mapName=RoomMaps.FirstOrDefault(x=>x.Path==map).Name??map;
        lines.Add(Lang.T("crossplayMap")+": "+mapName);
        if(lobbyOpenSeats)lines.Add(lobbyState=="open"
            ?string.Format(Lang.T("lobbyOpenSeats"),roster.GetProperty("members").GetArrayLength(),seatCount.GetInt32())
            :Lang.T("lobbyRunning"));
        else lines.Add(Lang.T(lobbyState=="open"?(lobbyStartable?"lobbyReady":"lobbyNeedsMix"):"lobbyRunning"));
        lobbyRoster.Text=string.Join(Environment.NewLine,lines);
    }

    private void ReceiveLobby(JsonElement value)
    {
        if(!internetOperation)return;
        string? kind=value.TryGetProperty("t",out var t)?t.GetString():null;
        if(kind=="roster")ShowLobbyRoster(value);
        else if(kind is "failed" or "start_failed" or "abort" or "kicked" or "closed" or "refused" or "lost" or "kick_failed")
            status.Text=Lang.T(kind=="failed"&&value.TryGetProperty("code",out var code)&&code.ValueKind==JsonValueKind.String
                &&code.GetString()=="crossplay_member_left"?"lobbyEvent_left":"lobbyEvent_"+kind);
        UpdateInternetControls();
    }

    private void UpdateCrossplayControls()
    {
        if(crossplayMapField==null)return;
        crossplayMapField.Visible=crossplayNotice.Visible=crossplayHumansField.Visible=!internetOperation;
        crossplayMap.Enabled=crossplayHumans.Enabled=!busy;
        if(lobbyPanel!=null)
        {
            lobbyPanel.Visible=internetOperation;
            lobbyStart.Visible=internetCreating&&!lobbyOpenSeats;
            lobbyStart.Enabled=internetCreating&&lobbyStartable&&!gameRunning&&!cancelRequested;
            if(lobbyRoster.Tag==null)lobbyRoster.Text=Lang.T(internetStage=="connecting"?"lobbyConnecting":"lobbyWaiting");
        }
    }
}
