using System.Text;
using System.Text.Json;

namespace S7Desktop;

/// <summary>The player's WePlay Online choices of this installation (docs/CROSSPLAY-USABILITY-PLAN.md, "Stage 2 design").
/// The EasyTier permission is asked once, in the launcher, before S7 starts, and remembered with the version of its
/// text. The backend reads the record at every in-game click; no dialog ever opens on top of the running game.</summary>
internal sealed partial class MainForm
{
    /// <summary>Version of the consent text. A changed text raises it (and CONSENT_VERSION in online_session.py),
    /// so the launcher asks again.</summary>
    internal const int InternetConsentVersion = 1;
    private const string OnlineSettingsFile="weplay-online-v1.json";
    private const string OnlineSettingsFormat="weplay-online-settings-v1";
    internal sealed record OnlineSettings(int Consent,int Asked,string Title);

    private OnlineSettings onlineSettings=new(0,0,"");
    private string? testOnlineSettingsRoot;
    private Func<bool,bool>? testInternetConsent;
    private readonly CheckBox onlineConsent=new() { AutoSize=true,MaximumSize=new Size(820,0),Margin=new Padding(0,10,0,6) };
    private readonly TextBox lobbyTitle=new() { Dock=DockStyle.Fill,MaxLength=48 };
    private readonly List<Control> onlineOnly=[];
    private bool loadingOnlineSettings;
    private bool InternetConsentGiven=>onlineSettings.Consent==InternetConsentVersion;
    private string? OnlineSettingsRoot=>testing?testOnlineSettingsRoot:Program.AppRoot;

    internal static OnlineSettings ReadOnlineSettings(string root)
    {
        try
        {
            string path=Path.Combine(root,"State",OnlineSettingsFile);
            if(!File.Exists(path)||new FileInfo(path).Length>4096)return new(0,0,"");
            using var value=JsonDocument.Parse(File.ReadAllText(path));
            var record=value.RootElement;
            if(record.ValueKind!=JsonValueKind.Object||!record.TryGetProperty("format",out var format)||format.GetString()!=OnlineSettingsFormat)return new(0,0,"");
            int Number(string name)=>record.TryGetProperty(name,out var item)&&item.ValueKind==JsonValueKind.Number&&item.TryGetInt32(out int number)&&number>=0?number:0;
            string title=record.TryGetProperty("lobby_title",out var text)&&text.ValueKind==JsonValueKind.String?text.GetString()??"":"";
            return new(Number("easytier_consent"),Number("consent_asked"),title.Length<=48?title:"");
        }
        catch(Exception error) when(error is IOException or JsonException or UnauthorizedAccessException or InvalidOperationException){return new(0,0,"");}
    }

    internal static void WriteOnlineSettings(string root,OnlineSettings value)
    {
        for(DirectoryInfo? directory=new DirectoryInfo(root);directory!=null;directory=directory.Parent)
            if(directory.Exists&&(directory.Attributes&FileAttributes.ReparsePoint)!=0)throw new IOException("Invalid application folder");
        string folder=Path.Combine(root,"State");Directory.CreateDirectory(folder);
        if((File.GetAttributes(folder)&FileAttributes.ReparsePoint)!=0)throw new IOException("Invalid state folder");
        string target=Path.Combine(folder,OnlineSettingsFile),temporary=target+".tmp";
        var record=new Dictionary<string,object> {
            ["format"]=OnlineSettingsFormat,["easytier_consent"]=value.Consent,["consent_asked"]=value.Asked,["lobby_title"]=value.Title};
        File.WriteAllText(temporary,JsonSerializer.Serialize(record),new UTF8Encoding(false));
        File.Move(temporary,target,true);
    }

    private void LoadOnlineSettings()
    {
        if(OnlineSettingsRoot is string root)onlineSettings=ReadOnlineSettings(root);
        ShowOnlineSettings();
    }

    private void ShowOnlineSettings()
    {
        loadingOnlineSettings=true;
        try{onlineConsent.Checked=InternetConsentGiven;lobbyTitle.Text=onlineSettings.Title;}
        finally{loadingOnlineSettings=false;}
    }

    private void StoreOnlineSettings(OnlineSettings value)
    {
        onlineSettings=value;
        try{if(OnlineSettingsRoot is string root)WriteOnlineSettings(root,value);}
        catch(Exception error) when(error is IOException or UnauthorizedAccessException)
        {
            // Not remembered: the launcher asks again at the next start. Nothing is shown on top of anything.
            status.Text=Lang.T("onlineSettingsNotSaved");
        }
        ShowOnlineSettings();
    }

    /// <summary>Give or withdraw the remembered EasyTier permission.</summary>
    private void RememberInternetConsent(bool given)=>
        StoreOnlineSettings(onlineSettings with {Consent=given?InternetConsentVersion:0,Asked=InternetConsentVersion});

    /// <summary>The title the player typed for the public list (empty: a neutral title, never the player name).</summary>
    private void SaveLobbyTitle()
    {
        string title=lobbyTitle.Text.Trim();
        if(title!=onlineSettings.Title)StoreOnlineSettings(onlineSettings with {Title=title});
    }

