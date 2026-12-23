using System.Text.Json;

namespace S7Desktop;

internal sealed partial class MainForm
{
    private bool directoryAvailable,directoryConnected,publicHostingAvailable,directoryLoadFailed;
    private readonly System.Windows.Forms.Timer directoryTimer=new() {Interval=60000};
    private const int DirectoryFreshMs=15000;
    private readonly Label directoryNotice=new() { AutoSize=true,MaximumSize=new Size(850,0) };
    private readonly ListView directoryGames=new() { Dock=DockStyle.Top,Height=200,View=View.Details,FullRowSelect=true,MultiSelect=false,HideSelection=false };
    private Button directoryRefresh=null!,directoryConnect=null!;
    private readonly List<JsonElement> directoryRows=[];
    private bool publicRoomOperation;
    private bool directoryRefreshing;
    private long directoryGeneration;
    private readonly CancellationTokenSource backgroundLifetime=new();
    private CancellationTokenSource? directoryRequest;
    private Func<CancellationToken,Task<JsonElement>>? testDirectoryFetch;
    private void InvalidateDirectoryRefresh()
    {
        directoryGeneration++;
        var obsolete=directoryRequest;
        directoryRequest=null;directoryRefreshing=false;
        obsolete?.Cancel();
    }

    /// <summary>Display-only list of open games on the Start page. Joining happens in the game.</summary>
    private void BuildDirectoryList()
    {
        accessibleFields[directoryGames]="startGamesTitle";
        for(int i=0;i<5;i++)directoryGames.Columns.Add("");
        directoryGames.ClientSizeChanged+=(_,_)=>
        {
            FitDirectoryColumns();if(!directoryGames.IsHandleCreated)return;
            // Windows decides on the horizontal scroll bar before the columns got narrower; only a new width removes it.
            directoryGames.BeginInvoke(()=>{var title=directoryGames.Columns[0];int width=title.Width;title.Width=width-1;title.Width=width;});
        };
        directoryRefresh=Button("directoryRefresh",()=>RefreshDirectoryCore(false),exclusive:false);
        directoryTimer.Tick+=async(_,_)=>await RefreshVisible();
        tabs.SelectedIndexChanged+=(_,_)=>RefreshStaleDirectory();
        // Every question starts a process and counts against the service's daily quota: only while somebody looks.
        Activated+=(_,_)=>{windowActive=true;RefreshStaleDirectory();};Deactivate+=(_,_)=>windowActive=false;
        Shown+=(_,_)=>{if(!testing)directoryTimer.Start();};
        FormClosed+=(_,_)=>{directoryGeneration++;backgroundLifetime.Cancel();directoryTimer.Dispose();};
    }

    private async Task RefreshVisible()
    {
        if((testing&&testDirectoryFetch==null)||busy||!windowActive||!Visible||WindowState==FormWindowState.Minimized||tabs.SelectedTab!=homePage||!directoryAvailable)return;
        await RefreshDirectoryCore(true);
    }
    private bool windowActive;
    private long directoryAnswered=-1;
    /// <summary>The page is looked at again. A list from a moment ago is no reason to ask the server again.</summary>
    private async void RefreshStaleDirectory()
    {
        if(directoryAnswered<0||Environment.TickCount64-directoryAnswered>=DirectoryFreshMs)await RefreshVisible();
    }

