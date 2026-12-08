using System.Text.Json;

namespace S7Desktop;

internal sealed partial class MainForm
{
    private TabPage directoryPage=null!;
    private bool directoryAvailable,directoryConnected,publicHostingAvailable,directoryLoadFailed;
    private readonly System.Windows.Forms.Timer directoryTimer=new() {Interval=15000};
    private readonly TextBox directoryPlayer=new() { Dock=DockStyle.Fill,MaxLength=24 };
    private readonly Label directoryNotice=new() { AutoSize=true,MaximumSize=new Size(850,0) };
    private readonly ListView directoryGames=new() { Dock=DockStyle.Top,Height=290,View=View.Details,FullRowSelect=true,MultiSelect=false,HideSelection=false };
    private Button directoryRefresh=null!,directoryJoin=null!,directoryConnect=null!;
    private readonly List<JsonElement> directoryRows=[];
    private string? pendingDirectoryGame;
    private bool publicRoomOperation;
    private readonly Label directoryProgress=new() { AutoSize=true,MaximumSize=new Size(850,0) };
    private Button directoryHost=null!,directoryEnd=null!;
    private bool directoryRefreshing,openingDirectory;
    private long directoryGeneration;
    private readonly CancellationTokenSource backgroundLifetime=new();
    private CancellationTokenSource? directoryRequest;
    private Func<CancellationToken,Task<JsonElement>>? testDirectoryFetch;
    private void InvalidateDirectoryRefresh()
    {
        directoryGeneration++;
        if(directoryRows.Count>0)directoryLoadFailed=true;
        var obsolete=directoryRequest;
        directoryRequest=null;directoryRefreshing=false;
        obsolete?.Cancel();
    }
    private void QueueDirectorySwitch(JsonElement result)
    {
        if(result.TryGetProperty("directory_game_id",out var id)&&id.ValueKind==JsonValueKind.String
            &&id.GetString() is {Length:32} gameId&&gameId.All(c=>c is >= '0' and <= '9' or >= 'a' and <= 'f'))
            pendingDirectoryGame=gameId;
    }