    /// <summary>The Internet permission for a connection the launcher itself is about to open. Remembered: no question.
    /// Otherwise the launcher asks, but never while the game runs: the in-game panel reports the missing permission.</summary>
    private bool ConfirmInternetConnection(bool publicLobby)
    {
        if(InternetConsentGiven)return true;
        if(gameRunning)return false;
        bool given;
        if(testing)
        {
            if(testInternetConsent==null)return false;
            given=testInternetConsent(publicLobby);
        }
        else
        {
            var consent=BuildInternetConsent(publicLobby);
            using var dialog=consent.Dialog;
            given=dialog.ShowDialog(this)==DialogResult.OK;
        }
        RememberInternetConsent(given);
        return given;
    }

    /// <summary>Before S7 starts: ask once per consent text. A decline is remembered as asked, so the question does
    /// not return at every start; Settings, Network gives the permission later.</summary>
    private void AskInternetConsentBeforeStart()
    {
        if(!crossplayAvailable||InternetConsentGiven||onlineSettings.Asked==InternetConsentVersion||gameRunning)return;
        ConfirmInternetConnection(publicLobby:true);
    }

    /// <summary>Settings, Network: the permission (give or withdraw), its details, and the optional lobby title.</summary>
    private void BuildOnlineSettings(TableLayoutPanel net)
    {
        var heading=Heading(Label("onlineTitle"));
        var info=Label("onlineConsentInfo");
        Bind(onlineConsent,"onlineConsentCheck");accessibleFields[onlineConsent]="onlineConsentCheck";
        onlineConsent.CheckedChanged+=(_,_)=>{if(!loadingOnlineSettings&&onlineConsent.Checked!=InternetConsentGiven)RememberInternetConsent(onlineConsent.Checked);};
        var details=Button("onlineConsentDetails",()=>
        {
            if(testing)return Task.CompletedTask;
            var consent=BuildInternetConsent(true,expanded:true);
            using var dialog=consent.Dialog;
            if(dialog.ShowDialog(this)==DialogResult.OK)RememberInternetConsent(true);
            return Task.CompletedTask;
        },exclusive:false);
        var titleField=Field("lobbyTitle",lobbyTitle);
        var titleInfo=Label("lobbyTitleInfo");
        lobbyTitle.Leave+=(_,_)=>SaveLobbyTitle();
        var detailsRow=Buttons(details);
        foreach(var control in new Control[]{heading,info,onlineConsent,detailsRow,titleField,titleInfo}){Add(net,control);onlineOnly.Add(control);}
    }

    /// <summary>The consent question: two sentences, the long text only on demand.</summary>
    private static (Form Dialog,LinkLabel Details,Control Body,Button Connect) BuildInternetConsent(bool publicLobby,bool expanded=false)
    {
        var dialog=new Form {
            Text=Lang.T("internetConsentTitle"),StartPosition=FormStartPosition.CenterParent,
            MaximizeBox=false,MinimizeBox=false,
            // Asked before the game starts or from Settings, never on top of a running game: an ordinary dialog.
            ShowInTaskbar=false
        };
        dialog.SuspendLayout();ScaleWithWindows(dialog);dialog.Font=UiFont(9);
        dialog.ClientSize=new Size(720,expanded?590:250);dialog.MinimumSize=new Size(620,250);
        var layout=new TableLayoutPanel {Dock=DockStyle.Fill,ColumnCount=1,RowCount=4,Padding=new Padding(20)};
        layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        layout.RowStyles.Add(new RowStyle(SizeType.Percent,100));layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        var summary=new Label {AutoSize=true,MaximumSize=new Size(650,0),Text=Lang.T("internetConsentShort"),Margin=new Padding(0,0,0,10)};
        var details=new LinkLabel {AutoSize=true,Text=Lang.T("internetConsentShowDetails"),AccessibleName=Lang.T("onlineConsentDetails"),
            Margin=new Padding(0,0,0,10),Visible=!expanded};
        var body=new Panel {Dock=DockStyle.Fill,AutoScroll=true,Visible=expanded};
        var explanation=new Label {AutoSize=true,Dock=DockStyle.Top,MaximumSize=new Size(650,0),
            Text=Lang.T(publicLobby?"internetConsentPublic":"internetConsentPrivate")+"\n\n"+Lang.T("internetConsentDetails")};
        body.Controls.Add(explanation);
        details.LinkClicked+=(_,_)=>{body.Visible=true;details.Visible=false;dialog.ClientSize=new Size(dialog.ClientSize.Width,Math.Min(Px(dialog,590),Screen.FromControl(dialog).WorkingArea.Height-Px(dialog,60)));};
        var connect=new Button {AutoSize=true,MinimumSize=new Size(220,40),Text=Lang.T("internetConsentAllow"),DialogResult=DialogResult.OK};
        var cancel=new Button {AutoSize=true,MinimumSize=new Size(130,40),Text=Lang.T("internetConsentNotNow"),DialogResult=DialogResult.Cancel};
        var buttons=new FlowLayoutPanel {AutoSize=true,Dock=DockStyle.Fill,FlowDirection=FlowDirection.RightToLeft};
        buttons.Controls.Add(connect);buttons.Controls.Add(cancel);
        layout.Controls.Add(summary,0,0);layout.Controls.Add(details,0,1);layout.Controls.Add(body,0,2);layout.Controls.Add(buttons,0,3);
        dialog.Controls.Add(layout);dialog.CancelButton=cancel;dialog.AcceptButton=connect;
        dialog.ResumeLayout(false);dialog.PerformLayout();
        dialog.Shown+=(_,_)=>cancel.Focus();
        return (dialog,details,body,connect);
    }
}
