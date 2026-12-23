using System.Diagnostics;
using System.Globalization;
using System.Text;
using System.Text.Json;

namespace S7Desktop;

// What keeps the window usable: Windows text scaling, small screens, wheel, focus, Cancel and the pages during a match.
internal sealed partial class MainForm
{
    // Only the self-test changes this: it renders the scaled layout of the program on a 100 % display.
    private static float testScale=1f;
    private Rectangle? testScreen;
    private Func<string,bool>? testConfirm;
    private int trayExplanations;

    private static Font UiFont(float points,FontStyle style=FontStyle.Regular)=>new("Segoe UI",points*testScale,style);
    /// <summary>Sizes are given for 100 %; Windows Forms enlarges them for the display. Call inside SuspendLayout.</summary>
    private static void ScaleWithWindows(Form form)
    {
        form.AutoScaleDimensions=new SizeF(96/testScale,96/testScale);form.AutoScaleMode=AutoScaleMode.Dpi;
    }
    private static int Px(Control control,int value)=>(int)Math.Round(value*control.DeviceDpi/96f*testScale);
    private int Px(int value)=>Px(this,value);

    // --- One layout instead of hundreds ---
    // Nested tables that size themselves lay everything out again for each added or changed control.
    private static List<Control>? building;
    private readonly List<Control> layoutContainers=[];
    private static T Quiet<T>(T container) where T:Control
    {
        if(building!=null){container.SuspendLayout();building.Add(container);}
        return container;
    }
    private static int Depth(Control control)
    {
        int depth=0;for(Control? parent=control.Parent;parent!=null;parent=parent.Parent)depth++;
        return depth;
    }
    private void FinishBuild()
    {
        building=null;
        // From the inside out: every container is laid out once, with finished children.
        layoutContainers.Sort((left,right)=>Depth(right).CompareTo(Depth(left)));
        // Scale first: a layout before it squeezes controls into unfinished tables, and that size would be scaled.
        PerformAutoScale();
        foreach(var container in layoutContainers)container.ResumeLayout(true);
        ResumeLayout(false);PerformLayout();
    }
    /// <summary>Collects the changes until disposed; only containers with a change are laid out then.</summary>
    private LayoutPause OneLayout()=>new(this);
    private void PauseWhileSwitching(TabControl control)
    {
        LayoutPause? pause=null;
        control.Selecting+=(_,e)=>{if(!e.Cancel)pause??=OneLayout();};
        // The page becomes visible after Selected, but before this event.
        control.SelectedIndexChanged+=(_,_)=>{pause?.Dispose();pause=null;};
    }
    private readonly struct LayoutPause:IDisposable
    {
        private readonly MainForm form;
        internal LayoutPause(MainForm owner)
        {
            form=owner;form.SuspendLayout();foreach(var container in form.layoutContainers)container.SuspendLayout();
        }
        public void Dispose()
        {
            foreach(var container in form.layoutContainers)container.ResumeLayout(true);
            form.ResumeLayout(true);
        }
    }

    /// <summary>A dialog that takes the size its texts need, in every language and at every text scaling.</summary>
    private static (Form Dialog,TableLayoutPanel Content,FlowLayoutPanel Buttons) NewDialog(string title)
    {
        var dialog=new Form {Text=title,StartPosition=FormStartPosition.CenterParent,FormBorderStyle=FormBorderStyle.FixedDialog,
            MaximizeBox=false,MinimizeBox=false,ShowInTaskbar=false,BackColor=Color.White,
            AutoSize=true,AutoSizeMode=AutoSizeMode.GrowAndShrink};
        dialog.SuspendLayout();ScaleWithWindows(dialog);dialog.Font=UiFont(10);
        var content=new TableLayoutPanel {AutoSize=true,AutoSizeMode=AutoSizeMode.GrowAndShrink,ColumnCount=1,Padding=new Padding(18,16,18,12)};
        content.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        var buttons=new FlowLayoutPanel {AutoSize=true,AutoSizeMode=AutoSizeMode.GrowAndShrink,WrapContents=false,
            FlowDirection=FlowDirection.RightToLeft,Anchor=AnchorStyles.Right,Margin=new Padding(0,10,0,0)};
        dialog.Controls.Add(content);
        return (dialog,content,buttons);
    }
    private static Label DialogText(string text)=>new() {AutoSize=true,MaximumSize=new Size(600,0),Text=text,Margin=new Padding(0,0,0,10)};
    private static Button DialogButton(string text,DialogResult result=DialogResult.None)=>new() {AutoSize=true,MinimumSize=new Size(110,34),
        Padding=new Padding(8,2,8,2),Margin=new Padding(8,0,0,0),Text=text,DialogResult=result};
    private static void FinishDialog(Form dialog,TableLayoutPanel content,FlowLayoutPanel buttons)
    {
        content.Controls.Add(buttons);dialog.ResumeLayout(false);dialog.PerformLayout();
    }