    /// <summary>Every column is as wide as its longest text in this language and at this text size; the title takes the rest.</summary>
    private void FitDirectoryColumns()
    {
        if(directoryGames.Columns.Count<5)return;
        int Needed(int column,params string[] texts)=>texts.Append(directoryGames.Columns[column].Text)
            .Concat(directoryGames.Items.Cast<ListViewItem>().Select(item=>item.SubItems[column].Text))
            .Max(text=>TextRenderer.MeasureText(text,directoryGames.Font).Width)+Px(14);
        int[] widths=[0,Needed(1,Lang.T("directoryIncompatible")),Needed(2),Needed(3),
            // The "kind" column (LAN / public) appears as soon as the lobby backend delivers it.
            directoryRows.Any(row=>DirectoryKind(row)!=null)?Needed(4):0];
        for(int i=1;i<5;i++)if(directoryGames.Columns[i].Width!=widths[i])directoryGames.Columns[i].Width=widths[i];
        int rest=directoryGames.Columns.Cast<ColumnHeader>().Skip(1).Sum(column=>column.Width);
        int width=Math.Max(Px(160),directoryGames.ClientSize.Width-rest-2);
        if(directoryGames.Columns[0].Width!=width)directoryGames.Columns[0].Width=width;
    }

    private JsonElement? SelectedDirectoryGame()=>directoryGames.SelectedIndices.Count==1
        &&directoryGames.SelectedIndices[0]<directoryRows.Count?directoryRows[directoryGames.SelectedIndices[0]]:null;
    private static bool CrossplayRow(JsonElement row)=>row.TryGetProperty("crossplay",out var value)&&value.ValueKind==JsonValueKind.True;
    private static bool DirectoryExpired(JsonElement row)=>row.TryGetProperty("expires_at",out var expiry)
        &&expiry.ValueKind==JsonValueKind.Number&&expiry.TryGetInt64(out long seconds)
        &&seconds<=DateTimeOffset.UtcNow.ToUnixTimeSeconds();
    // The in-game WePlay list closes S7 after a chosen lobby; the launcher then joins that crossplay lobby.
    private string? pendingDirectoryGame;
    private void QueueDirectorySwitch(JsonElement result)
    {
        if(result.TryGetProperty("directory_game_id",out var id)&&id.ValueKind==JsonValueKind.String
            &&id.GetString() is {Length:32} gameId&&gameId.All(c=>c is >= '0' and <= '9' or >= 'a' and <= 'f'))
            pendingDirectoryGame=gameId;
    }
    private static bool DirectoryJoinable(JsonElement row)=>!DirectoryExpired(row)&&row.GetProperty("compatible").GetBoolean()
        &&row.GetProperty("state").GetString()=="open"&&row.GetProperty("free_slots").GetInt32()>0;

    private static string? DirectoryKind(JsonElement row)=>row.TryGetProperty("kind",out var kind)&&kind.ValueKind==JsonValueKind.String
        &&kind.GetString() is "lan" or "public"?kind.GetString():null;
    private static string DirectoryKindLabel(JsonElement row)=>DirectoryKind(row) switch {"lan"=>Lang.T("directoryKindLan"),"public"=>Lang.T("directoryKindPublic"),_=>""};

    private static string DirectoryStateLabel(JsonElement row)=>Lang.T(DirectoryExpired(row)?"directoryExpired":
        !row.GetProperty("compatible").GetBoolean()||!CrossplayRow(row)?"directoryIncompatible":row.GetProperty("state").GetString()=="started"?"directoryStarted"
        :row.GetProperty("free_slots").GetInt32()==0?"directoryFull":"directoryOpen");

    private void TranslateDirectoryRows()
    {
        for(int i=0;i<directoryRows.Count;i++)
        {
            directoryGames.Items[i].SubItems[1].Text=DirectoryStateLabel(directoryRows[i]);
            directoryGames.Items[i].SubItems[4].Text=DirectoryKindLabel(directoryRows[i]);
        }
    }