    private TabPage BuildDirectory()
    {
        var page=new TabPage {BackColor=Color.White};Bind(page,"directoryTitle");
        var scroll=new Panel {Dock=DockStyle.Fill,AutoScroll=true};page.Controls.Add(scroll);var stack=Stack(scroll);
        var title=Label("directoryTitle");title.Font=new Font(Font.FontFamily,20,FontStyle.Bold);Add(stack,title);
        Add(stack,Label("directoryIntro"));Add(stack,Field("player",directoryPlayer));
        accessibleFields[directoryGames]="directoryTitle";
        directoryGames.Columns.Add("",330);directoryGames.Columns.Add("",155);directoryGames.Columns.Add("",110);directoryGames.Columns.Add("",165);
        directoryGames.SelectedIndexChanged+=(_,_)=>UpdateDirectoryControls();
        directoryRefresh=Button("directoryRefresh",()=>RefreshDirectoryCore(false),exclusive:false);
        // Join captures a fresh selection before Guard invalidates background results.
        directoryJoin=Button("directoryJoin",JoinDirectory,true,exclusive:false);
        directoryConnect=Button("directoryConnect",ConnectDirectory);
        Add(stack,directoryGames);Add(stack,directoryNotice);
        Add(stack,Label("directoryHostInfo"));
        directoryHost=Button("directoryHost",async()=>{
            bool publish=!publicHostingAvailable||(discordAvailable&&discordConnected&&discordPublish.Checked);
            if(publish&&!discordConnected)throw new BackendError("discord_not_connected","");
            await PlayInternet(true,publish:publish,publicLobby:true);
        });
        Add(stack,directoryProgress);
        directoryEnd=Button("internetLeave",()=>{
            if(internetOperation&&!gameRunning)RequestCancellation();
            return Task.CompletedTask;
        },exclusive:false);
        DockActions(page,Buttons(directoryJoin,directoryHost,directoryEnd,directoryRefresh,directoryConnect));
        var discordSection=new GroupBox { AutoSize=true,Dock=DockStyle.Top,Margin=new Padding(0,14,0,8),Font=new Font(Font.FontFamily,11,FontStyle.Bold) };
        var discord=Stack(discordSection);discord.Font=Font;
        var publisherTitle=Label("directoryPublisherTitle");publisherTitle.Font=discordSection.Font;Add(discord,publisherTitle);
        Add(discord,Label("directoryPublisherInfo"));Add(discord,discordNotice);
        Bind(discordPublish,"discordPublish");Add(discord,discordPublish);
        Bind(discordOptions,"discordOptions");Add(discord,Buttons(OpenDiscordButton("discordFindPlayers"),discordOptions));
        discordOptionsPanel=new TableLayoutPanel { AutoSize=true,Dock=DockStyle.Top,ColumnCount=1 };discordOptionsPanel.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));
        accessibleFields[discordOptionsPanel]="discordOptions";
        Add(discordOptionsPanel,Label("discordSetupSteps"));
        discordConnect=Button("discordConnect",ConnectDiscord);discordDisconnect=Button("discordDisconnect",DisconnectDiscord);
        Add(discordOptionsPanel,Buttons(discordConnect,discordDisconnect));
        Add(discord,discordOptionsPanel);Add(stack,discordSection);
        discordOptions.CheckedChanged+=(_,_)=>{UpdateInternetControls();FitMenuHeight();if(discordOptions.Checked)scroll.ScrollControlIntoView(discordOptionsPanel);};
        async Task RefreshVisible()
        {
            if((testing&&testDirectoryFetch==null)||openingDirectory||busy||!Visible||WindowState==FormWindowState.Minimized||tabs.SelectedTab!=directoryPage||!directoryAvailable)return;
            await RefreshDirectoryCore(true);
        }
        directoryTimer.Tick+=async(_,_)=>await RefreshVisible();
        tabs.SelectedIndexChanged+=async(_,_)=>await RefreshVisible();
        Shown+=(_,_)=>{if(!testing)directoryTimer.Start();};
        FormClosed+=(_,_)=>{directoryGeneration++;backgroundLifetime.Cancel();directoryTimer.Dispose();};
        return page;
    }

    private JsonElement? SelectedDirectoryGame()=>directoryGames.SelectedIndices.Count==1
        &&directoryGames.SelectedIndices[0]<directoryRows.Count?directoryRows[directoryGames.SelectedIndices[0]]:null;
    private static bool CrossplayRow(JsonElement row)=>row.TryGetProperty("crossplay",out var value)&&value.ValueKind==JsonValueKind.True;
    private static bool DirectoryExpired(JsonElement row)=>row.TryGetProperty("expires_at",out var expiry)
        &&expiry.ValueKind==JsonValueKind.Number&&expiry.TryGetInt64(out long seconds)
        &&seconds<=DateTimeOffset.UtcNow.ToUnixTimeSeconds();
    private static bool DirectoryJoinable(JsonElement row)=>!DirectoryExpired(row)&&row.GetProperty("compatible").GetBoolean()
        &&row.GetProperty("state").GetString()=="open"&&row.GetProperty("free_slots").GetInt32()>0;

    private static string DirectoryStateLabel(JsonElement row)=>Lang.T(DirectoryExpired(row)?"directoryExpired":
        !row.GetProperty("compatible").GetBoolean()?"directoryIncompatible":row.GetProperty("state").GetString()=="started"?"directoryStarted"
        :row.GetProperty("free_slots").GetInt32()==0?"directoryFull":"directoryOpen");

    private void TranslateDirectoryRows()
    {
        for(int i=0;i<directoryRows.Count;i++)
            directoryGames.Items[i].SubItems[1].Text=DirectoryStateLabel(directoryRows[i]);
    }

    private void UpdateDirectoryControls()
    {
        if(directoryRefresh==null)return;
        directoryRefresh.Enabled=!busy&&!directoryRefreshing&&directoryAvailable&&directoryConnected;
        directoryConnect.Enabled=!busy&&directoryAvailable;
        directoryPlayer.Enabled=!busy;
        var selected=SelectedDirectoryGame();
        directoryJoin.Enabled=!busy&&!directoryRefreshing&&!directoryLoadFailed&&directoryAvailable&&directoryConnected
            &&selected.HasValue&&(CrossplayRow(selected.Value)?crossplayAvailable:internetAvailable)&&DirectoryJoinable(selected.Value);
        string[] headings=["directoryGame","directoryState","directoryPlayers","directoryVersion"];
        for(int i=0;i<headings.Length;i++)directoryGames.Columns[i].Text=Lang.T(headings[i]);
        directoryNotice.Text=Lang.T(!directoryAvailable?"directoryUnavailableInfo":directoryRefreshing?"directoryRefreshing":directoryLoadFailed?"directoryStale":
            !directoryConnected?"directoryNotConnected":!internetAvailable&&!crossplayAvailable?"internetUnavailable":directoryRows.Count==0?"directoryEmpty":"directoryJoinInfo");
        if(directoryHost!=null)directoryHost.Enabled=!busy&&directoryAvailable&&internetAvailable&&directoryConnected&&(publicHostingAvailable||discordConnected);
        // Gold hosts public crossplay lobbies from the Internet tab (crossplay, public listing).
        if(directoryHost!=null&&singlePlayerOnly)directoryHost.Enabled=false;
        bool active=publicRoomOperation&&internetOperation;
        if(directoryHost!=null)directoryHost.Visible=!active;
        directoryProgress.Visible=active;
        directoryProgress.Text=Lang.T(cancelRequested?"cancelRequested":gameRunning?"directoryPlaying":
            internetStage=="connecting"?"directoryConnecting":internetStage=="hosting"
                ?(internetCreating?"directoryHosting":"internetGuestEnding"):internetCreating?"directoryHostReady":"directoryGuestReady");
        if(directoryEnd!=null)
        {
            directoryEnd.Visible=active;directoryEnd.Enabled=active&&!gameRunning&&!cancelRequested;
            directoryEnd.Text=Lang.T(gameRunning?(internetCreating?"internetEndGameHost":"internetEndGameGuest"):
                internetStage=="connecting"?"internetCancel":internetCreating?"internetEnd":"internetLeave");
        }
    }

    private void ShowDirectory(JsonElement value,string? select=null)
    {
        bool connected=value.GetProperty("connected").GetBoolean();
        var rows=new List<JsonElement>();var items=new List<ListViewItem>();
        string? top=directoryGames.TopItem is ListViewItem previous&&previous.Index<directoryRows.Count?directoryRows[previous.Index].GetProperty("id").GetString():null;
        if(value.TryGetProperty("games",out var games))foreach(var row in games.EnumerateArray())
        {
            rows.Add(row.Clone());
            var item=new ListViewItem([row.GetProperty("title").GetString()!,DirectoryStateLabel(row),row.GetProperty("players")+" / "+row.GetProperty("capacity"),Program.DisplayVersion(row.GetProperty("version").GetString()!)]);
            items.Add(item);
            if(row.GetProperty("id").GetString()==select)item.Selected=true;
        }
        directoryGames.BeginUpdate();
        try
        {
            directoryConnected=connected;directoryRows.Clear();directoryRows.AddRange(rows);
            directoryGames.Items.Clear();directoryGames.Items.AddRange(items.ToArray());
            int topIndex=rows.FindIndex(row=>row.GetProperty("id").GetString()==top);
            if(topIndex>=0)directoryGames.TopItem=directoryGames.Items[topIndex];
            directoryLoadFailed=false;
        }
        finally{directoryGames.EndUpdate();}
        UpdateDirectoryControls();
    }

    private Task RefreshDirectory()=>RefreshDirectoryCore(false);
    private async Task RefreshDirectoryCore(bool automatic,Func<CancellationToken,Task<JsonElement>>? fetch=null)
    {
        if(IsDisposed||Disposing||directoryRefreshing||busy||!directoryAvailable)return;
        if(testing)fetch??=testDirectoryFetch;
        using var request=CancellationTokenSource.CreateLinkedTokenSource(backgroundLifetime.Token);
        directoryRequest=request;long generation=++directoryGeneration;directoryRefreshing=true;UpdateDirectoryControls();
        try
        {
            var value=await (fetch!=null?fetch(request.Token):Backend.Run("directory-list",new {},_=>{},trackOperation:false,cancellationToken:request.Token));
            if(!CanApplyDirectoryRefresh(generation))return;
            string? currentSelection=SelectedDirectoryGame()?.GetProperty("id").GetString();
            ShowDirectory(value,currentSelection);
        }
        catch(OperationCanceledException)when(request.IsCancellationRequested){}
        catch(Exception error)
        {
            if(!CanApplyDirectoryRefresh(generation))return;
            directoryLoadFailed=true;
            if(!automatic)ShowError(error);
        }
        finally
        {
            if(ReferenceEquals(directoryRequest,request)){directoryRequest=null;directoryRefreshing=false;}
            if(!IsDisposed&&!Disposing)UpdateDirectoryControls();
        }
    }
    private bool CanApplyDirectoryRefresh(long generation)=>!IsDisposed&&!Disposing&&!busy&&!backgroundLifetime.IsCancellationRequested&&generation==directoryGeneration;

    private async Task ConnectDirectory()
    {
        using var dialog=new Form {Text=Lang.T("directoryConnect"),ClientSize=new Size(650,260),StartPosition=FormStartPosition.CenterParent,
            FormBorderStyle=FormBorderStyle.FixedDialog,MaximizeBox=false,MinimizeBox=false};
        var explanation=new Label {Text=Lang.T("directoryConnectInfo"),Left=18,Top=18,Width=610,Height=112};
        var code=new TextBox {Left=18,Top=142,Width=610,MaxLength=2048,UseSystemPasswordChar=true,AccessibleName=Lang.T("directoryCode")};
        var accept=new Button {Text=Lang.T("directoryConnect"),Left=410,Top=196,Width=220,Height=38,DialogResult=DialogResult.OK};
        var cancel=new Button {Text=Lang.T("cancel"),Left=250,Top=196,Width=150,Height=38,DialogResult=DialogResult.Cancel};
        dialog.Controls.AddRange([explanation,code,accept,cancel]);dialog.AcceptButton=accept;dialog.CancelButton=cancel;
        if(dialog.ShowDialog(this)!=DialogResult.OK)return;
        string secret=code.Text;code.Clear();using var channel=new InternetChannel();Task pump=channel.Run(secret,_=>{});secret="";
        JsonElement result;
        try{result=await Backend.Run("directory-connect",new {channel=channel.Name},Receive);}
        finally{channel.Dispose();try{await pump;}catch(Exception){}}
        string? selected=result.TryGetProperty("game_id",out var id)&&id.ValueKind==JsonValueKind.String?id.GetString():null;
        ShowDirectory(await Backend.Run("directory-list",new {},Receive),selected);
    }

    private async Task JoinDirectory()
    {
        if(busy)return;
        try
        {
            var selected=SelectedDirectoryGame();
            if(directoryRefreshing||directoryLoadFailed||!directoryAvailable||!directoryConnected||
                !selected.HasValue||!(CrossplayRow(selected.Value)?crossplayAvailable:internetAvailable)||!DirectoryJoinable(selected.Value))
                throw new BackendError("directory_join_unavailable","");
            string id=selected.Value.GetProperty("id").GetString()!;bool crossplay=CrossplayRow(selected.Value);
            await Guard(()=>testing&&testJoinDirectory!=null?testJoinDirectory(id):crossplay?JoinCrossplayLobby(id):JoinDirectoryGame(id));
        }
        catch(Exception error){ShowError(error);}
    }

    private async Task JoinDirectoryGame(string id)
    {
        if(!internetAvailable)throw new BackendError("internetUnavailable","");
        if(!await ResolveGraphicsDraft())return;
        string name=ValidName(directoryPlayer.Text);
        if(!ConfirmInternetConnection(publicLobby:true))return;
        publicRoomOperation=true;
        activeInternetDirect=null;
        internetCreating=false;internetStage="connecting";internetOperation=true;internetInvite.Clear();internetJoin.Clear();
        SetBusy(true);tabs.SelectedTab=directoryPage;
        try
        {
            var result=await Backend.Run("directory-join",new {game_id=id,player_name=name,internet_consent=1},Receive);
            QueueDirectorySwitch(result);
            SetGameRunning(false);RestoreWindow();LoadSnapshot(await Backend.Run("snapshot",new {},Receive));status.Text=Lang.T("ready");
        }
        finally{internetOperation=false;publicRoomOperation=false;activeInternetDirect=null;internetInvite.Clear();UpdateInternetControls();}
    }
}
