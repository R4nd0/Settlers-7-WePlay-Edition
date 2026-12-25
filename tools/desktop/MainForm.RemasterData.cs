using System.Text.Json;

namespace S7Desktop;

// The Remaster makes its data once from the player's own game (docs/REMASTER-PACKAGE.md). This happens before the game
// starts, in an operation of its own: with progress, with Cancel, and what is finished stays.
internal sealed partial class MainForm
{
    private readonly Label remasterDataState=new() {AutoSize=true,Margin=new Padding(0,10,0,4)};
    private Button? remasterDataMake,remasterDataDelete;
    private Control? remasterDataPanel;
    private readonly List<Control> footerLinks=[];
    private bool makingRemasterData,closeAfterCancel,remasterDataAsked;
    private JsonElement? remasterData;
    /// <summary>Tests answer here: "first", "stopped" or "failed" gives "make", "partly", "without" or "".</summary>
    private Func<string,string>? testRemasterQuestion;

    private Control BuildRemasterData()
    {
        var panel=Quiet(new TableLayoutPanel {AutoSize=true,Dock=DockStyle.Top,ColumnCount=1});
        panel.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));
        remasterDataMake=Button("remasterDataMake",MakeRemasterDataNow);
        remasterDataDelete=Button("remasterDataDelete",DeleteRemasterData);
        var buttons=Quiet(new FlowLayoutPanel {AutoSize=true,Dock=DockStyle.Top});
        buttons.Controls.AddRange([remasterDataMake,remasterDataDelete]);
        panel.Controls.Add(remasterDataState,0,0);panel.Controls.Add(buttons,0,1);panel.Controls.Add(Label("remasterDataInfo"),0,2);
        remasterDataPanel=panel;
        return panel;
    }
    private static string Megabytes(long bytes)=>Math.Max(1,(bytes+524288)/1048576).ToString();
    private static string[] Names(JsonElement state,string key)=>state.GetProperty(key).EnumerateArray().Select(name=>Lang.T("remasterPart_"+name.GetString())).ToArray();
    private void ShowRemasterData(JsonElement? state)
    {
        remasterData=state;
        if(state is not JsonElement value){remasterDataState.Text="";return;}
        int parts=value.GetProperty("parts").GetInt32(),ready=value.GetProperty("ready").GetInt32();
        string size=Megabytes(value.GetProperty("bytes").GetInt64());
        remasterDataState.Text=ready==parts?string.Format(Lang.T("remasterDataComplete"),size)
            :ready==0?Lang.T("remasterDataNone"):string.Format(Lang.T("remasterDataPart"),ready,parts,size);
        if(Names(value,"failed") is {Length:>0} failed)
            remasterDataState.Text+=Environment.NewLine+string.Format(Lang.T("remasterDataFailed"),string.Join(", ",failed));
    }
    private void UpdateRemasterData(bool active)
    {
        if(remasterDataPanel==null)return;
        remasterDataPanel.Visible=on12RemasterAvailable;
        if(!active||!on12RemasterAvailable)return;
        int ready=remasterData is JsonElement state?state.GetProperty("ready").GetInt32():-1;
        remasterDataMake!.Enabled=!busy&&(remasterData==null||ready<remasterData.Value.GetProperty("parts").GetInt32());
        remasterDataDelete!.Enabled=!busy&&ready!=0;
        if(remasterDataAsked||testing)return;
        remasterDataAsked=true;_=LoadRemasterData();
    }
    /// <summary>Reads beside everything else; the page does not wait for it.</summary>
    private async Task LoadRemasterData()
    {
        try
        {
            var state=await Backend.Run("remaster-status",new {},_=>{},trackOperation:false,cancellationToken:backgroundLifetime.Token);
            if(IsDisposed||makingRemasterData)return;
            ShowRemasterData(state);UpdateOn12();
        }
        catch(Exception error)when(error is BackendError or IOException or OperationCanceledException or ObjectDisposedException){}
    }
    /// <summary>"Teil 3 von 10: Wasser · 0:25 · noch etwa 40 Sekunden"</summary>
    private static string RemasterProgress(JsonElement value)
    {
        string part=value.GetProperty("part").GetString()??"";
        int parts=value.GetProperty("parts").GetInt32(),done=value.GetProperty("done").GetInt32();
        var elapsed=TimeSpan.FromSeconds(value.GetProperty("elapsed").GetInt32());
        string text=part==""?Lang.T("remasterDataPreparing"):string.Format(Lang.T("remasterDataProgress"),Math.Min(done+1,parts),parts,Lang.T("remasterPart_"+part));
        text+="  ·  "+string.Format(Lang.T("remasterDataElapsed"),$"{(int)elapsed.TotalMinutes}:{elapsed.Seconds:00}");
        if(value.GetProperty("left") is {ValueKind:JsonValueKind.Number} left)
        {
            // Rounded up: a promise that is kept rather than a number that jumps.
            int seconds=left.GetInt32();
            text+="  ·  "+(seconds<5?Lang.T("remasterDataSoon"):seconds<=90?string.Format(Lang.T("remasterDataSeconds"),(seconds+9)/10*10)
                :string.Format(Lang.T("remasterDataMinutes"),(seconds+59)/60));
        }
        return text;
    }
    /// <summary>While the data is made the footer belongs to it: the whole line for the text, and a bar one can see.</summary>
    private void UpdateRemasterFooter()
    {
        foreach(var link in footerLinks)link.Visible=!makingRemasterData;
        progress.Height=Px(makingRemasterData?14:6);RefreshUpdateControls();
    }
    /// <summary>True: complete or as complete as it gets. False: the player stopped it.</summary>
    private async Task<bool> MakeRemasterData(bool again)
    {
        makingRemasterData=true;UpdateRemasterFooter();cancelDelay.Stop();status.Text=Lang.T("remasterDataPreparing");progress.Visible=true;progress.Style=ProgressBarStyle.Marquee;UpdateCancelButton();
        try{ShowRemasterData(await RunUiBackend("remaster-build",new {again}));return true;}
        catch(BackendError error)when(error.Code=="cancelled")
        {
            // The operation is over, the click that comes next is a new one.
            cancelRequested=false;UpdateCancelButton();progress.Visible=false;status.Text=Lang.T("remasterDataStopped");
            if(closeAfterCancel){BeginInvoke((Action)Close);return false;}
            try{ShowRemasterData(await RunUiBackend("remaster-status",new {}));}catch(BackendError){}
            return false;
        }
        finally{makingRemasterData=false;UpdateRemasterFooter();}
    }
    private async Task MakeRemasterDataNow()
    {
        if(!await MakeRemasterData(again:true)||remasterData is not JsonElement state)return;
        var failed=Names(state,"failed");
        status.Text=failed.Length==0?Lang.T("remasterDataReady"):string.Format(Lang.T("remasterDataFailed"),string.Join(", ",failed));
        if(failed.Length>0)Tell(status.Text);
    }
    private async Task DeleteRemasterData()
    {
        if(!Confirm("remasterDataDeleteConfirm"))return;
        ShowRemasterData(await RunUiBackend("remaster-delete",new {}));status.Text=Lang.T("remasterDataDeleted");
    }
    /// <summary>Before a start: "play", "without" (this start without the Remaster) or "" (do not start).</summary>
    private async Task<string> PrepareRemaster()
    {
        if(!on12RemasterAvailable||RendererMode!="on12"||on12Remaster.SelectedIndex<=0)return "play";
        // What cannot be asked does not keep the game from starting.
        JsonElement state;
        try{state=await RunUiBackend("remaster-status",new {});}catch(BackendError){return "play";}
        ShowRemasterData(state);
        if(!state.GetProperty("needed").GetBoolean())return "play";
        for(string kind="first";;)
        {
            string answer=AskRemaster(kind);
            if(answer!="make")return answer=="partly"?"play":answer;
            try
            {
                if(await MakeRemasterData(again:kind=="failed"))
                {
                    if(remasterData is not JsonElement made||Names(made,"failed").Length==0)return "play";
                    kind="failed";
                }
                else if(closeAfterCancel)return "";
                else kind="stopped";
            }
            catch(BackendError error)when(error.Code is not ("operation_busy" or "game_running")){remasterFailure=Lang.T(error.Code);kind="failed";}
        }
    }
    private string? remasterFailure;
    private string AskRemaster(string kind)
    {
        if(testing&&testRemasterQuestion!=null)return testRemasterQuestion(kind);
        var (dialog,answer)=BuildRemasterQuestion(kind);
        using(dialog){dialog.ShowDialog(this);return answer();}
    }
    private (Form Dialog,Func<string> Answer) BuildRemasterQuestion(string kind)
    {
        int parts=10,ready=0;string[] failed=[];
        if(remasterData is JsonElement state){parts=state.GetProperty("parts").GetInt32();ready=state.GetProperty("ready").GetInt32();failed=Names(state,"failed");}
        var (dialog,content,buttons)=NewDialog(Lang.T(kind=="stopped"?"remasterStoppedTitle":kind=="failed"?"remasterFailedTitle":"remasterFirstTitle"));
        string text=kind=="stopped"?string.Format(Lang.T("remasterStoppedText"),ready,parts)
            :kind=="failed"?remasterFailure??string.Format(Lang.T("remasterDataFailed"),string.Join(", ",failed))
            :ready>0?string.Format(Lang.T("remasterResumeText"),ready,parts):Lang.T("remasterFirstText");
        remasterFailure=null;
        foreach(string paragraph in text.Split('\n'))content.Controls.Add(DialogText(paragraph));
        string answer="";
        var choices=new List<Button>();
        void Choice(string key,string value)
        {
            var button=DialogButton(Lang.T(key),DialogResult.OK);button.Click+=(_,_)=>answer=value;
            button.Name=value;choices.Add(button);
        }
        Choice(kind=="failed"?"remasterTryAgain":kind=="stopped"||ready>0?"remasterContinue":"remasterMake","make");
        if(kind!="first"||ready>0)Choice("remasterPlayPartly","partly");
        Choice("remasterPlayWithout","without");
        Choice("remasterBack","");
        // One under the other: the texts are too long for a row, and the first one is what most players want.
        buttons.FlowDirection=FlowDirection.TopDown;buttons.Anchor=AnchorStyles.Left|AnchorStyles.Right;
        foreach(var button in choices){button.Margin=new Padding(0,0,0,8);button.Anchor=AnchorStyles.Left|AnchorStyles.Right;}
        buttons.Controls.AddRange([..choices]);dialog.AcceptButton=choices[0];dialog.CancelButton=choices[^1];
        FinishDialog(dialog,content,buttons);
        return (dialog,()=>answer);
    }
}