    /// <summary>What the package contains, where it goes next and the folder it is in: too much for the status line.</summary>
    private static (Form Dialog,Button Folder) BuildSupportNotice(string path,bool collected)
    {
        var (dialog,content,buttons)=NewDialog(Lang.T(collected?"supportBundleSaved":"supportBundleReportOnly"));
        content.Controls.Add(DialogText(string.Format(Lang.T("supportBundleWhere"),path)));
        content.Controls.Add(DialogText(Lang.T(collected?"supportBundleContents":"supportBundleContentsReport")));
        var next=DialogText(Lang.T("supportBundleNext"));next.Font=UiFont(10,FontStyle.Bold);content.Controls.Add(next);
        var close=DialogButton(Lang.T("close"),DialogResult.Cancel);
        var folder=DialogButton(Lang.T("openFolder"));folder.Click+=(_,_)=>ShowInExplorer(path);
        var discord=DialogButton(Lang.T("discordOpen"));discord.Click+=(_,_)=>{try{Community.OpenDiscord();}catch(BackendError){}};
        buttons.Controls.AddRange([close,folder,discord]);dialog.CancelButton=close;dialog.AcceptButton=folder;
        FinishDialog(dialog,content,buttons);
        return (dialog,folder);
    }
    internal static void ShowInExplorer(string path)
    {
        var start=new ProcessStartInfo("explorer.exe") {UseShellExecute=false};
        start.Arguments=(File.Exists(path)?"/select,":"")+"\""+path+"\"";
        try{using var process=Process.Start(start);}
        catch(Exception error)when(error is System.ComponentModel.Win32Exception or IOException){}
    }

    private bool Confirm(string key,params object[] values)
    {
        string text=string.Format(Lang.T(key),values);
        if(testing)return testConfirm?.Invoke(key)??true;
        return MessageBox.Show(this,text,Lang.T("app"),MessageBoxButtons.YesNo,MessageBoxIcon.Question)==DialogResult.Yes;
    }
    /// <summary>For a result that matters and is longer than the status line.</summary>
    private void Tell(string text)
    {
        if(!testing)MessageBox.Show(this,text,Lang.T("app"),MessageBoxButtons.OK,MessageBoxIcon.Information);
    }

    // --- Mouse wheel ---
    /// <summary>The wheel scrolls the page; it changes a value only in an opened list.</summary>
    private static void ScrollInsteadOfChange(Control control)=>control.MouseWheel+=(_,e)=>
    {
        if(control is ComboBox {DroppedDown:true})return;
        if(e is HandledMouseEventArgs handled)handled.Handled=true;
        for(Control? parent=control.Parent;parent!=null;parent=parent.Parent)
            if(parent is ScrollableControl {AutoScroll:true} page)
            {
                page.AutoScrollPosition=new Point(-page.AutoScrollPosition.X,-page.AutoScrollPosition.Y-e.Delta);
                return;
            }
    };

