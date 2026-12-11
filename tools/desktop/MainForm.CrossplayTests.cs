using System.Text.Json;
using System.Text.Json.Nodes;

namespace S7Desktop;

internal sealed partial class MainForm
{
    /// <summary>Internet play is the public crossplay lobby for every edition: no private tab,
    /// no History-only games, any edition hosts and any mix joins.</summary>
    private void TestCrossplayEdition(JsonElement history,string folder,string language)
    {
        var gold=JsonNode.Parse(history.GetRawText())!.AsObject();
        gold["single_player_only"]=true;gold["edition"]="gold";gold["crossplay_available"]=true;
        gold["internet_available"]=false;gold["directory_available"]=false;
        using(var value=JsonDocument.Parse(gold.ToJsonString()))LoadSnapshot(value.RootElement,acceptGraphics:true);
        SetBusy(false);ShowMain();Application.DoEvents();
        if(tabs.TabPages.Count!=4||tabs.TabPages.Contains(lanPage)||tabs.TabPages.Contains(directoryPage)||playModes.Count(x=>x.Card.Visible)!=1)
            throw new Exception("Gold without a directory must expose solo only");
        gold["directory_available"]=true;gold["public_directory_available"]=true;gold["directory_connected"]=true;
        using(var value=JsonDocument.Parse(gold.ToJsonString()))LoadSnapshot(value.RootElement,acceptGraphics:true);
        SetBusy(false);ShowMain();tabs.SelectedTab=homePage;Application.DoEvents();
        if(!tabs.TabPages.Contains(directoryPage)||tabs.TabPages.Contains(lanPage)||playModes.Count(x=>x.Card.Visible)!=2
                ||!playModes.Single(x=>x.Card.Mode==PlayMode.PublicInternet).Card.Visible)
            throw new Exception("Gold must play online through the public crossplay lobby: "+string.Join(",",tabs.TabPages.Cast<TabPage>().Select(x=>x.Text)));
        CaptureMixed("gold-mixed-main");
        tabs.SelectedTab=directoryPage;UpdateInternetControls();Application.DoEvents();
        if(!crossplayMapField.Visible||!directoryHost.Enabled||lobbyPanel.Visible||discordPublish.Visible)
            throw new Exception("Gold must host a public crossplay lobby with a map choice");
        crossplayMap.SelectedIndex=1;ApplyLanguage();Application.DoEvents();
        if(crossplayMap.SelectedIndex!=1||SelectedRoomMap!=RoomMaps[1].Path||renderer.Items.Count!=4)
            throw new Exception("Language change altered the map choice or Gold renderer");
        CaptureMixed("gold-mixed-host");

        var guest=JsonNode.Parse(history.GetRawText())!.AsObject();guest["crossplay_available"]=true;
        guest["directory_available"]=true;guest["public_directory_available"]=true;guest["directory_connected"]=true;
        using(var value=JsonDocument.Parse(guest.ToJsonString()))LoadSnapshot(value.RootElement,acceptGraphics:true);
        SetBusy(false);ShowMain();tabs.SelectedTab=homePage;Application.DoEvents();
        if(!tabs.TabPages.Contains(lanPage)||!tabs.TabPages.Contains(directoryPage)||playModes.Count(x=>x.Card.Visible)!=3)
            throw new Exception("History must offer solo, LAN and the public crossplay lobby");
        tabs.SelectedTab=directoryPage;UpdateInternetControls();Application.DoEvents();
        if(!crossplayMapField.Visible||!directoryHost.Enabled)throw new Exception("History must host a public crossplay lobby");
        // Only crossplay lobbies are joinable; a game from an older release shows as another version.
        using(var rows=JsonDocument.Parse("""
            {"connected":true,"games":[
            {"id":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa","title":"Old History game","state":"open","players":1,"capacity":4,"free_slots":3,"version":"rc4.17","compatible":false,"crossplay":false},
            {"id":"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb","title":"Lobby","state":"open","players":1,"capacity":4,"free_slots":3,"version":"rc4.18","compatible":true,"crossplay":true}]}
            """))
            ShowDirectory(rows.RootElement,"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
        Application.DoEvents();
        if(directoryJoin.Enabled||directoryGames.Items[0].SubItems[1].Text!=Lang.T("directoryIncompatible"))
            throw new Exception("A non-crossplay game was offered for joining");
        directoryGames.Items[0].Selected=false;directoryGames.Items[1].Selected=true;Application.DoEvents();
        if(!directoryJoin.Enabled)throw new Exception("A crossplay lobby was not joinable");
        CaptureMixed("history-mixed-directory");

        BeginInternetOperation(true,true,false);
        using(var roster=JsonDocument.Parse("""{"kind":"lobby","t":"roster","state":"open","host_slot":1,"map":"Maps\\Skirmish\\s04_m06_Monhaim_Valley","capacity":4,"startable":true,"members":[{"slot":1,"edition":2,"name":"Host"},{"slot":2,"edition":3,"name":"Steam"}]}"""))
            Receive(roster.RootElement);
        Application.DoEvents();
        if(tabs.SelectedTab!=directoryPage||!lobbyPanel.Visible||!lobbyStart.Visible||!lobbyStart.Enabled
                ||!lobbyRoster.Text.Contains("Monhaim Valley")||crossplayMapField.Visible||directoryHost.Visible)
            throw new Exception("The waiting room did not show the History-only roster and Start on the public lobby tab");
        string? sent=null;testLobbyCommand=command=>{sent=command;return Task.CompletedTask;};
        lobbyStart.PerformClick();Application.DoEvents();
        if(sent!="start")throw new Exception("Start did not reach the lobby");
        CaptureMixed("history-mixed-waiting-room");
        // Open seats: the lobby has a fixed number of seats, Start is not offered, the match starts in the game.
        using(var open=JsonDocument.Parse("""{"kind":"lobby","t":"roster","state":"open","host_slot":1,"map":"Maps\\Skirmish\\s04_m06_Monhaim_Valley","capacity":4,"startable":false,"seats":3,"members":[{"slot":1,"edition":2,"name":"Host"}]}"""))
            Receive(open.RootElement);
        Application.DoEvents();
        if(lobbyStart.Visible||!lobbyRoster.Text.Contains(string.Format(Lang.T("lobbyOpenSeats"),1,3))||SelectedHumans!=2)
            throw new Exception("An open-seat lobby must show its free seats and no Start button");
        crossplayHumans.SelectedIndex=2;if(SelectedHumans!=4)throw new Exception("The number of human seats was not read");crossplayHumans.SelectedIndex=0;
        testLobbyCommand=null;EndInternetOperation();SetBusy(false);
        if(lobbyRoster.Tag!=null||lobbyPanel.Visible)throw new Exception("Leaving kept the waiting room");

        gold["crossplay_available"]=false;
        using(var value=JsonDocument.Parse(gold.ToJsonString()))LoadSnapshot(value.RootElement,acceptGraphics:true);
        SetBusy(false);ShowMain();tabs.SelectedTab=homePage;Application.DoEvents();
        if(tabs.TabPages.Contains(directoryPage)||playModes.Count(x=>x.Card.Visible)!=1)
            throw new Exception("Removing crossplay capability did not hide Gold network routes");
        LoadSnapshot(history,acceptGraphics:true);crossplayMap.SelectedIndex=0;
        SetBusy(false);tabs.SelectedTab=homePage;Application.DoEvents();

        void CaptureMixed(string name)
        {
            using var image=new Bitmap(Width,Height);DrawToBitmap(image,new Rectangle(0,0,Width,Height));
            image.Save(Path.Combine(folder,language+"-"+name+".png"));
        }
    }
}
