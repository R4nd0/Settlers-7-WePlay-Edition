using System.Text.Json;

namespace S7Desktop;

// Ways out when the first snapshot failed, when Repair was opened by mistake,
// and when the player starts WePlay a second time.
internal sealed partial class MainForm
{
    private readonly TableLayoutPanel startupFailure=new() {AutoSize=true,ColumnCount=1,Visible=false};
    private readonly Label startupReason=new() {AutoSize=true,MaximumSize=new Size(840,0),Margin=new Padding(0,4,0,8)};
    private readonly Label startupUpdateNotice=new() {AutoSize=true,MaximumSize=new Size(840,0)};
    private Button startupRetry=null!,startupUpdateCheck=null!,setupBack=null!;
    private string? startupReasonCode;
    private bool repairOpened;
    private Func<Task<JsonElement>>? testUpdateCheck;

    private void BuildStartupFailure()
    {
        startupFailure.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));
        startupRetry=Button("startupRetry",()=>busy?Task.CompletedTask:Initialise(),true,exclusive:false);
        startupUpdateCheck=Button("updateCheck",()=>InBackground(()=>CheckUpdates(false)),exclusive:false);
        Add(startupFailure,Heading(Label("startupFailureTitle")));Add(startupFailure,startupReason);
        Add(startupFailure,Label("startupFailureNext"));Add(startupFailure,startupUpdateNotice);Add(startupFailure,Buttons(startupRetry,startupUpdateCheck));
        DockActions(body,startupFailure);
    }
    private void ShowStartupFailure(Exception error)
    {
        // Stays on screen: the message box is read once, and the status line has no room for the reason.
        startupReasonCode=error is BackendError backend?backend.Code:"operation_failed";
        startupReason.Text=Lang.T(startupReasonCode);
        startupFailure.Visible=true;
        // Only a snapshot says whether this package can update. Without one, ask the update
        // check itself: a faulty release must stay replaceable from inside the launcher.
        if(snapshot.ValueKind!=JsonValueKind.Object)updatesSupported=true;
    }
    /// <summary>Update queries can take minutes; the window stays usable and can be closed meanwhile.</summary>
    private async Task InBackground(Func<Task> query)
    {
        try{await query();}
        catch(Exception error){if(!IsDisposed&&!busy&&!gameRunning)ShowError(error);}
    }
    private async Task ShowRepair()
    {
        forceSetup=repairOpened=true;
        await ShowSetup();
        if(!setup.Visible)forceSetup=repairOpened=false;
    }
    private void UpdateSetupBack()
    {
        // Only from Help, and only while the present game copy can still be played.
        setupBack.Visible=repairOpened&&snapshot.ValueKind==JsonValueKind.Object&&snapshot.GetProperty("installed").GetBoolean()
            &&!snapshot.GetProperty("update_available").GetBoolean()
            &&!(snapshot.TryGetProperty("needs_repair",out var repair)&&repair.GetBoolean());
    }
    private Task LeaveRepair()
    {
        if(busy)return Task.CompletedTask;
        setupErrorCode=null;setupDetails.Visible=false;RefreshSetupDetails();
        ShowMain();return Task.CompletedTask;
    }

    protected override void OnHandleCreated(EventArgs e)
    {
        base.OnHandleCreated(e);RunningWindow.Accept(Handle);
    }
    protected override void WndProc(ref Message m)
    {
        if(m.Msg!=RunningWindow.Request||RunningWindow.Request==0){base.WndProc(ref m);return;}
        m.Result=RunningWindow.Answer;
        // The second start waits for the answer, so the window changes afterwards.
        BeginInvoke((Action)(()=>{RestoreWindow();RunningWindow.ToFront(Handle);}));
    }
}
