using System.Text.Json;
using System.Text.Json.Nodes;

namespace S7Desktop;

internal sealed partial class MainForm
{
    private void TestCrossplayEdition(JsonElement history,string folder,string language)
    {
        var gold=JsonNode.Parse(history.GetRawText())!.AsObject();
        gold["single_player_only"]=true;gold["edition"]="gold";gold["crossplay_available"]=true;
        gold["internet_available"]=false;gold["directory_available"]=false;
        using(var value=JsonDocument.Parse(gold.ToJsonString()))LoadSnapshot(value.RootElement,acceptGraphics:true);
        SetBusy(false);ShowMain();Application.DoEvents();
        if(tabs.TabPages.Count!=5||tabs.TabPages.Contains(lanPage)||tabs.TabPages.Contains(directoryPage)
                ||!tabs.TabPages.Contains(internetPage)||playModes.Count(x=>x.Card.Visible)!=2)
            throw new Exception("Qualified Gold without a directory must expose solo and crossplay only");
        CaptureMixed("gold-mixed-main");
        tabs.SelectedTab=internetPage;internetHostChoice.Checked=true;UpdateInternetControls();Application.DoEvents();
        if(!MixedInternet||!internetHostChoice.Visible||!internetGuestChoice.Visible||crossplayKindField.Visible
                ||!crossplayMapField.Visible||!internetCreate.Enabled||crossplayPublic.Visible)
            throw new Exception("Gold must host a crossplay lobby with a map choice");
        crossplayMap.SelectedIndex=1;Application.DoEvents();
        if(SelectedRoomMap!=RoomMaps[1].Path||internetJoinButton.Visible||!internetJoin.UseSystemPasswordChar)
            throw new Exception("Crossplay host map choice or private invitation guard failed");
        ApplyLanguage();Application.DoEvents();
        if(crossplayMap.SelectedIndex!=1||!MixedInternet||renderer.Items.Count!=4)
            throw new Exception("Language change altered the map choice or Gold renderer");
        CaptureMixed("gold-mixed-host");
        internetGuestChoice.Checked=true;Application.DoEvents();
        internetJoin.Text="weplayx2.synthetic-fixture";
        if(!internetJoinButton.Enabled||crossplayMapField.Visible)throw new Exception("Gold must join a crossplay lobby");
        internetJoin.Text="weplay1.synthetic-fixture";
        if(internetJoinButton.Enabled)throw new Exception("Gold accepted a History-only invitation");
        internetJoin.Clear();
        gold["directory_available"]=true;gold["public_directory_available"]=true;gold["directory_connected"]=true;
        using(var value=JsonDocument.Parse(gold.ToJsonString()))LoadSnapshot(value.RootElement,acceptGraphics:true);
        SetBusy(false);ShowMain();tabs.SelectedTab=homePage;Application.DoEvents();
        if(!tabs.TabPages.Contains(directoryPage)||tabs.TabPages.Contains(lanPage)||playModes.Count(x=>x.Card.Visible)!=3)
            throw new Exception("Gold with a directory must expose the public lobby for crossplay: "+string.Join(",",tabs.TabPages.Cast<TabPage>().Select(x=>x.Text))+" cards="+playModes.Count(x=>x.Card.Visible)+" dir="+directoryAvailable);
        tabs.SelectedTab=internetPage;internetHostChoice.Checked=true;UpdateInternetControls();Application.DoEvents();
        if(!crossplayPublic.Visible)throw new Exception("Gold could not list its crossplay lobby publicly");
        var guest=JsonNode.Parse(history.GetRawText())!.AsObject();guest["crossplay_available"]=true;
        using(var value=JsonDocument.Parse(guest.ToJsonString()))LoadSnapshot(value.RootElement,acceptGraphics:true);
        SetBusy(false);tabs.SelectedTab=internetPage;internetSessionKind.SelectedIndex=1;internetHostChoice.Checked=true;
        UpdateInternetControls();Application.DoEvents();
        if(!internetHostChoice.Visible||!internetGuestChoice.Visible||!crossplayMapField.Visible||!crossplayKindField.Visible)
            throw new Exception("History must host or join a crossplay lobby");
        internetGuestChoice.Checked=true;Application.DoEvents();
        internetJoin.Text="weplayx2.synthetic-fixture";
        if(!internetJoinButton.Enabled||!MixedInternet)throw new Exception("Crossplay invitation did not enable History join");
        string shared=Community.InvitationMessage(internetJoin.Text,language);
        if(Community.InvitationCode(shared)!=internetJoin.Text||shared.Contains("weplay1.")
                ||shared.Contains("→ select the creator's match"))
            throw new Exception("Crossplay private share route is not lobby-specific");
        CaptureMixed("history-mixed-guest");
        BeginInternetOperation(true,false,false);
        using(var roster=JsonDocument.Parse("""{"kind":"lobby","t":"roster","state":"open","host_slot":1,"map":"Maps\\Skirmish\\s04_m06_Monhaim_Valley","capacity":4,"startable":true,"members":[{"slot":1,"edition":2,"name":"Host"},{"slot":2,"edition":1,"name":"Gold"}]}"""))
            Receive(roster.RootElement);
        Application.DoEvents();
        if(!lobbyPanel.Visible||!lobbyStart.Visible||!lobbyStart.Enabled||!lobbyRoster.Text.Contains("Monhaim Valley"))
            throw new Exception("The waiting room did not show the roster and Start");
        string? sent=null;testLobbyCommand=command=>{sent=command;return Task.CompletedTask;};
        lobbyStart.PerformClick();Application.DoEvents();
        if(sent!="start")throw new Exception("Start did not reach the lobby");
        CaptureMixed("history-mixed-waiting-room");
        testLobbyCommand=null;EndInternetOperation();SetBusy(false);
        if(lobbyRoster.Tag!=null||lobbyPanel.Visible)throw new Exception("Leaving kept the waiting room");
        internetJoin.Clear();gold["crossplay_available"]=false;
        using(var value=JsonDocument.Parse(gold.ToJsonString()))LoadSnapshot(value.RootElement,acceptGraphics:true);
        SetBusy(false);ShowMain();tabs.SelectedTab=homePage;Application.DoEvents();
        if(tabs.TabPages.Contains(internetPage)||tabs.TabPages.Contains(directoryPage)||playModes.Count(x=>x.Card.Visible)!=1)
            throw new Exception("Removing mixed package capability did not hide Gold network routes");
        LoadSnapshot(history,acceptGraphics:true);internetHostChoice.Checked=true;crossplayMap.SelectedIndex=0;
        SetBusy(false);tabs.SelectedTab=homePage;Application.DoEvents();

        void CaptureMixed(string name)
        {
            using var image=new Bitmap(Width,Height);DrawToBitmap(image,new Rectangle(0,0,Width,Height));
            image.Save(Path.Combine(folder,language+"-"+name+".png"));
        }
    }
}