    private void UpdateDirectoryControls()
    {
        if(directoryRefresh==null)return;
        directoryRefresh.Enabled=!busy&&!directoryRefreshing&&directoryAvailable&&directoryConnected;
        directoryConnect.Enabled=!busy&&directoryAvailable;
        player.Enabled=!busy;
        string[] headings=["directoryGame","directoryState","directoryPlayers","directoryVersion","directoryKind"];
        for(int i=0;i<headings.Length;i++)directoryGames.Columns[i].Text=Lang.T(headings[i]);
        directoryNotice.Text=Lang.T(!directoryAvailable?"directoryUnavailableInfo":directoryRefreshing?"directoryRefreshing":
            busy?gameRunning?"directoryPausedGame":"directoryPaused":directoryLoadFailed?directoryRows.Count>0?"directoryStale":"directoryOffline":
            !directoryConnected?"directoryNotConnected":directoryRows.Count==0?"directoryEmpty":"directoryListInfo");
        // The list is a display only; the start buttons live in the header.
        if(startButton!=null)
        {
            startButton.Enabled=lanStartButton.Enabled=!busy;
            bool active=internetOperation;
            startCancel.Visible=active;startCancel.Enabled=active&&!gameRunning&&!cancelRequested;
            startCancel.Text=Lang.T(internetStage=="connecting"?"internetCancel":"internetLeave");
            if(active)status.Text=cancelRequested?Lang.T("cancelRequested"):!gameRunning&&internetStage!="hosting"&&lobbySummary.Length>0?lobbySummary:
                Lang.T(gameRunning?"directoryPlaying":internetStage=="connecting"?"directoryConnecting":internetStage=="hosting"?"internetGuestEnding":"directoryGuestReady");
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
            var item=new ListViewItem([row.GetProperty("title").GetString()!,DirectoryStateLabel(row),row.GetProperty("players")+" / "+row.GetProperty("capacity"),Program.DisplayVersion(row.GetProperty("version").GetString()!),DirectoryKindLabel(row)]);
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
            directoryLoadFailed=false;directoryAnswered=Environment.TickCount64;
        }
        finally{directoryGames.EndUpdate();}
        UpdateDirectoryControls();FitDirectoryColumns();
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
            directoryLoadFailed=true;directoryAnswered=Environment.TickCount64;
            if(!automatic)ShowError(error);
        }
        finally
        {
            if(ReferenceEquals(directoryRequest,request)){directoryRequest=null;directoryRefreshing=false;}
            if(!IsDisposed&&!Disposing)UpdateDirectoryControls();
        }
    }
    private bool CanApplyDirectoryRefresh(long generation)=>!IsDisposed&&!Disposing&&!busy&&!backgroundLifetime.IsCancellationRequested&&generation==directoryGeneration;

    private static (Form Dialog,TextBox Code) BuildDirectoryCode()
    {
        var (dialog,content,buttons)=NewDialog(Lang.T("directoryConnect"));
        var code=new TextBox {MaxLength=2048,UseSystemPasswordChar=true,AccessibleName=Lang.T("directoryCode"),Anchor=AnchorStyles.Left|AnchorStyles.Right};
        content.Controls.Add(DialogText(Lang.T("directoryConnectInfo")));content.Controls.Add(code);
        var accept=DialogButton(Lang.T("directoryConnect"),DialogResult.OK);var cancel=DialogButton(Lang.T("cancel"),DialogResult.Cancel);
        buttons.Controls.AddRange([accept,cancel]);dialog.AcceptButton=accept;dialog.CancelButton=cancel;
        FinishDialog(dialog,content,buttons);
        return (dialog,code);
    }
    private async Task ConnectDirectory()
    {
        var (dialog,code)=BuildDirectoryCode();using var closing=dialog;
        if(dialog.ShowDialog(this)!=DialogResult.OK)return;
        string secret=code.Text;code.Clear();using var channel=new InternetChannel();Task pump=channel.Run(secret,_=>{});secret="";
        JsonElement result;
        try{result=await Backend.Run("directory-connect",new {channel=channel.Name},Receive);}
        finally{channel.Dispose();try{await pump;}catch(Exception){}}
        string? selected=result.TryGetProperty("game_id",out var id)&&id.ValueKind==JsonValueKind.String?id.GetString():null;
        ShowDirectory(await Backend.Run("directory-list",new {},Receive),selected);
    }
}
