using System.Text.Json;

namespace S7Desktop;

/// <summary>Crossplay lobby (docs/PUBLIC-CROSSPLAY-LOBBY.md): every edition, any mix, any host.
/// Lobbies are created and joined inside the game (the in-game WePlay list). The launcher only
/// asks for the player's consent and shows a status line. The older restart path (the game
/// closes and the launcher joins the lobby chosen in its list) runs silently, without a page.</summary>
internal sealed partial class MainForm
{
    private bool crossplayAvailable;
    private bool lobbyOpenSeats;
    // Number of human seats of a lobby the player creates in the game (asked in the consent dialog).
    private int selectedHumans=2;
    private bool lobbyStartable;
    private string lobbyState="";
    private string lobbySummary="";
    // Same list as crossplay_lobby.ROOM_MAPS; the backend refuses any other path.
    internal static readonly (string Path,string Name)[] RoomMaps=[
        (@"Maps\Skirmish\s04_m06_Monhaim_Valley","Monhaim Valley"),
        (@"Maps\Skirmish\s02_m06_Grassland_Mesa","Grassland Mesa"),
        (@"Maps\Skirmish\s02_m05_Twin_Peaks","Twin Peaks"),
        (@"Maps\Skirmish\s00_m03_Glacier_Vale","Glacier Vale"),
        (@"Maps\Skirmish\s05_m02_Tower_Island","Tower Island")];

    private int SelectedHumans=>Math.Clamp(selectedHumans,2,4);

    /// <summary>Restart path: join the crossplay lobby chosen in the in-game list, silently, with a status line.</summary>
    private async Task JoinCrossplayLobby(string id)
    {
        if(!crossplayAvailable)throw new BackendError("crossplay_unavailable","");
        if(!await ResolveGraphicsDraft())return;
        string name=ValidName(player.Text);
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
        lobbySummary="";lobbyStartable=false;lobbyState="";lobbyOpenSeats=false;
    }

    private static string EditionName(int edition)=>Lang.T(edition switch {1=>"crossplayGold",2=>"crossplayUbisoft",_=>"crossplaySteam"});

    /// <summary>One status line for the lobby a restart-path join is waiting in.</summary>
    private void ShowLobbyRoster(JsonElement roster)
    {
        lobbyState=roster.GetProperty("state").GetString()??"";
        lobbyStartable=roster.GetProperty("startable").GetBoolean()&&lobbyState=="open";
        lobbyOpenSeats=roster.TryGetProperty("seats",out var seatCount)&&seatCount.ValueKind==JsonValueKind.Number;
        string map=roster.GetProperty("map").GetString()??"";
        string mapName=RoomMaps.FirstOrDefault(x=>x.Path==map).Name??map;
        int members=roster.GetProperty("members").GetArrayLength();
        string state=lobbyOpenSeats
            ?(lobbyState=="open"?string.Format(Lang.T("lobbyOpenSeats"),members,seatCount.GetInt32()):Lang.T("lobbyRunning"))
            :Lang.T(lobbyState=="open"?(lobbyStartable?"lobbyReady":"lobbyNeedsMix"):"lobbyRunning");
        lobbySummary=mapName+" – "+state;
    }

    private void ReceiveLobby(JsonElement value)
    {
        if(!internetOperation)return;
        string? kind=value.TryGetProperty("t",out var t)?t.GetString():null;
        if(kind=="roster"){ShowLobbyRoster(value);status.Text=lobbySummary;}
        else if(kind is "failed" or "start_failed" or "abort" or "kicked" or "closed" or "refused" or "lost" or "kick_failed")
            status.Text=Lang.T(kind=="failed"&&value.TryGetProperty("code",out var code)&&code.ValueKind==JsonValueKind.String
                &&code.GetString()=="crossplay_member_left"?"lobbyEvent_left":"lobbyEvent_"+kind);
        UpdateInternetControls();
    }
}