    // --- Small screens ---
    private PictureBox headerLogo=null!;
    private Label headerMotto=null!;
    private Rectangle ScreenArea=>testScreen??Screen.FromControl(this).WorkingArea;
    private void FitSmallScreen(Rectangle area)
    {
        if(area.Height>=Px(800))return;
        headerMotto.Visible=false;headerLogo.Size=new Size(Px(120),Px(40));
        headerBar.Padding=new Padding(Px(16),Px(4),Px(16),Px(4));
        body.Padding=new Padding(Px(10),Px(4),Px(10),Px(4));
    }
    private bool fittingList;
    /// <summary>On a low window the list of open lobbies gives way first, down to four rows.</summary>
    private void FitDirectoryList()
    {
        if(fittingList||homePage?.Controls.OfType<Panel>().FirstOrDefault(panel=>panel.AutoScroll) is not Panel scroll
            ||scroll.ClientSize.Height<=0||scroll.Controls.Count==0)return;
        fittingList=true;
        try
        {
            int line=directoryGames.Font.Height,fourRows=line+Px(10)+4*(line+Px(4))+Px(4);
            int others=scroll.Controls[0].Height-directoryGames.Height;
            int height=Math.Clamp(scroll.ClientSize.Height-others,fourRows,Math.Max(fourRows,Px(200)));
            if(directoryGames.Height!=height)directoryGames.Height=height;
        }
        finally{fittingList=false;}
    }

    // --- Pages, buttons and Cancel while something runs ---
    private readonly List<Button> exclusiveButtons=[];
    private Button helpDiagnostics=null!;
    // The settings of the next start can be changed while the game runs; saving waits for its end.
    private bool Editable=>!busy||gameRunning;
    private void UpdatePages()
    {
        tabs.Enabled=Editable||internetOperation;language.Enabled=Editable;
        foreach(TabPage page in tabs.TabPages)page.Enabled=Editable||(internetOperation&&page==homePage);
        foreach(var button in exclusiveButtons)button.Enabled=!busy;
        lanDiscoveryPort.Enabled=!busy;
        UpdateCancelButton();
    }
    private readonly System.Windows.Forms.Timer cancelDelay=new() {Interval=800};
    private bool operationCancellable;
    private void UpdateCancelButton()
    {
        // Not at once: most operations end before anyone could read the button. A lobby has its own one in the header.
        cancelButton.Visible=busy&&operationCancellable&&!cancelDelay.Enabled&&!gameRunning&&!internetOperation
            &&(tabs.Visible||setup.Visible||settingsRecovery.Visible);
        cancelButton.Enabled=!cancelRequested;
    }
    private static string Amount(string phase,long current,long total)
    {
        const double mega=1048576,giga=1073741824;
        if(phase is "copy" or "verify"&&total>0)return "  "+(current/giga).ToString("0.0")+" / "+(total/giga).ToString("0.0")+" GB";
        // Below that it is the update list, not the download itself.
        if(phase=="update_download"&&total>=10*mega)return "  "+(current/mega).ToString("0")+" / "+(total/mega).ToString("0")+" MB";
        return "";
    }
    private Control? focusBeforeBusy,focusWhileBusy;
    /// <summary>Disabling the pages moves the focus to the footer; the next Enter would open the browser there.</summary>
    private void RestoreFocus()
    {
        var before=focusBeforeBusy;focusBeforeBusy=null;
        if(before==null||before.IsDisposed)return;
        if(ActiveControl!=focusWhileBusy&&ActiveControl is {CanSelect:true})return; // Chosen by the player meanwhile.
        Control? target=before.CanSelect?before:settingsTabs.Visible?settingsTabs:tabs.Visible?tabs:null;
        if(target!=null)ActiveControl=target;
    }

    // --- Match running ---
    private void ExplainTray()
    {
        if(trayExplanations++>0||testing)return;
        tray.ShowBalloonTip(10000,Lang.T("app"),Lang.T("closeGame"),ToolTipIcon.Info);
    }
    private bool readOnlyBesideGame;
    /// <summary>Reads only, so it may run beside the backend that looks after the running game.</summary>
    private Task<JsonElement> RunReadOnly(string action)=>testing&&testUiBackend!=null||!readOnlyBesideGame?RunUiBackend(action,new {}):
        Backend.Run(action,new {},_=>{},trackOperation:false,cancellationToken:backgroundLifetime.Token);
    private async Task DiagnosticsDuringGame()
    {
        if(readOnlyBesideGame)return;
        readOnlyBesideGame=true;helpDiagnostics.Enabled=false;status.Text=Lang.T("working");
        try
        {
            await Diagnostics();
            if(gameRunning)status.Text=Lang.T("running");
        }
        catch(Exception error){if(!IsDisposed)ShowError(error);}
        finally{readOnlyBesideGame=false;if(!IsDisposed)helpDiagnostics.Enabled=true;}
    }

