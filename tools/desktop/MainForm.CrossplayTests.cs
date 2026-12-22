using System.Text.Json;
using System.Text.Json.Nodes;

namespace S7Desktop;

internal sealed partial class MainForm
{
    /// <summary>One start for every edition: lobbies are created and joined in the game. The launcher shows a
    /// display-only list of open games and a status line for the silent restart path.</summary>
    private void TestCrossplayEdition(JsonElement history,string folder,string language)
    {
        var gold=JsonNode.Parse(history.GetRawText())!.AsObject();
        gold["single_player_only"]=true;gold["edition"]="gold";gold["crossplay_available"]=true;
        gold["internet_available"]=false;gold["directory_available"]=true;gold["public_directory_available"]=true;gold["directory_connected"]=true;
        using(var value=JsonDocument.Parse(gold.ToJsonString()))LoadSnapshot(value.RootElement,acceptGraphics:true);
        SetBusy(false);ShowMain();tabs.SelectedTab=homePage;Application.DoEvents();
        if(tabs.TabPages.Count!=3||!startButton.Visible||lanStartButton.Visible||!directoryGames.Visible||directoryRefresh==null)
            throw new Exception("Gold must show the start button and the open-games list");
        CaptureMixed("gold-mixed-main");

        var guest=JsonNode.Parse(history.GetRawText())!.AsObject();guest["crossplay_available"]=true;
        guest["directory_available"]=true;guest["public_directory_available"]=true;guest["directory_connected"]=true;
        using(var value=JsonDocument.Parse(guest.ToJsonString()))LoadSnapshot(value.RootElement,acceptGraphics:true);
        SetBusy(false);ShowMain();tabs.SelectedTab=homePage;Application.DoEvents();
        if(tabs.TabPages.Count!=3||!playerField.Visible||!startButton.Enabled||!lanStartButton.Visible||!lanStartButton.Enabled)
            throw new Exception("History must offer the name field, the start button and the LAN start");
        // The list shows every game but offers no way to join; a game from an older release shows as another version.
        using(var rows=JsonDocument.Parse("""
            {"connected":true,"games":[
            {"id":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa","title":"Old History game","state":"open","players":1,"capacity":4,"free_slots":3,"version":"rc4.17","compatible":false,"crossplay":false},
            {"id":"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb","title":"Lobby","state":"open","players":1,"capacity":4,"free_slots":3,"version":"rc4.18","compatible":true,"crossplay":true}]}
            """))
            ShowDirectory(rows.RootElement);
        Application.DoEvents();
        if(directoryGames.Items.Count!=2||directoryGames.Items[0].SubItems[1].Text!=Lang.T("directoryIncompatible")
                ||directoryGames.Items[1].SubItems[1].Text!=Lang.T("directoryOpen"))
            throw new Exception("The open-games list did not label old and current games");
        if(directoryGames.Columns[4].Width!=0)throw new Exception("The type column appeared although the lobby backend does not deliver it");
        // The type column (LAN / public) shows up as soon as the backend delivers it.
        using(var typed=JsonDocument.Parse("""{"connected":true,"games":[{"id":"cccccccccccccccccccccccccccccccc","title":"Home game","state":"open","players":1,"capacity":4,"free_slots":3,"version":"rc4.18","compatible":true,"crossplay":true,"kind":"lan"}]}"""))
            ShowDirectory(typed.RootElement);
        if(directoryGames.Columns[4].Width==0||directoryGames.Items[0].SubItems[4].Text!=Lang.T("directoryKindLan"))
            throw new Exception("The LAN/public type column was not shown");
        CaptureMixed("history-mixed-directory");

        // Silent restart path: no page, no waiting room; a status line and a cancel button while it runs.
        BeginInternetOperation(false,false,false);
        using(var roster=JsonDocument.Parse("""{"kind":"lobby","t":"roster","state":"open","host_slot":1,"map":"Maps\\Skirmish\\s04_m06_Monhaim_Valley","capacity":4,"startable":false,"seats":3,"members":[{"slot":1,"edition":2,"name":"Host"}]}"""))
            Receive(roster.RootElement);
        Application.DoEvents();
        if(tabs.SelectedTab!=homePage||!startCancel.Visible||!status.Text.Contains("Monhaim Valley")
                ||!status.Text.Contains(string.Format(Lang.T("lobbyOpenSeats"),1,3)))
            throw new Exception("The silent join did not show its lobby in the status line");
        EndInternetOperation();SetBusy(false);
        if(startCancel.Visible||lobbySummary.Length!=0)throw new Exception("Leaving kept the silent-join state");

        // Creating a lobby asks no seat count: the consent question is the same for joining and creating. It is short;
        // the long text opens on demand, and Allow needs no further tick.
        var (dialog,consentDetails,consentBody,connect)=BuildInternetConsent(true);
        using(dialog)
        {
            if(Descendants(dialog).OfType<ComboBox>().Any())throw new Exception("The consent dialog must not ask for a number of humans");
            if(Descendants(dialog).OfType<CheckBox>().Any()||!connect.Enabled)throw new Exception("The consent question must be answered with one button");
            dialog.StartPosition=FormStartPosition.Manual;dialog.Location=new Point(-30000,-30000);
            dialog.Show();Application.DoEvents();
            if(consentBody.Visible)throw new Exception("The consent details were shown without being asked for");
            consentDetails.Visible=false;consentBody.Visible=true;Application.DoEvents();
            if(!Descendants(consentBody).OfType<Label>().Any(label=>label.Text.Contains(Lang.T("internetConsentDetails"))))
                throw new Exception("The consent details are missing");
            dialog.Close();
        }

        LoadSnapshot(history,acceptGraphics:true);
        SetBusy(false);tabs.SelectedTab=homePage;Application.DoEvents();

        void CaptureMixed(string name)
        {
            using var image=new Bitmap(Width,Height);DrawToBitmap(image,new Rectangle(0,0,Width,Height));
            image.Save(Path.Combine(folder,language+"-"+name+".png"));
        }
    }
}