    // --- Player name ---
    private readonly FlowLayoutPanel nameHint=new() {AutoSize=true,Dock=DockStyle.Top,Margin=new Padding(0,0,0,6),Visible=false};
    private readonly LinkLabel nameSuggestion=new() {AutoSize=true,Margin=new Padding(0,0,0,2)};
    private void BuildNameHint(TableLayoutPanel home)
    {
        var text=Label("playerOnlineHint");text.Margin=new Padding(0,0,10,2);text.ForeColor=Color.FromArgb(137,87,15);
        nameHint.Controls.Add(text);nameHint.Controls.Add(nameSuggestion);Add(home,nameHint);
        nameSuggestion.LinkClicked+=(_,_)=>{if(player.Enabled)player.Text=OnlineName(player.Text);};
        player.TextChanged+=(_,_)=>UpdateNameHint();
    }
    private void UpdateNameHint()
    {
        string name=player.Text.Trim(),online=OnlineName(name);
        nameHint.Visible=crossplayAvailable&&!singlePlayerOnly&&name.Length>0&&name!=online;
        nameSuggestion.Visible=online.Length>0;
        nameSuggestion.Text=string.Format(Lang.T("playerOnlineUse"),online);
    }
    /// <summary>The nearest name WePlay Online accepts (crossplay_late_join.usable_name: 1 to 24 printable ASCII characters).</summary>
    internal static string OnlineName(string name)
    {
        var result=new StringBuilder();
        foreach(char c in name.Trim().Normalize(NormalizationForm.FormC))
        {
            string? known=c switch {'ä'=>"ae",'ö'=>"oe",'ü'=>"ue",'Ä'=>"Ae",'Ö'=>"Oe",'Ü'=>"Ue",'ß'=>"ss",'æ'=>"ae",'Æ'=>"Ae",'œ'=>"oe",'Œ'=>"Oe",
                'ø'=>"o",'Ø'=>"O",'å'=>"a",'Å'=>"A",'ł'=>"l",'Ł'=>"L",'đ'=>"d",'Đ'=>"D",'ı'=>"i",'þ'=>"th",'Þ'=>"Th",'ð'=>"d",'Ð'=>"D",_=>null};
            if(known!=null)result.Append(known);
            else foreach(char part in c.ToString().Normalize(NormalizationForm.FormD))
                if(part is >=' ' and <='~')result.Append(part);
        }
        string text=result.ToString().Trim();
        return text.Length>24?text[..24].TrimEnd():text;
    }

    /// <summary>A section that opens and closes. A check box would look like a setting that can be switched on.</summary>
    private sealed class ExpandLink : LinkLabel
    {
        private string caption="";
        private bool open;
        internal event EventHandler? CheckedChanged;
        internal ExpandLink()
        {
            AutoSize=true;LinkBehavior=LinkBehavior.HoverUnderline;AccessibleRole=AccessibleRole.OutlineButton;
            LinkClicked+=(_,_)=>Checked=!Checked;
        }
        [System.ComponentModel.DesignerSerializationVisibility(System.ComponentModel.DesignerSerializationVisibility.Hidden)]
        internal bool Checked
        {
            get=>open;
            set{if(open==value)return;open=value;Text=caption;CheckedChanged?.Invoke(this,EventArgs.Empty);}
        }
        [System.Diagnostics.CodeAnalysis.AllowNull]
        public override string Text
        {
            get=>base.Text;
            set
            {
                caption=value??"";base.Text=(open?"\u25BE  ":"\u25B8  ")+caption;
                AccessibleName=caption;AccessibleDescription=Lang.T(open?"sectionOpen":"sectionClosed");
            }
        }
        protected override void OnKeyDown(KeyEventArgs e)
        {
            if(e.KeyCode==Keys.Space){Checked=!Checked;e.Handled=true;}
            base.OnKeyDown(e);
        }
    }
}
