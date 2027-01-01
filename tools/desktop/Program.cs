using System.Diagnostics;
using System.Globalization;
using System.Reflection;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

namespace S7Desktop;

internal static class Program
{
    public static string AppRoot => AppContext.BaseDirectory.TrimEnd(Path.DirectorySeparatorChar);
    internal static string DisplayVersion(string version)
    {
        string value=version.Split('+')[0];
        if(value=="2.0.0-rc4.0")return "rc4.00";
        if(value=="2.0.0-rc4.1")return "rc4.01";
        if(value=="2.0.0-rc4.2")return "rc4.02";
        if(value=="2.0.0-rc4.3")return "rc4.03";
        if(value=="2.0.0-rc4.4")return "rc4.04";
        if(value=="2.0.0-rc4.5")return "rc4.05";
        if(value=="2.0.0-rc4.6")return "rc4.06";
        if(value=="2.0.0-rc4.7")return "rc4.07";
        if(value=="2.0.0-rc4.8")return "rc4.08";
        if(value=="2.0.0-rc4.9")return "rc4.09";
        int marker=value.IndexOf("-rc",StringComparison.OrdinalIgnoreCase);
        return marker>=0?value[(marker+1)..].ToLowerInvariant():value;
    }
    internal static string ReleaseVersion => DisplayVersion(Assembly.GetExecutingAssembly()
        .GetCustomAttribute<AssemblyInformationalVersionAttribute>()?.InformationalVersion.Split('+')[0]
        ?? Assembly.GetExecutingAssembly().GetName().Version?.ToString() ?? "");
    // One Windows prompt per launcher start instead of one per network rule, per room and per
    // game start: the launcher (and with it the game it starts) runs elevated. Self-test,
    // uninstall and WEPLAY_NO_ELEVATE=1 (lab/test runs) keep the unelevated path.
    private static bool KeepsRights(string[] args) => args.Contains("--self-test") || args.Contains("--uninstall")
        || Environment.GetEnvironmentVariable("WEPLAY_NO_ELEVATE") == "1";
    private static bool NeedsElevation(string[] args)
    {
        if (KeepsRights(args)) return false;
        using var identity = System.Security.Principal.WindowsIdentity.GetCurrent();
        return !new System.Security.Principal.WindowsPrincipal(identity)
            .IsInRole(System.Security.Principal.WindowsBuiltInRole.Administrator);
    }
    private static int RelaunchElevated(string[] args)
    {
        try
        {
            var start = new ProcessStartInfo(Environment.ProcessPath ?? Path.Combine(AppRoot, "S7Launcher.exe"))
            { UseShellExecute = true, Verb = "runas", WorkingDirectory = AppRoot };
            foreach (var argument in args) start.ArgumentList.Add(argument);
            start.ArgumentList.Add(FolderAccess.Checked);
            using var process = Process.Start(start);
            return 0;
        }
        catch (System.ComponentModel.Win32Exception)
        {
            MessageBox.Show(Lang.T("adminDeclined"), Lang.T("app"), MessageBoxButtons.OK, MessageBoxIcon.Information);
            return 1;
        }
    }
    internal static string FolderKey => Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(AppRoot.ToLowerInvariant())))[..24];
    // A second start brings the running window to the front instead of ending without a word.
    private static int AlreadyRunning()
    {
        if (!RunningWindow.Show(TimeSpan.FromSeconds(3)))
            MessageBox.Show(Lang.T("alreadyRunning"), Lang.T("app"), MessageBoxButtons.OK, MessageBoxIcon.Information);
        return 1;
    }
    [STAThread]
    private static int Main(string[] args)
    {
        ApplicationConfiguration.Initialize();
        string key = FolderKey;
        Lang.Load(AppRoot);
        // First of all and without a dialog: a waiting launcher would keep S7Launcher.exe in use
        // while the update replaces it. The update shows its own window and starts WePlay again.
        if (RunningWindow.Exists("Local\\S7Launcher-Update-" + key)) return 1;
        bool window = !args.Contains("--self-test") && !args.Contains("--uninstall");
        // Before the administrator question: it would be asked for nothing.
        if (window && RunningWindow.Exists("Local\\S7Launcher-" + key)) return AlreadyRunning();
        if (!KeepsRights(args) && !args.Contains(FolderAccess.Checked) && !FolderAccess.Confirm(AppRoot, key)) return 1;
        if (NeedsElevation(args)) return RelaunchElevated(args);
        using var single = new Mutex(true, "Local\\S7Launcher-" + key, out bool first);
        using var updateGuard = new Mutex(false, "S7Launcher-Install");
        if (!first && !args.Contains("--self-test")) return window ? AlreadyRunning() : 1;
        if (args.Length == 2 && args[0] == "--self-test") return MainForm.SelfTest(args[1]);
        if (args.Contains("--uninstall")) return UninstallWindow.Run(args.Contains("--quiet"));
        Application.Run(new MainForm(args.Contains("--setup")));
        return 0;
    }
}

internal static class Lang
{
    private static Dictionary<string,string> en = Read("en"), de = Read("de");
    public static string Current { get; private set; } = CultureInfo.CurrentUICulture.TwoLetterISOLanguageName == "de" ? "de" : "en";
    public static string T(string key) => Names((Current == "de" ? de : en).GetValueOrDefault(key, en.GetValueOrDefault(key, key)));
    /// <summary>{@key} stands for the label of a control, so a text and the button it names cannot drift apart.</summary>
    private static string Names(string text) => !text.Contains("{@") ? text
        : System.Text.RegularExpressions.Regex.Replace(text, @"\{@(\w+)\}", match => T(match.Groups[1].Value).TrimEnd('…'));
    public static Dictionary<string,string> Read(string name)
    {
        using Stream stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("S7Launcher.Strings." + name + ".json")!;
        return JsonSerializer.Deserialize<Dictionary<string,string>>(stream)!;
    }
    public static void Load(string root)
    {
        try
        {
            string path = Path.Combine(root,"State","language.json");
            if (File.Exists(path) && new FileInfo(path).Length < 4096)
            {
                string? value = JsonSerializer.Deserialize<Dictionary<string,string>>(File.ReadAllText(path))?.GetValueOrDefault("language");
                if (value is "de" or "en") Current = value;
            }
        }
        catch (Exception error) when (error is IOException or JsonException or UnauthorizedAccessException) { }
    }
    public static void Set(string value, bool persist)
    {
        if (value is not ("de" or "en")) throw new ArgumentException(nameof(value));
        Current = value;
        if (persist)
        {
            for(DirectoryInfo? directory=new DirectoryInfo(Program.AppRoot);directory!=null;directory=directory.Parent)
                if((directory.Attributes&FileAttributes.ReparsePoint)!=0)throw new IOException("Invalid application folder");
            string folder = Path.Combine(Program.AppRoot,"State"); Directory.CreateDirectory(folder);
            string target = Path.Combine(folder,"language.json"), temporary = target + ".tmp";
            if ((File.GetAttributes(folder) & FileAttributes.ReparsePoint) != 0) throw new IOException("Invalid state folder");
            File.WriteAllText(temporary, JsonSerializer.Serialize(new { language = value }), Encoding.UTF8);
            File.Move(temporary,target,true);
        }
    }
}

internal sealed class BackendError(string code, string details) : Exception(details)
{
    public string Code { get; } = code;
}

internal static class Shortcuts
{
    private static IEnumerable<string> Locations()
    {
        yield return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory),"Settlers 7 WePlay Edition.lnk");
        yield return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.StartMenu),"Programs","Settlers 7 WePlay Edition.lnk");
    }
    public static Task EnsureMissingAsync()
    {
        var done=new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        var worker=new Thread(()=>{try{Create(onlyMissing:true);done.SetResult();}catch(Exception error){done.SetException(error);}}) {IsBackground=true};
        worker.SetApartmentState(ApartmentState.STA);worker.Start();return done.Task;
    }
    public static void Create(bool onlyMissing=false)
    {
        string[] paths=Locations().Where(path=>!onlyMissing||!File.Exists(path)).ToArray();
        if(paths.Length==0)return;
        Type? type = Type.GetTypeFromProgID("WScript.Shell"); if (type == null) return;
        dynamic shell;
        try{shell=Activator.CreateInstance(type)!;}catch(System.Runtime.InteropServices.COMException){return;}
        foreach (string path in paths)
        {
            try
            {
                Directory.CreateDirectory(Path.GetDirectoryName(path)!);
                dynamic link = shell.CreateShortcut(path);
                // A same-named unrelated shortcut is kept.
                if (File.Exists(path) && !string.Equals((string)link.TargetPath, Environment.ProcessPath, StringComparison.OrdinalIgnoreCase)) continue;
                link.TargetPath = Environment.ProcessPath!; link.WorkingDirectory = Program.AppRoot;
                link.IconLocation = Environment.ProcessPath!; link.Description = "Settlers 7: WePlay Edition"; link.Save();
                System.Runtime.InteropServices.Marshal.FinalReleaseComObject(link);
            }
            catch(Exception error)when(error is IOException or UnauthorizedAccessException or System.Runtime.InteropServices.COMException){ }
        }
        System.Runtime.InteropServices.Marshal.FinalReleaseComObject(shell);
    }
    public static void RemoveOwn()
    {
        Type? type = Type.GetTypeFromProgID("WScript.Shell"); if (type == null) return;
        dynamic shell = Activator.CreateInstance(type)!;
        foreach (string path in Locations()) if (File.Exists(path))
        {
            dynamic link = shell.CreateShortcut(path);
            if (string.Equals((string)link.TargetPath, Environment.ProcessPath, StringComparison.OrdinalIgnoreCase)) File.Delete(path);
        }
    }
}

internal sealed record Item(string Key, string Label) { public override string ToString() => Label; }

internal sealed partial class MainForm : Form
{
    private readonly bool testing;
    private bool busy, gameRunning, loading, forceSetup, recoverState, cancelRequested,updateExit;
    private bool updatesSupported,updateChecking,remoteUpdateAvailable;
    private bool visualDetailAvailable;
    private bool midsummerToneAvailable;
    private long remoteUpdateSequence;
    private string updateMessageKey="updateAutomatic",remoteUpdateVersion="";
    private string? lastUpdateFailure;
    private readonly Label updateLastOutcome=new() { AutoSize=true,MaximumSize=new Size(880,0),ForeColor=Color.Firebrick,Visible=false };
    private readonly Label updateNotice=new() { AutoSize=true,MaximumSize=new Size(880,0) };
    private readonly Label homeUpdateNotice=new() { AutoSize=true,MaximumSize=new Size(600,0) };
    private readonly Label homeUpdateFailure=new() { AutoSize=true,MaximumSize=new Size(880,0),ForeColor=Color.Firebrick,Visible=false };
    private readonly TextBox updateNotes=new() { Multiline=true,ReadOnly=true,Dock=DockStyle.Top,Height=150,ScrollBars=ScrollBars.Vertical };
    private Button updateCheck=null!,updateInstall=null!,homeUpdateInstall=null!;
    private readonly ComboBox updateChannelChoice=Combo();
    private string updateChannel="stable";
    private bool updateChannelLoaded;
    // Opt-in version selection: any signed release of the channel, older ones included.
    private readonly ExpandLink updateShowVersions=new();
    private readonly ComboBox updateVersionChoice=Combo();
    private readonly Label updateVersionsNotice=new() { AutoSize=true,MaximumSize=new Size(880,0) };
    private TableLayoutPanel updateVersionsPanel=null!;
    private Button updateVersionsRefresh=null!,updateVersionInstall=null!;
    private bool updateVersionsLoading,updateVersionsIncomplete;
    private string updateVersionsKey="updateVersionsLoading";
    private List<(long Sequence,string Label,bool Installed)> updateVersions=[];
    private LinkLabel globalUpdateLink=null!;
    private LinkLabel startupDiagnosticsLink=null!;
    private JsonElement snapshot;
    private readonly List<JsonElement> screens = [];
    private string lastError = "";
    private readonly Dictionary<Control,string> labels = [];
    private readonly Panel body = new() { Dock = DockStyle.Fill, Padding = new Padding(20) };
    private readonly Panel setup = new() { Dock = DockStyle.Fill };
    private readonly TabControl tabs = new() { Dock = DockStyle.Fill, Padding = new Point(16,8) };
    private readonly ComboBox language = Combo();
    private readonly ToolTip statusTip = new();
    private readonly Label status = new() { Dock = DockStyle.Fill, AutoEllipsis = true, TextAlign = ContentAlignment.MiddleLeft };
    private readonly Label releaseVersion = new() { AutoSize = true, Margin = new Padding(10,0,18,0), Anchor = AnchorStyles.None, ForeColor = Color.DimGray, Text = Program.ReleaseVersion };
    private readonly ProgressBar progress = new() { Dock = DockStyle.Top, Height = 6, Visible = false };
    private readonly ComboBox source = Combo();
    private readonly TextBox destination = new() { ReadOnly = true, Dock = DockStyle.Fill };
    private readonly Label setupNotice = new() { AutoSize = true, MaximumSize = new Size(850,0) };
    private readonly TextBox setupDetails = new() { Multiline = true, ReadOnly = true, Height = 108,
        ScrollBars = ScrollBars.Vertical, Visible = false };
    private Button setupHelp = null!;
    private string? setupErrorCode;
    private readonly Button installButton, cancelButton;
    private readonly CheckBox setupNetwork = new() { AutoSize = true, Checked = true };
    private readonly Label homeTitle = new() { AutoSize = true, Margin = new Padding(0,0,0,4), Font = UiFont(22,FontStyle.Bold) };
    private readonly Label homeInfo = new() { AutoSize = true, Margin = Padding.Empty, MaximumSize = new Size(850,0) };
    private readonly TextBox player = new() { Dock = DockStyle.Fill, MaxLength = 24 };
    private const int DefaultLanDiscoveryPort=9112;
    private readonly NumericUpDown lanDiscoveryPort = new() {Minimum=1024,Maximum=65535,Value=DefaultLanDiscoveryPort,Width=110};
    private int savedLanDiscoveryPort=DefaultLanDiscoveryPort;
    private string internetStage = "connecting";
    private LinkLabel discordLink = null!;
    private bool internetOperation, internetAvailable;
    private readonly Label lanNotice = new() { AutoSize = true, MaximumSize = new Size(850,0) };
    private readonly ComboBox renderer = Combo(), gpu = Combo(), monitor = Combo(), window = Combo(), resolution = Combo();
    private readonly Dictionary<string,string> windowedResolutions=new(StringComparer.Ordinal);
    private bool rebuildingResolutions;
    private readonly CheckBox keepDisplay = new() { AutoSize = true }, simple = new() { AutoSize = true };
    private readonly CheckBox anisotropicFiltering = new() { AutoSize = true };
    private readonly TrackBar detailLevel = new() { Minimum=0,Maximum=1,TickFrequency=1,LargeChange=1,SmallChange=1 };
    private static readonly int[] detailPercentages=[0,50,100,150,200,400];
    private readonly CheckBox linkShadowRange = new() { AutoSize = true };
    private readonly CheckBox detailedShadows = new() { AutoSize = true };
    private readonly CheckBox extendedShadowRange = new() { AutoSize = true };
    private readonly CheckBox midsummerTone = new() { AutoSize = true };
    private readonly ComboBox antialiasing = Combo();
    private readonly CheckBox contactShadows = new() { AutoSize = true };
    private readonly CheckBox ultraShadows = new() { AutoSize = true };
    private readonly CheckBox maximumFx = new() { AutoSize = true };
    private string RendererMode => (renderer.SelectedItem as Item)?.Key ?? "dxvk";

    private void SetRendererModes(IEnumerable<string> modes, string selected)
    {
        renderer.Items.Clear();
        // The recommended mode stands first; an unknown saved mode still falls back to DXVK.
        foreach (string mode in modes.OrderBy(mode=>mode=="on12"?0:1))
        {
            string? label=mode switch { "dxvk"=>"rendererDxvk", "async"=>"rendererAsync",
                "gplasync"=>"rendererGplAsync", "native"=>"rendererNative", "on12"=>"rendererOn12", _=>null };
            if(label!=null)renderer.Items.Add(new Item(mode,Lang.T(label)));
        }
        renderer.SelectedIndex=renderer.Items.Count>0?0:-1;
        foreach(string key in new[]{"dxvk",selected})
            for(int index=0;index<renderer.Items.Count;index++)
                if(renderer.Items[index] is Item item&&item.Key==key)renderer.SelectedIndex=index;
    }
    private readonly Dictionary<string,ComboBox> qualities = [];
    private readonly Dictionary<string,CheckBox> effects = [];
    private readonly Dictionary<Control,string> accessibleFields = [];
    private readonly TextBox details = new() { Multiline = true, ReadOnly = true, Dock = DockStyle.Top, Height = 120, ScrollBars = ScrollBars.Vertical };
    private readonly NotifyIcon tray = new() { Visible = false };
    private readonly ContextMenuStrip trayMenu = new();
    private readonly ToolStripMenuItem trayRestore = new(), trayExit = new();
    // Three top-level tabs: Start, Settings (sections as sub-pages) and Help.
    private TabPage homePage = null!, settingsPage = null!, helpPage = null!;
    private TabPage graphicsPage = null!, networkPage = null!, updatesPage = null!, communityPage = null!;
    private readonly TabControl settingsTabs = new() { Dock = DockStyle.Fill, Padding = new Point(14,6) };
    private bool automaticMenuHeight = true;
    private bool singlePlayerOnly;
    private bool compatSmaaAvailable;
    private bool suspendedSmaa,changingAntialiasingChoices;
    private bool AdvancedReshadeAvailable=>RendererMode=="dxvk"&&midsummerToneAvailable;
    private bool CanUseSmaa(string renderer)=>midsummerToneAvailable&&(renderer=="dxvk"||
        (compatSmaaAvailable&&renderer is ("async" or "gplasync")));
    private bool SmaaAvailable=>CanUseSmaa(RendererMode);
    private bool MaximumGraphicsAvailable=>AdvancedReshadeAvailable&&!singlePlayerOnly;
    private string AntialiasingMode=>(antialiasing.SelectedItem as Item)?.Key??"off";

    private void SetAntialiasingMode(string mode)
    {
        changingAntialiasingChoices=true;
        try
        {
            antialiasing.Items.Clear();
            antialiasing.Items.Add(new Item("off",Lang.T("antialiasingOff")));
            antialiasing.Items.Add(new Item("game",Lang.T("antialiasingGame")));
            if(SmaaAvailable)antialiasing.Items.Add(new Item("smaa",Lang.T("antialiasingSmaa")));
            antialiasing.SelectedIndex=mode=="off"?0:mode=="smaa"&&SmaaAvailable?2:1;
        }
        finally{changingAntialiasingChoices=false;}
    }
    private Button openGraphics = null!;

    public MainForm(bool initialSetup = false, bool test = false)
    {
        testing = test; forceSetup = initialSetup;
        // Windows text scaling: everything below is given for 100 % and enlarged once, when the layout resumes.
        SuspendLayout(); ScaleWithWindows(this); building=layoutContainers;
        foreach(Control container in new Control[]{body,setup,tabs,settingsTabs,settingsRecovery,startupFailure})Quiet(container);
        Text = Lang.T("app"); Font = UiFont(10); BackColor = Color.White;
        ClientSize = new Size(1020,800); MinimumSize = new Size(880,620); StartPosition = FormStartPosition.CenterScreen;
        using(var iconStream=Assembly.GetExecutingAssembly().GetManifestResourceStream("WePlay.Icon.ico"))
            if(iconStream!=null)Icon=new Icon(iconStream);
        tray.Icon=Icon;
        var header = Quiet(new TableLayoutPanel { Dock = DockStyle.Top, AutoSize = true, Padding = new Padding(22,10,22,8), ColumnCount = 4, RowCount = 2 });headerBar=header;
        header.RowStyles.Add(new RowStyle(SizeType.AutoSize)); header.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        header.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100)); header.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize)); header.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize)); header.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute,150));
        var title = new PictureBox { SizeMode=PictureBoxSizeMode.Zoom, Dock=DockStyle.Left, Width=162, Height=54,
            AccessibleName=Lang.T("app"), Margin=Padding.Empty };headerLogo=title;
        using(var logoStream=Assembly.GetExecutingAssembly().GetManifestResourceStream("WePlay.Logo.png"))
            if(logoStream!=null)title.Image=new Bitmap(logoStream);
        header.Controls.Add(title,0,0);
        header.Controls.Add(releaseVersion,2,0);
        language.Items.AddRange([new Item("de","Deutsch"),new Item("en","English")]); language.SelectedIndex = Lang.Current == "de" ? 0 : 1;
        language.Dock=DockStyle.None;language.Anchor=AnchorStyles.Left|AnchorStyles.Right;
        accessibleFields[language]="language";header.Controls.Add(language,3,0);
        var motto=new Label { AutoSize=true,ForeColor=Color.DimGray,Font=UiFont(9),Margin=new Padding(0,6,0,0) };headerMotto=motto;
        Bind(motto,"motto");header.Controls.Add(motto,0,1);header.SetColumnSpan(motto,4);
        var footer = Quiet(new TableLayoutPanel { Dock = DockStyle.Bottom, AutoSize = true, Padding = new Padding(22,2,22,2),ColumnCount=6,RowCount=2 });
        footer.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));footer.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));footer.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        footer.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        footer.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        footer.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        footer.RowStyles.Add(new RowStyle(SizeType.AutoSize));footer.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        discordLink=new LinkLabel { Dock=DockStyle.Fill, AutoSize=true, TextAlign=ContentAlignment.MiddleRight,
            AccessibleDescription=Community.DiscordUrl };
        var discordCommunity=Quiet(new TableLayoutPanel { AutoSize=true,Dock=DockStyle.Fill,ColumnCount=2,Margin=new Padding(10,0,0,0) });
        discordCommunity.Controls.Add(new PictureBox { Image=discordSymbol,Size=new Size(22,22),SizeMode=PictureBoxSizeMode.Zoom,
            Anchor=AnchorStyles.Left,Margin=Padding.Empty },0,0);
        discordCommunity.Controls.Add(discordLink,1,0);
        Bind(discordLink,"discordOpen");discordLink.LinkClicked+=(_,_)=>
        {try{Community.OpenDiscord();}catch(BackendError error){status.Text=Lang.T(error.Code);}};
        var coffeeLink=new LinkLabel { Text="Buy me a coffee",AutoSize=true,Dock=DockStyle.Fill,
            TextAlign=ContentAlignment.MiddleLeft,Image=coffeeSymbol,ImageAlign=ContentAlignment.MiddleLeft,
            Padding=new Padding(30,4,10,4),Margin=new Padding(16,3,0,3),BackColor=Color.FromArgb(255,221,0),
            LinkColor=Color.FromArgb(13,12,34),ActiveLinkColor=Color.FromArgb(13,12,34),
            VisitedLinkColor=Color.FromArgb(13,12,34),AccessibleDescription=Community.CoffeeUrl };
        coffeeLink.LinkClicked+=(_,_)=>
        {try{Community.OpenCoffee();}catch(BackendError error){status.Text=Lang.T(error.Code);}};
        globalUpdateLink=new LinkLabel { AutoSize=true,Dock=DockStyle.Fill,TextAlign=ContentAlignment.MiddleRight,Padding=new Padding(12,0,0,0),Visible=false };
        globalUpdateLink.LinkClicked+=async (_,_)=>await Guard(InstallUpdate);
        startupDiagnosticsLink=new LinkLabel {AutoSize=true,Visible=false,Anchor=AnchorStyles.Left};
        Bind(startupDiagnosticsLink,"diagnostics");startupDiagnosticsLink.LinkClicked+=async (_,_)=>await Guard(Diagnostics);
        // One Cancel for every operation that can be stopped, directly under the progress bar.
        cancelButton=new Button {AutoSize=true,MinimumSize=new Size(110,28),Anchor=AnchorStyles.Right,Margin=new Padding(8,1,0,1),Visible=false};
        Bind(cancelButton,"cancel");cancelButton.Click+=(_,_)=>RequestCancellation();
        cancelDelay.Tick+=(_,_)=>{cancelDelay.Stop();UpdateCancelButton();};
        accessibleFields[progress]="progressName";
        // The line is short; what does not fit is readable with the mouse and by a screen reader.
        status.TextChanged+=(_,_)=>statusTip.SetToolTip(status,status.Text);
        footer.Controls.Add(progress,0,0);footer.SetColumnSpan(progress,6);
        footer.Controls.Add(status,0,1);footer.Controls.Add(cancelButton,1,1);footer.Controls.Add(startupDiagnosticsLink,2,1);
        footer.Controls.Add(globalUpdateLink,3,1);footer.Controls.Add(discordCommunity,4,1);
        footer.Controls.Add(coffeeLink,5,1);footerLinks.AddRange([discordCommunity,coffeeLink]);
        Controls.Add(body); Controls.Add(footer); Controls.Add(header);
        body.Controls.Add(tabs); body.Controls.Add(setup);
        installButton=Button("install",InstallGame,true);
        BuildSetup(); BuildTabs(); BuildSettingsRecovery(); BuildStartupFailure();
        PauseWhileSwitching(tabs);PauseWhileSwitching(settingsTabs);
        tabs.SelectedIndexChanged += (_,_) => { if(IsHandleCreated) BeginInvoke((Action)FitMenuHeight); };
        Size sizeBeforeDrag=Size;
        ResizeBegin+=(_,_)=>sizeBeforeDrag=Size;
        ResizeEnd+=(_,_)=>{if(Size!=sizeBeforeDrag)automaticMenuHeight=false;};
        tabs.Visible=false;
        language.SelectedIndexChanged+=(_,_)=>ChangeLanguage();
        tray.DoubleClick += (_,_) => RestoreWindow();
        trayRestore.Click+=(_,_)=>RestoreWindow();trayExit.Click+=(_,_)=>Close();
        trayMenu.Items.AddRange([trayRestore,trayExit]);tray.ContextMenuStrip=trayMenu;
        Resize += (_,_) => { if (gameRunning && WindowState == FormWindowState.Minimized) { ShowInTaskbar = false; tray.Visible = true; } };
        FormClosing += async (_,e) =>
        {
            if(updateExit)return;
            if (gameRunning) { e.Cancel = true; WindowState = FormWindowState.Minimized; ShowInTaskbar = false; tray.Visible = true; ExplainTray(); }
            else if (busy)
            {
                e.Cancel = true;bool making=makingRemasterData;
                if (cancelRequested||MessageBox.Show(this,Lang.T(making?"closeRemasterData":"closeBusy"),Lang.T("app"),MessageBoxButtons.YesNo,MessageBoxIcon.Question)!=DialogResult.Yes) return;
                // The answer may come after the end of the operation it was about.
                closeAfterCancel=making;
                if(busy)RequestCancellation();else if(making)Close();
            }
            else if(GraphicsDirty&&!closeDraftApproved)
            {
                e.Cancel=true;if(closingDraft)return;closingDraft=true;bool accepted=false;
                await Guard(async()=>accepted=await ResolveGraphicsDraft());closingDraft=false;
                if(accepted&&!IsDisposed){closeDraftApproved=true;Close();}
            }
        };
        FormClosed += (_,_) => { tray.Dispose();trayMenu.Dispose();statusTip.Dispose();cancelDelay.Dispose();discordSymbol.Dispose();coffeeSymbol.Dispose(); };
        Shown += async (_,_) => { if (!testing) await Initialise(); };
        Load += (_,_) =>
        {
            Rectangle area=ScreenArea;FitSmallScreen(area);
            MinimumSize=new Size(Math.Min(MinimumSize.Width,area.Width-16),Math.Min(MinimumSize.Height,area.Height-16));
            Size=new Size(Math.Min(Width,area.Width-16),Math.Min(Height,area.Height-16));
            BeginInvoke((Action)FitMenuHeight);
        };
        ApplyLanguage();
        FinishBuild();
    }

    private void FitMenuHeight()
    {
        if(!Visible||WindowState==FormWindowState.Minimized)return;
        // The window grows for the full list where the screen allows it; only then the list gives way.
        if(automaticMenuHeight&&directoryGames.Height<Px(200))directoryGames.Height=Px(200);
        GrowToContent();FitDirectoryList();
    }
    private void GrowToContent()
    {
        if(!automaticMenuHeight||!Visible||WindowState!=FormWindowState.Normal)return;
        PerformLayout();
        Panel? scroll=setup.Visible?setup:ActiveScroll();
        if(scroll==null)return;
        scroll.PerformLayout();
        int extra=scroll.DisplayRectangle.Height-scroll.ClientSize.Height;
        if(extra<=0)return;
        Rectangle area=ScreenArea;
        int target=Math.Min(Height+extra+8,area.Height-16);
        if(target<=Height)return;
        Height=target;
        Top=Math.Clamp(Top,area.Top+8,Math.Max(area.Top+8,area.Bottom-Height-8));
        scroll.AutoScrollPosition=Point.Empty;
    }

    private static ComboBox Combo()
    {
        var combo=new ComboBox { DropDownStyle = ComboBoxStyle.DropDownList, Dock = DockStyle.Fill, IntegralHeight = false, DropDownHeight = 280 };
        ScrollInsteadOfChange(combo);return combo;
    }
    private void Bind(Control control,string key) { labels[control] = key; control.Text = Lang.T(key); }
    private Label Label(string key) { var result = new Label { AutoSize = true, Margin = new Padding(0,10,0,6), MaximumSize = new Size(900,0) }; Bind(result,key); return result; }
    private Button Button(string key,Func<Task> action,bool primary = false,bool exclusive=true)
    {
        var result = new Button { AutoSize = true, MinimumSize = new Size(150,38), Padding = new Padding(10,3,10,3), Margin = new Padding(0,6,10,6), FlatStyle = FlatStyle.Flat };
        result.FlatAppearance.BorderColor = Color.FromArgb(190,200,213);
        if (primary)
        {
            // Disabled, Windows draws dark text: on the blue it cannot be read.
            void Paint()=>result.BackColor = result.Enabled ? Color.FromArgb(30,91,164) : Color.FromArgb(238,240,243);
            result.ForeColor = Color.White; Paint(); result.EnabledChanged += (_,_) => Paint();
        }
        if (exclusive) exclusiveButtons.Add(result);
        Bind(result,key);result.Click+=async(_,_)=>{if(exclusive)await Guard(action);else await action();};return result;
    }
    private static FlowLayoutPanel Buttons(params Control[] controls)
    {
        var row = Quiet(new FlowLayoutPanel { AutoSize = true, Dock = DockStyle.Top, WrapContents = true, Margin = new Padding(0,8,0,8) });
        row.Controls.AddRange(controls); return row;
    }
    private static TableLayoutPanel Stack(Control host)
    {
        var result = Quiet(new TableLayoutPanel { AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink, Dock = DockStyle.Top, ColumnCount = 1, Padding = new Padding(14) });
        result.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100)); host.Controls.Add(result); return result;
    }
    private static void Add(TableLayoutPanel stack,Control control)
    {
        control.Anchor = AnchorStyles.Left | AnchorStyles.Right; stack.RowStyles.Add(new RowStyle(SizeType.AutoSize)); stack.Controls.Add(control,0,stack.RowCount++);
    }
    private Control Field(string key,Control value,Control? extra = null)
    {
        accessibleFields[value]=key;value.AccessibleName=Lang.T(key);
        var outer = Quiet(new TableLayoutPanel { Dock = DockStyle.Top, AutoSize = true, ColumnCount = 2, Margin = new Padding(0,2,0,8) });
        accessibleFields[outer]=key;outer.AccessibleName=Lang.T(key);
        outer.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100)); outer.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        outer.RowStyles.Add(new RowStyle(SizeType.AutoSize)); outer.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        var label = Label(key); outer.Controls.Add(label,0,0); outer.SetColumnSpan(label,2);
        value.Margin = new Padding(0,0,10,3); outer.Controls.Add(value,0,1);
        if (extra != null) outer.Controls.Add(extra,1,1);
        return outer;
    }
    private void BuildSetup()
    {
        var scroll = Quiet(new Panel { Dock = DockStyle.Fill, AutoScroll = true }); setup.Controls.Add(scroll); var stack = Stack(scroll);
        var title = Label("setupTitle"); title.Font = UiFont(20,FontStyle.Bold); Add(stack,title); Add(stack,Label("setupIntro"));
        Add(stack,Field("source",source,Button("browseSource",BrowseSource)));
        Add(stack,Field("destination",destination,Button("change",BrowseDestination)));
        Add(stack,Label("storagePolicy"));
        setupHelp = Button("setupHelp", ToggleSetupHelp, exclusive:false);
        accessibleFields[setupDetails] = "details";
        Add(stack,Label("installInfo")); Add(stack,setupNotice);
        Bind(setupNetwork,"setupNetwork");Add(stack,setupNetwork);
        var networkInfo=Label("setupNetworkInfo");networkInfo.Margin=new Padding(20,0,0,6);networkInfo.ForeColor=Color.DimGray;Add(stack,networkInfo);
        setupBack=Button("setupBack",LeaveRepair,exclusive:false);setupBack.Visible=false;
        Add(stack,Buttons(installButton,setupBack,setupHelp,Button("diagnostics",Diagnostics)));
        Add(stack,setupDetails);
    }

    private Task ToggleSetupHelp()
    {
        setupDetails.Visible = !setupDetails.Visible;
        if (setupDetails.Visible)
        {
            RefreshSetupDetails();
            setupDetails.Focus();
        }
        return Task.CompletedTask;
    }

    private void RefreshSetupDetails()
    {
        setupDetails.Text = setupErrorCode is string code
            ? $"{Lang.T(code)}{Environment.NewLine}{code}{Environment.NewLine}{lastError}"
            : Lang.T("setupHelpIntro");
    }
    private TabPage Page(string key){var page=Quiet(new TabPage{BackColor=Color.White});Bind(page,key);return page;}
    private static Panel ScrollPanel(TabPage page){var scroll=Quiet(new Panel { Dock=DockStyle.Fill,AutoScroll=true });page.Controls.Add(scroll);return scroll;}
    private static Label Heading(Label label){label.Font=UiFont(12,FontStyle.Bold);return label;}
    private static Label Title(Label label){label.Font=UiFont(20,FontStyle.Bold);return label;}
    private readonly Label homeGraphics=new() { AutoSize=true,MaximumSize=new Size(600,0) };
    private TableLayoutPanel headerBar=null!;
    private Button startButton=null!,lanStartButton=null!,startCancel=null!;
    private FlowLayoutPanel startActionBar=null!;
    private Control playerField=null!;
    private readonly List<Control> lanOnly=[];

    private void BuildTabs()
    {
        homePage=Page("tabStart");settingsPage=Page("tabSettings");helpPage=Page("help");
        graphicsPage=Page("graphics");gameLanguagePage=Page("gameLanguage");networkPage=Page("network");updatesPage=Page("updates");communityPage=Page("community");
        tabs.TabPages.AddRange([homePage,settingsPage,helpPage]);
        settingsPage.Controls.Add(settingsTabs);
        settingsTabs.TabPages.AddRange([graphicsPage,gameLanguagePage,networkPage,updatesPage,communityPage]);
        BuildDirectoryList();BuildStartPage();BuildNetworkPage();BuildGraphicsPage();BuildGameLanguagePage();BuildHelpPage();BuildUpdatesPage();BuildCommunityPage();
        TrackGraphicsDraft();
    }

    private void BuildStartPage()
    {
        var page=ScrollPanel(homePage);page.Resize+=(_,_)=>FitDirectoryList();var home=Stack(page);
        Add(home,homeTitle);Add(home,homeInfo);Add(home,homeUpdateFailure);Add(home,maintenanceNotice);
        maintenanceNotice.LinkClicked+=(_,_)=>{tabs.SelectedTab=helpPage;maintenanceCleanup.Focus();helpPage.Controls.OfType<Panel>().FirstOrDefault()?.ScrollControlIntoView(maintenanceCleanup);};
        playerField=Field("player",player);Add(home,playerField);
        player.Dock=DockStyle.None;player.Anchor=AnchorStyles.Left;player.Width=320;
        var nameInfo=Label("playerInfo");nameInfo.ForeColor=Color.DimGray;nameInfo.Margin=new Padding(3,0,3,6);lanOnly.Add(nameInfo);Add(home,nameInfo);
        BuildNameHint(home);
        // Two starts: S7 (single player and WePlay Online) and, for History, the classic LAN game. Each start
        // enables only its own multiplayer entry in the game's main menu (mixed_lobby_choice.lua, menuEntries).
        startButton=Button("playButton",()=>Play(),true);
        lanStartButton=Button("lanPlayButton",()=>Play(sharedLan:true));lanOnly.Add(lanStartButton);
        lanStartButton.ForeColor=lanStartButton.FlatAppearance.BorderColor=Color.FromArgb(30,91,164);
        startCancel=Button("internetLeave",()=>{if(internetOperation&&!gameRunning)RequestCancellation();return Task.CompletedTask;},exclusive:false);
        startCancel.Visible=false;
        // The start button lives in the header so it is reachable from every tab.
        startActionBar=Buttons(startButton,lanStartButton,startCancel);startActionBar.WrapContents=false;startActionBar.Dock=DockStyle.None;startActionBar.Anchor=AnchorStyles.Right;startActionBar.Margin=new Padding(0,0,12,0);
        headerBar.Controls.Add(startActionBar,1,0);startActionBar.Visible=tabs.Visible;tabs.VisibleChanged+=(_,_)=>startActionBar.Visible=tabs.Visible;
        Add(home,ActionRow(Heading(Label("startGamesTitle")),directoryRefresh));
        directoryNotice.ForeColor=Color.DimGray;directoryGames.Margin=Padding.Empty;directoryNotice.Margin=new Padding(0,6,0,14);
        Add(home,directoryGames);Add(home,directoryNotice);
        openGraphics=Button("startGraphicsChange",()=>{ShowSettings(graphicsPage);return Task.CompletedTask;},exclusive:false);
        accessibleFields[openGraphics]="startGraphicsChangeName";
        Add(home,ActionRow(homeGraphics,openGraphics));
        homeUpdateInstall=Button("updateInstall",InstallUpdate,true);
        var updateDetails=Button("updateDetails",()=>{ShowSettings(updatesPage);return Task.CompletedTask;},exclusive:false);
        accessibleFields[updateDetails]="updateDetailsName";
        Add(home,ActionRow(homeUpdateNotice,homeUpdateInstall,updateDetails));
    }

    /// <summary>One line: what it is about on the left, its buttons at the right edge.</summary>
    private static TableLayoutPanel ActionRow(Control text,params Button[] buttons)
    {
        var row=Quiet(new TableLayoutPanel { AutoSize=true,Dock=DockStyle.Top,ColumnCount=1+buttons.Length,RowCount=1,Margin=new Padding(0,2,0,2) });
        row.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));
        text.Anchor=AnchorStyles.Left;text.Margin=new Padding(0,6,12,6);row.Controls.Add(text,0,0);
        for(int i=0;i<buttons.Length;i++)
        {
            row.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            buttons[i].Anchor=AnchorStyles.Right;buttons[i].Margin=new Padding(i==0?0:10,4,0,4);row.Controls.Add(buttons[i],i+1,0);
        }
        return row;
    }

    private void SelectPage(TabPage page){if(settingsTabs.TabPages.Contains(page))ShowSettings(page);else tabs.SelectedTab=page;}
    private void ShowSettings(TabPage section){tabs.SelectedTab=settingsPage;settingsTabs.SelectedTab=section;}
    private Panel? ActiveScroll()
    {
        var page=tabs.SelectedTab;
        if(page==settingsPage)page=settingsTabs.SelectedTab;
        return page?.Controls.OfType<Panel>().FirstOrDefault(panel=>panel.AutoScroll);
    }

    private void BuildNetworkPage()
    {
        var net=Stack(ScrollPanel(networkPage));
        Add(net,Title(Label("networkTitle")));Add(net,Label("networkIntro"));
        var permission=Button("lanPermission",Firewall);lanOnly.Add(permission);
        var permissionInfo=Label("lanTrouble");lanOnly.Add(permissionInfo);
        Add(net,permissionInfo);Add(net,Buttons(permission));
        // The LAN discovery port is rarely needed: hidden behind "Advanced".
        var advanced=new ExpandLink { Margin=new Padding(0,10,0,6) };Bind(advanced,"networkAdvanced");ScrollInsteadOfChange(lanDiscoveryPort);lanOnly.Add(advanced);Add(net,advanced);
        var advancedBody=Quiet(new TableLayoutPanel { AutoSize=true,Dock=DockStyle.Top,ColumnCount=1,Visible=false });
        advancedBody.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));
        Add(advancedBody,Field("lanDiscoveryPort",lanDiscoveryPort));Add(advancedBody,Label("lanDiscoveryPortInfo"));
        Add(advancedBody,Buttons(Button("lanSavePort",()=>SaveLanDiscoveryPort((int)lanDiscoveryPort.Value)),
            Button("lanResetPort",()=>SaveLanDiscoveryPort(DefaultLanDiscoveryPort))));
        Add(net,advancedBody);networkAdvanced=advanced;networkAdvancedBody=advancedBody;
        advanced.CheckedChanged+=(_,_)=>{advancedBody.Visible=advanced.Checked;FitMenuHeight();};
        lanOnly.Add(advancedBody);
        Add(net,lanNotice);
        BuildOnlineSettings(net);
    }
    private ExpandLink networkAdvanced=null!;
    private TableLayoutPanel networkAdvancedBody=null!;

    private void BuildHelpPage()
    {
        var h=Stack(ScrollPanel(helpPage));
        Add(h,Label("helpIntro"));
        Add(h,Heading(Label("startGuideTitle")));
        Add(h,Label("startGuide"));
        Add(h,Heading(Label("maintenanceTitle")));
        Add(h,Label("maintenanceGuide"));
        Add(h,Buttons(Button("verify",Verify),Button("repair",ShowRepair)));
        Add(h,Buttons(Button("probe",Probe)));
        maintenanceCleanup=Button("cleanup",Cleanup);
        // The support package only reads: it stays available during a match, where a problem shows up.
        helpDiagnostics=Button("diagnostics",()=>gameRunning?DiagnosticsDuringGame():Guard(Diagnostics),exclusive:false);
        Add(h,Buttons(maintenanceCleanup,helpDiagnostics));Add(h,Label("details"));Add(h,details);
        Add(h,Label("discordTitle"));Add(h,Label("discordInfo"));
        var discordCode=new TextBox { Text=Community.DiscordCode,ReadOnly=true,Dock=DockStyle.Fill };
        Add(h,Field("discordSuggestedCode",discordCode));
        Add(h,Buttons(OpenDiscordButton("discordOpen"),
            Button("discordCopyLink",()=>{try{Clipboard.SetText(Community.DiscordUrl);status.Text=Lang.T("discordLinkCopied");}
                catch(System.Runtime.InteropServices.ExternalException){status.Text=Lang.T("internetClipboardFailed");}return Task.CompletedTask;},exclusive:false)));
    }

    private void BuildCommunityPage()
    {
        var c=Stack(ScrollPanel(communityPage));
        Add(c,Title(Label("communityTitle")));
        Add(c,Label("communityIntro"));
        Add(c,Heading(Label("directoryTitle")));
        Add(c,Label("directoryIntro"));
        directoryConnect=Button("directoryConnect",ConnectDirectory);
        Add(c,Buttons(directoryConnect));
        Add(c,Heading(Label("discordTitle")));
        Add(c,Buttons(OpenDiscordButton("discordOpen")));
    }

    private void BuildUpdatesPage()
    {
        var updateScroll=ScrollPanel(updatesPage);var u=Stack(updateScroll);
        Add(u,Title(Label("updatesTitle")));
        Add(u,Label("updatesIntro"));
        Add(u,Field("updateChannel",updateChannelChoice));
        Add(u,Label("updateChannelHelp"));
        updateChannelChoice.SelectionChangeCommitted+=async (_,_)=>await ChangeUpdateChannel();
        Bind(updateShowVersions,"updateShowVersions");
        updateVersionsPanel=Quiet(new TableLayoutPanel { AutoSize=true,Dock=DockStyle.Top,ColumnCount=1,Visible=false });
        updateVersionsPanel.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));
        Add(updateVersionsPanel,Label("updateVersionsHelp"));
        Add(updateVersionsPanel,Field("updateVersion",updateVersionChoice));
        Add(updateVersionsPanel,updateVersionsNotice);
        updateVersionsRefresh=Button("updateVersionsRefresh",()=>InBackground(()=>LoadUpdateVersions(false)),exclusive:false);
        updateVersionInstall=Button("updateVersionInstall",InstallSelectedVersion);
        Add(updateVersionsPanel,Buttons(updateVersionsRefresh,updateVersionInstall));
        accessibleFields[updateVersionChoice]="updateVersion";
        updateShowVersions.CheckedChanged+=async (_,_)=>
        {
            updateVersionsPanel.Visible=updateShowVersions.Checked;
            if(updateShowVersions.Checked){updateScroll.ScrollControlIntoView(updateVersionsPanel);if(updateVersions.Count==0)await LoadUpdateVersions(true);}
        };
        updateVersionChoice.SelectedIndexChanged+=(_,_)=>RefreshUpdateControls();
        Add(u,updateNotice);
        Add(u,updateLastOutcome);
        updateCheck=Button("updateCheck",()=>InBackground(()=>CheckUpdates(false)),exclusive:false);updateInstall=Button("updateInstall",InstallUpdate,true);
        Add(u,Buttons(updateCheck,updateInstall));Add(u,Label("updateNotes"));Add(u,updateNotes);
        Add(u,Label("updatesPreserve"));
        Add(u,updateShowVersions);Add(u,updateVersionsPanel);
        accessibleFields[updateNotes]="updateNotes";
    }

    private void ApplyLanguage()
    {
        foreach (var item in labels) item.Key.Text = Lang.T(item.Value);
        RefreshSetupDetails();
        UpdateMaintenanceNotice();
        UpdateGraphicsPresets();ApplyEditionCapabilities();if(recoveryVisible)ShowSettingsRecovery(recoveryStatus);
        foreach (var item in accessibleFields) item.Key.AccessibleName = Lang.T(item.Value);
        Text=Lang.T("app"); tray.Text=Lang.T("app");trayRestore.Text=Lang.T("show");
        loading=true;
        int oldWindow=window.SelectedIndex;
        window.Items.Clear();window.Items.AddRange([Lang.T("windowed"),Lang.T("borderless")]); window.SelectedIndex=Math.Max(0,oldWindow);
        ApplyNativeGraphicsLanguage();
        ApplyOn12Language();FillGameLanguages();
        updateChannelChoice.Items.Clear();
        updateChannelChoice.Items.AddRange([new Item("stable",Lang.T("updateStable")),new Item("preview",Lang.T("updateDevelopment"))]);
        SelectUpdateChannel();
        FillUpdateVersions();
        SetAntialiasingMode(AntialiasingMode);
        foreach(var combo in qualities.Values) { int old=combo.SelectedIndex;combo.Items.Clear();combo.Items.AddRange([Lang.T("low"),Lang.T("medium"),Lang.T("high")]);combo.SelectedIndex=old<0?1:old; }
        loading=false;
        if(snapshot.ValueKind==JsonValueKind.Object)LoadSnapshot(snapshot,false,preserveDirectoryConnection:true);
        TranslateDirectoryRows();
        SetGameRunning(gameRunning);
        if(!busy||gameRunning) status.Text=Lang.T(gameRunning?"running":"ready");
        if(startupReasonCode!=null)startupReason.Text=Lang.T(startupReasonCode);
        UpdateInternetControls();UpdateNameHint();FitDirectoryColumns();
        RefreshUpdateControls();
        ApplyEditionCapabilities();
    }
    private async Task Initialise()
    {
        try
        {
            SetBusy(true);recoverState=false;
            var value=await RunUiBackend("snapshot",new {}); LoadSnapshot(value);
            startupFailure.Visible=startupDiagnosticsLink.Visible=false;
            bool installed=value.GetProperty("installed").GetBoolean();
            if(!installed||value.GetProperty("update_available").GetBoolean()||
                (value.TryGetProperty("needs_repair",out var repair)&&repair.GetBoolean())) await ShowSetup();
            else
            {
                ShowMain();
                _=EnsureMissingShortcuts();
            }
        }
        catch(Exception error)
        {
            if(!await TryShowSettingsRecovery(error))
            {
                setup.Visible=true;tabs.Visible=false;installButton.Enabled=true;ShowStartupFailure(error);
                if(error is BackendError portableFailure&&portableFailure.Code=="standalone_invalid")setup.Visible=false;
                ShowError(error);
                if(error is BackendError failure&&failure.Code=="installation_invalid"){recoverState=true;Bind(installButton,"restartSetup");}
            }
        }
        finally {SetBusy(false);}
        if((!testing||testUpdateCheck!=null)&&updatesSupported)_=CheckUpdates(true);
    }
    private void LoadSnapshot(JsonElement value,bool replaceFields=true,bool acceptGraphics=false,bool preserveDirectoryConnection=false)
    {
        if(GraphicsDirty&&!acceptGraphics)replaceFields=false;
        snapshot=value.Clone();loading=true;
        graphicsBackup=value.TryGetProperty("graphics_backup",out var backup)?backup.GetString():null;
        singlePlayerOnly=value.TryGetProperty("single_player_only",out var soloOnly)&&soloOnly.GetBoolean();
        maintenanceCount=value.TryGetProperty("maintenance_pending",out var pendingMaintenance)?pendingMaintenance.GetInt32():0;UpdateMaintenanceNotice();
        visualDetailAvailable=value.TryGetProperty("visual_detail_supported",out var visualAvailable)&&visualAvailable.GetBoolean();
        int legacyLodMaximum=value.TryGetProperty("lod_steps_supported",out var lodSupport)&&lodSupport.GetBoolean()?4:1;
        compatSmaaAvailable=value.TryGetProperty("compat_smaa_supported",out var compatibleAa)&&compatibleAa.GetBoolean();
        detailLevel.Maximum=value.TryGetProperty("lod_maximum",out var lodMaximum)&&lodMaximum.TryGetInt32(out int limit)
            ?Math.Clamp(limit,1,detailPercentages.Length-1):legacyLodMaximum;
        midsummerToneAvailable=value.TryGetProperty("midsummer_tone_supported",out var toneAvailable)&&toneAvailable.GetBoolean();
        updatesSupported=value.TryGetProperty("updates_supported",out var updatesAvailable)&&updatesAvailable.GetBoolean();
        if(!updateChannelLoaded&&value.TryGetProperty("update_channel",out var selectedChannel)&&
            selectedChannel.ValueKind==JsonValueKind.String&&selectedChannel.GetString() is "stable" or "preview")
        {
            updateChannel=selectedChannel.GetString()!;updateChannelLoaded=true;SelectUpdateChannel();
        }
        lastUpdateFailure=value.TryGetProperty("update_last_error",out var updateFailure)&&updateFailure.ValueKind==JsonValueKind.String?updateFailure.GetString():null;
        screens.Clear();screens.AddRange(value.GetProperty("displays").EnumerateArray().Select(x=>x.Clone()));
        string savedRenderer=replaceFields&&value.TryGetProperty("renderer_policy",out var policy)
            ? policy.GetString()??"dxvk" : RendererMode;
        string preferredAa=AntialiasingMode;
        LoadNativeGraphics(value,replaceFields);
        LoadOn12(value,replaceFields);
        ResetGameLanguages();
        if(replaceFields)
        {
            suspendedSmaa=false;
            // On unless the player saved a deselection: without the setup Windows asks its questions while the game runs.
            setupNetwork.Checked=!value.TryGetProperty("network_setup_preferred",out var networkSetup)||networkSetup.ValueKind!=JsonValueKind.False;
            savedLanDiscoveryPort=value.TryGetProperty("lan_discovery_port",out var port)&&port.TryGetInt32(out int savedPort)
                &&savedPort is >=1024 and <=65535?savedPort:DefaultLanDiscoveryPort;
            lanDiscoveryPort.Value=savedLanDiscoveryPort;
            destination.Text=value.GetProperty("data_default").GetString(); player.Text=value.GetProperty("player_name").GetString();
            simple.Checked=!value.GetProperty("choice").TryGetProperty("simple_menu",out var simpleValue)||simpleValue.ValueKind!=JsonValueKind.False;
            anisotropicFiltering.Checked=value.GetProperty("choice").TryGetProperty("anisotropic_filtering",out var filteringValue)&&filteringValue.GetBoolean();
            var graphicsChoice=value.GetProperty("choice");
            int savedDetail=graphicsChoice.TryGetProperty("detail_level",out var step)?step.GetInt32():
                graphicsChoice.TryGetProperty("extended_detail",out var oldDetail)&&oldDetail.GetBoolean()?1:0;
            detailLevel.Value=visualDetailAvailable?Math.Clamp(savedDetail,0,detailLevel.Maximum):0;
            linkShadowRange.Checked=visualDetailAvailable&&graphicsChoice.TryGetProperty("link_shadow_range",out var link)&&link.GetBoolean();
            detailedShadows.Checked=value.GetProperty("choice").TryGetProperty("detailed_shadows",out var shadowValue)&&shadowValue.GetBoolean();
            extendedShadowRange.Checked=value.GetProperty("choice").TryGetProperty("extended_shadow_range",out var rangeValue)&&rangeValue.GetBoolean();
            midsummerTone.Checked=midsummerToneAvailable&&value.GetProperty("choice").TryGetProperty("midsummer_tone",out var toneValue)&&toneValue.GetBoolean();
            contactShadows.Checked=midsummerToneAvailable&&value.GetProperty("choice").TryGetProperty("contact_shadows",out var contactsValue)&&contactsValue.GetBoolean();
            ultraShadows.Checked=visualDetailAvailable&&value.GetProperty("choice").TryGetProperty("ultra_shadows",out var ultraValue)&&ultraValue.GetBoolean();
            var quality=value.GetProperty("quality");foreach(var pair in qualities)pair.Value.SelectedIndex=quality.GetProperty(pair.Key).GetInt32();
            foreach(var pair in effects)pair.Value.Checked=quality.GetProperty(pair.Key).GetInt32()!=0;
            preferredAa=quality.GetProperty("Antialiasing").GetInt32()!=0?"game":"off";
            if(CanUseSmaa(savedRenderer)&&
                value.GetProperty("choice").TryGetProperty("enhanced_aa",out var aaValue)&&aaValue.GetBoolean())
                preferredAa="smaa";
        }
        internetAvailable=value.TryGetProperty("internet_available",out var available)&&available.GetBoolean();
        crossplayAvailable=value.TryGetProperty("crossplay_available",out var mixedCapability)&&mixedCapability.GetBoolean();
        LoadOnlineSettings();
        directoryAvailable=value.TryGetProperty("directory_available",out var directoryCapability)&&directoryCapability.GetBoolean();
        publicHostingAvailable=value.TryGetProperty("public_directory_available",out var publicCapability)&&publicCapability.GetBoolean();
        if(!preserveDirectoryConnection)
        {
            bool knownConnection=value.TryGetProperty("directory_connected",out var directoryConnection);
            directoryConnected=knownConnection&&directoryConnection.GetBoolean();
            if(knownConnection&&!directoryConnected)
            {
                InvalidateDirectoryRefresh();
                directoryRows.Clear();directoryGames.Items.Clear();directoryLoadFailed=false;
            }
        }
        UpdateDirectoryControls();
        var rendererModes=value.TryGetProperty("renderer_modes",out var modes)
            ? modes.EnumerateArray().Select(mode=>mode.GetString()!).ToArray() : new[]{"dxvk"};
        SetRendererModes(rendererModes,savedRenderer);
        SetAntialiasingMode(preferredAa);
        if(replaceFields)
            maximumFx.Checked=midsummerToneAvailable&&!singlePlayerOnly&&
                value.GetProperty("choice").TryGetProperty("maximum_fx",out var savedMaximum)&&savedMaximum.GetBoolean();
        string? oldGpu=replaceFields?value.GetProperty("choice").GetProperty("choice").GetString():(gpu.SelectedItem as Item)?.Key;
        gpu.Items.Clear();gpu.Items.Add(new Item("",Lang.T("gpuAuto")));
        var graphicsProbe=value.GetProperty("probe");
        foreach(var item in graphicsProbe.GetProperty("devices").EnumerateArray())gpu.Items.Add(new Item(item.GetString()!,item.GetString()!));
        graphicsProbeFailure=graphicsProbe.TryGetProperty("failure",out var failure)?failure.GetString():null;
        gpu.SelectedIndex=0;for(int i=1;i<gpu.Items.Count;i++)if(gpu.Items[i] is Item option&&option.Key==oldGpu)gpu.SelectedIndex=i;
        var selected=value.GetProperty("choice").TryGetProperty("display",out var found)?found:default;
        string? oldDisplay=replaceFields&&selected.ValueKind==JsonValueKind.Object?selected.GetProperty("device").GetString():(monitor.SelectedItem as Item)?.Key;
        monitor.Items.Clear();foreach(var item in screens)
        {
            string key=item.GetProperty("device").GetString()!;
            monitor.Items.Add(new Item(key,key.Split("DISPLAY").Last()+ (item.GetProperty("primary").GetBoolean()?" ("+Lang.T("primary")+")":"")+" · "+item.GetProperty("width")+" × "+item.GetProperty("height")));
        }
        if(monitor.Items.Count>0){monitor.SelectedIndex=0;for(int i=0;i<monitor.Items.Count;i++)if(monitor.Items[i] is Item option&&option.Key==oldDisplay)monitor.SelectedIndex=i;}
        if(replaceFields)
        {
            bool hasDisplay=selected.ValueKind==JsonValueKind.Object;
            keepDisplay.Checked=!hasDisplay;
            window.SelectedIndex=hasDisplay&&selected.GetProperty("mode").GetString()=="borderless"?1:0;
            if(hasDisplay&&window.SelectedIndex==0&&selected.GetProperty("device").GetString() is string device)
                windowedResolutions[device]=selected.GetProperty("width")+"x"+selected.GetProperty("height");
        }
        UpdateResolutions(allowWhileLoading:true);
        loading=false;
        UpdateGraphicsPresets();
        if(replaceFields||acceptGraphics)AcceptGraphicsDraft();else UpdateGraphicsDraft();
        ApplyEditionCapabilities();
    }
    private void ApplyEditionCapabilities()
    {
        if(startButton==null)return;
        // History takes the player name and has the LAN start; Gold starts without a name until its in-game
        // lobby is available, and has no LAN game.
        bool lan=!singlePlayerOnly;
        playerField.Visible=lan;
        foreach(var control in lanOnly)control.Visible=lan&&(control!=networkAdvancedBody||networkAdvanced.Checked);
        foreach(var control in onlineOnly)control.Visible=crossplayAvailable;
        foreach(var item in labels.Where(x=>x.Value is "startGuide"))item.Key.Text=Lang.T(singlePlayerOnly?IdleHomeInfo:"startGuide");
        if(!gameRunning)homeInfo.Text=Lang.T(IdleHomeInfo);
        UpdateHomeGraphics();UpdateNameHint();
    }
    /// <summary>One line for the Start page: the renderer and display saved for the next start.</summary>
    private void UpdateHomeGraphics()
    {
        string rendererName=renderer.SelectedItem?.ToString()??"";
        string output=keepDisplay.Checked||monitor.SelectedItem==null||resolution.SelectedItem==null?Lang.T("startGraphicsGameDefault")
            :resolution.SelectedItem+(window.SelectedIndex==1?" ("+Lang.T("borderless")+")":"");
        homeGraphics.Text=string.Format(Lang.T("startGraphicsLine"),rendererName,output);
    }
    private string IdleHomeInfo=>singlePlayerOnly?(crossplayAvailable?"goldMixedIntro":"goldIntro"):"startIntro";
    private void SetGameRunning(bool running)
    {
        gameRunning=running;
        homeTitle.Text=Lang.T(running?"running":"playTitle");
        homeInfo.Text=Lang.T(running?"runningInfo":IdleHomeInfo);
        // Closing would end the components the running game needs.
        trayExit.Enabled=!running;trayExit.Text=Lang.T(running?"exitRunning":"exit");
        if(!busy)return;
        // The operation goes on, but its pages can be used as soon as the game runs.
        UpdatePages();DisplayEnabled();RefreshUpdateControls();UpdateDirectoryControls();UpdateGraphicsDraft();
    }
    private void ShowMain(){using(OneLayout()){setup.Visible=false;tabs.Visible=true;startupDiagnosticsLink.Visible=startupFailure.Visible=false;forceSetup=repairOpened=false;SetGameRunning(false);status.Text=Lang.T("ready");}FitMenuHeight();}
    private async Task ShowSetup()
    {
        if(!await ResolveGraphicsDraft())return;
        tabs.Visible=startupFailure.Visible=false;setup.Visible=true;UpdateSetupBack();
        Bind(installButton,snapshot.GetProperty("installed").GetBoolean()?"update":"install");
        source.Items.Clear();
        Bind(setupNotice,"detecting");var found=await RunUiBackend("detect",new {});
        foreach(var item in found.GetProperty("sources").EnumerateArray())
        {
            string path=item.GetProperty("path").GetString()!;
            if(!source.Items.Cast<Item>().Any(x=>x.Key==path))source.Items.Add(new Item(path,path));
        }
        if(source.Items.Count>0)
        {
            source.SelectedIndex=0;
            bool own=snapshot.GetProperty("installed").GetBoolean()&&
                (source.SelectedItem as Item)?.Key==snapshot.GetProperty("current").GetString();
            string message=own?"managedFound":"found";
            Bind(setupNotice,message);status.Text=Lang.T(message);
        }
        else {Bind(setupNotice,"notFound");status.Text=Lang.T("notFound");}
        FitMenuHeight();
    }
    private Task BrowseSource()
    {
        using var dialog=new FolderBrowserDialog { Description=Lang.T("browseHint"), UseDescriptionForTitle=true, ShowNewFolderButton=false };
        if(dialog.ShowDialog(this)==DialogResult.OK){source.Items.Add(new Item(dialog.SelectedPath,dialog.SelectedPath));source.SelectedIndex=source.Items.Count-1;}
        return Task.CompletedTask;
    }
    private Task BrowseDestination()
    {
        using var dialog=new FolderBrowserDialog { Description=Lang.T("dataHint"),UseDescriptionForTitle=true };
        if(dialog.ShowDialog(this)==DialogResult.OK)destination.Text=Path.Combine(dialog.SelectedPath,"Settlers7WePlay-Games");
        return Task.CompletedTask;
    }
    private async Task InstallGame()
    {
        if(recoverState)
        {
            if(MessageBox.Show(this,Lang.T("resetConfirm"),Lang.T("app"),MessageBoxButtons.YesNo,MessageBoxIcon.Question)!=DialogResult.Yes)return;
            LoadSnapshot(await Backend.Run("reset-installation",new {},Receive));recoverState=false;await ShowSetup();return;
        }
        if(source.SelectedItem is not Item item)throw new BackendError("source_missing","");
        setupErrorCode=null;RefreshSetupDetails();
        var result=await RunUiBackend("install",new {source=item.Key,container=destination.Text,prepare_network=setupNetwork.Checked});
        LoadSnapshot(result);if(!testing)Shortcuts.Create();ShowMain();
        if(OnlineFilesDiffer(result))
        {
            status.Text=Lang.T("onlineFilesTitle");
            if(!testing)MessageBox.Show(this,Lang.T("online_files_differ"),Lang.T("onlineFilesTitle"),MessageBoxButtons.OK,MessageBoxIcon.Warning);
        }
        if(result.TryGetProperty("network_setup_failures",out var failures)&&failures.GetArrayLength()>0)
        {
            status.Text=Lang.T("networkSetupPartial");
            if(!testing)MessageBox.Show(this,status.Text+Environment.NewLine+Environment.NewLine+
                string.Join(Environment.NewLine,failures.EnumerateArray().Select(item=>Lang.T(item.GetString()!))),
                Lang.T("setupNetworkTitle"),MessageBoxButtons.OK,MessageBoxIcon.Information);
        }
        // Said before the Windows prompt appears; without the permission the old copy stays and nothing else changes.
        if(result.TryGetProperty("cleanup_permission",out var copies)&&copies.GetInt32()>0&&Confirm("cleanupPermissionQuestion"))
            try{await RemoveOldCopies();}
            catch(BackendError error)when(error.Code=="cleanup_permission"){status.Text=Lang.T(error.Code);}
    }
    private void RefreshUpdateControls()
    {
        if(updateCheck==null)return;
        // Asking for updates only reads; installing and changing the channel wait for the end of the game.
        updateCheck.Enabled=updatesSupported&&Editable&&!updateChecking;
        updateChannelChoice.Enabled=startupUpdateCheck.Enabled=updateCheck.Enabled&&!busy;startupRetry.Enabled=!busy;
        updateInstall.Enabled=homeUpdateInstall.Enabled=updatesSupported&&remoteUpdateAvailable&&!busy&&!gameRunning&&!updateChecking;
        updateInstall.Visible=homeUpdateInstall.Visible=remoteUpdateAvailable;
        globalUpdateLink.Visible=remoteUpdateAvailable&&!makingRemasterData;
        globalUpdateLink.Enabled=updateInstall.Enabled;
        globalUpdateLink.Text=string.Format(Lang.T("updateGlobal"),remoteUpdateVersion);
        // On Home as well: after a failed update the launcher starts again and has to say why nothing changed.
        updateLastOutcome.Visible=homeUpdateFailure.Visible=lastUpdateFailure!=null;
        updateLastOutcome.Text=homeUpdateFailure.Text=lastUpdateFailure==null?"":string.Format(Lang.T("updateLastFailure"),Lang.T(lastUpdateFailure));
        string key=!updatesSupported?"update_unavailable":updateChecking?"updateChecking":updateMessageKey;
        updateNotice.Text=homeUpdateNotice.Text=startupUpdateNotice.Text=string.Format(Lang.T(key),remoteUpdateVersion)+(updateCheckIncomplete?" "+Lang.T("updateIncomplete"):"");
        updateVersionsRefresh.Enabled=updatesSupported&&Editable&&!updateVersionsLoading;
        updateVersionInstall.Enabled=updatesSupported&&!busy&&!gameRunning&&!updateChecking&&!updateVersionsLoading&&
            updateVersionChoice.SelectedIndex>=0&&updateVersionChoice.SelectedIndex<updateVersions.Count&&!updateVersions[updateVersionChoice.SelectedIndex].Installed;
        updateVersionsNotice.Text=!updatesSupported?Lang.T("update_unavailable"):
            string.Format(Lang.T(updateVersionsKey),updateVersions.Count)+(updateVersionsIncomplete?" "+Lang.T("updateIncomplete"):"");
        homeUpdateNotice.ForeColor=remoteUpdateAvailable?Color.FromArgb(30,91,164):Color.DimGray;
        FontStyle style=remoteUpdateAvailable?FontStyle.Bold:FontStyle.Regular;
        if(homeUpdateNotice.Font.Style!=style)homeUpdateNotice.Font=remoteUpdateAvailable?new Font(Font,style):Font;
    }
    private void SelectUpdateChannel() => updateChannelChoice.SelectedIndex=updateChannel=="preview"?1:0;
    private async Task ChangeUpdateChannel()
    {
        if(updateChannelChoice.SelectedItem is not Item selected||selected.Key==updateChannel)return;
        SetBusy(true);
        try
        {
            await Backend.Run("update-channel",new {channel=selected.Key},Receive);
            updateChannel=selected.Key;updateChannelLoaded=true;
            remoteUpdateAvailable=false;remoteUpdateSequence=0;remoteUpdateVersion="";
            updateNotes.Clear();updateCheckIncomplete=false;updateMessageKey="updateAutomatic";
            updateVersions=[];updateVersionsIncomplete=false;updateVersionsKey="updateVersionsLoading";FillUpdateVersions();
        }
        catch(Exception error){SelectUpdateChannel();ShowError(error);return;}
        finally{SetBusy(false);RefreshUpdateControls();}
        await CheckUpdates(true);
        if(updateShowVersions.Checked)await LoadUpdateVersions(true);
    }
    private void FillUpdateVersions()
    {
        int old=updateVersionChoice.SelectedIndex;
        updateVersionChoice.Items.Clear();
        foreach(var row in updateVersions)
            updateVersionChoice.Items.Add(new Item(row.Sequence.ToString(System.Globalization.CultureInfo.InvariantCulture),
                row.Installed?string.Format(Lang.T("updateVersionInstalled"),row.Label):row.Label));
        if(updateVersions.Count>0)
        {
            // Default to the release just below the installed one: the usual switch-back target.
            int installed=updateVersions.FindIndex(row=>row.Installed);
            int fallback=installed>=0&&installed+1<updateVersions.Count?installed+1:updateVersions.FindIndex(row=>!row.Installed);
            updateVersionChoice.SelectedIndex=old>=0&&old<updateVersions.Count?old:Math.Max(0,fallback);
        }
        if(updateCheck!=null)RefreshUpdateControls();
    }
    private async Task LoadUpdateVersions(bool automatic)
    {
        if(!updatesSupported||updateVersionsLoading)return;
        updateVersionsLoading=true;updateVersionsKey="updateVersionsLoading";RefreshUpdateControls();
        try
        {
            var value=await Backend.Run("update-versions",new {},_=>{},trackOperation:false,cancellationToken:backgroundLifetime.Token);
            if(IsDisposed)return;
            updateVersions=value.GetProperty("versions").EnumerateArray().Select(row=>(
                row.GetProperty("sequence").GetInt64(),Program.DisplayVersion(row.GetProperty("tag").GetString()??""),
                row.GetProperty("installed").GetBoolean())).ToList();
            updateVersionsIncomplete=value.TryGetProperty("incomplete",out var incomplete)&&incomplete.GetBoolean();
            updateVersionsKey=updateVersions.Count==0?"updateVersionsEmpty":"updateVersionsReady";
            updateVersionChoice.SelectedIndex=-1;FillUpdateVersions();
        }
        catch(Exception error)
        {
            if(IsDisposed)return;
            updateVersionsKey=error is BackendError backend?backend.Code:"update_download_failed";
            if(!automatic)throw;
        }
        finally{updateVersionsLoading=false;if(!IsDisposed)RefreshUpdateControls();}
    }
    private async Task InstallSelectedVersion()
    {
        int index=updateVersionChoice.SelectedIndex;
        if(gameRunning)throw new BackendError("update_busy","");
        if(index<0||index>=updateVersions.Count||updateVersions[index].Installed)throw new BackendError("update_current","");
        var chosen=updateVersions[index];
        if(!Confirm("updateVersionConfirm",chosen.Label))return;
        if(!await ResolveGraphicsDraft())return;
        await Backend.Run("update-install",new {sequence=chosen.Sequence,selected=true},Receive);
        updateExit=true;Close();
    }
    private void ShowUpdateResult(JsonElement value)
    {
        remoteUpdateAvailable=value.GetProperty("available").GetBoolean();
        remoteUpdateSequence=remoteUpdateAvailable?value.GetProperty("sequence").GetInt64():0;
        remoteUpdateVersion=remoteUpdateAvailable?Program.DisplayVersion(value.GetProperty("version").GetString()??""):"";
        updateMessageKey=remoteUpdateAvailable?"updateFound":value.GetProperty("reason").GetString() switch {
            "no_signed_release"=>"updateNoRelease","installed_newer"=>"updateInstalledNewer","release_withdrawn"=>"updateWithdrawn",_=>"updateCurrent"};
        updateNotes.Text=value.GetProperty("notes").GetString()??"";
        updateCheckIncomplete=value.TryGetProperty("incomplete",out var incomplete)&&incomplete.GetBoolean();RefreshUpdateControls();
    }
    private async Task CheckUpdates(bool automatic)
    {
        if(!updatesSupported||updateChecking)return;
        updateChecking=true;updateNotice.Text=homeUpdateNotice.Text=Lang.T("updateChecking");RefreshUpdateControls();
        try
        {
            var value=await (testUpdateCheck?.Invoke()??Backend.Run("update-check",new {},_=>{},trackOperation:false,cancellationToken:backgroundLifetime.Token));
            if(IsDisposed)return;
            ShowUpdateResult(value);
        }
        catch(Exception error)
        {
            if(IsDisposed)return;
            updateMessageKey=error is BackendError backend?backend.Code:"update_download_failed";RefreshUpdateControls();
            if(!automatic)throw;
        }
        finally {updateChecking=false;if(!IsDisposed)RefreshUpdateControls();}
    }
    private async Task InstallUpdate()
    {
        if(gameRunning||!remoteUpdateAvailable)throw new BackendError("update_busy","");
        // One click on a link in the footer must not close the launcher without a word.
        if(!Confirm("updateConfirm",remoteUpdateVersion))return;
        if(!await ResolveGraphicsDraft())return;
        await RunUiBackend("update-install",new {sequence=remoteUpdateSequence});
        updateExit=true;Close();
    }
    private void UpdateResolutions(bool allowWhileLoading=false)
    {
        if(loading&&!allowWhileLoading)return;
        rebuildingResolutions=true;
        bool unsupported=false;
        try
        {
            resolution.Items.Clear();
            if(monitor.SelectedIndex>=0&&monitor.SelectedIndex<screens.Count&&monitor.SelectedItem is Item display)
            {
                var screen=screens[monitor.SelectedIndex];
                int width=screen.GetProperty("width").GetInt32(),height=screen.GetProperty("height").GetInt32();
                bool borderless=window.SelectedIndex==1;
                string? previous=borderless?null:windowedResolutions.GetValueOrDefault(display.Key);
                int preferred=-1,fallback=0,largestSafe=0;
                foreach(var size in screen.GetProperty("resolutions").EnumerateArray())
                {
                    int w=size[0].GetInt32(),h=size[1].GetInt32();
                    if(borderless&&(w!=width||h!=height))continue;
                    string key=w+"x"+h;
                    int index=resolution.Items.Add(new Item(key,w+" × "+h));
                    if(key==previous)preferred=index;
                    if(w<=1920&&h<=1080&&w*h>largestSafe){fallback=index;largestSafe=w*h;}
                }
                if(resolution.Items.Count>0)resolution.SelectedIndex=preferred>=0?preferred:fallback;
                unsupported=borderless&&(width>3840||height>3840||(long)width*height>3840L*2160||resolution.Items.Count==0);
            }
        }
        finally{rebuildingResolutions=false;}
        if(unsupported)
        {
            status.Text=Lang.T("unsupportedSize");window.SelectedIndex=0;
            if(loading)UpdateResolutions(allowWhileLoading:true);
            return;
        }
        DisplayEnabled();
    }
    private void ResolutionSelected()
    {
        if(loading||rebuildingResolutions)return;
        if(window.SelectedIndex==0&&monitor.SelectedItem is Item display&&resolution.SelectedItem is Item size)
            windowedResolutions[display.Key]=size.Key;
        DisplayEnabled();
    }
    private void DisplayEnabled()
    {
        using var once=OneLayout();
        UpdateGraphicsPresets();
        UpdateNativeGraphics();
        UpdateOn12();UpdateGameLanguage();
        bool manual=!keepDisplay.Checked&&Editable;
        monitor.Enabled=manual&&monitor.Items.Count>0;
        window.Enabled=manual&&monitor.SelectedIndex>=0;
        resolution.Enabled=manual&&window.SelectedIndex==0&&resolution.Items.Count>0;
        renderer.Enabled=Editable&&renderer.Items.Count>1;
        bool modern=RendererMode=="dxvk";
        bool smaaAvailable=SmaaAvailable;
        if(!loading&&antialiasing.Items.Count!=(smaaAvailable?3:2))
        {
            string mode=smaaAvailable&&suspendedSmaa?"smaa":AntialiasingMode;
            suspendedSmaa=!smaaAvailable&&mode=="smaa";
            SetAntialiasingMode(mode);
        }
        antialiasing.Enabled=Editable;
        graphicsGpuField.Visible=modern;
        gpu.Enabled=Editable&&modern&&gpu.Items.Count>1;
        detailLevelField.Visible=detailLevelValue.Visible=linkShadowRange.Visible=visualDetailAvailable;
        detailLevel.Enabled=linkShadowRange.Enabled=Editable&&visualDetailAvailable;
        detailLevelValue.Text=detailLevel.Value==0?Lang.T("antialiasingOff"):$"+{detailPercentages[detailLevel.Value]} %";
        foreach(var item in additionalGraphics)
        {
            bool available=item.Key==anisotropicFiltering?modern:
                item.Key==maximumFx?MaximumGraphicsAvailable:
                item.Key==midsummerTone||item.Key==contactShadows?AdvancedReshadeAvailable:
                item.Key==extendedShadowRange?visualDetailAvailable&&!linkShadowRange.Checked:visualDetailAvailable;
            item.Key.Visible=item.Value.Visible=available;
            item.Key.Enabled=Editable&&available;
        }
    }
    private void ApplyQualityPreset(bool maximumObjects)
    {
        suspendedSmaa=false;
        foreach(var pair in qualities)pair.Value.SelectedIndex=pair.Key=="ObjectQuality"&&!maximumObjects?1:2;
        foreach(var pair in effects)pair.Value.Checked=pair.Key!="DepthOfField";
        SetAntialiasingMode(SmaaAvailable?"smaa":"game");
        if(RendererMode=="dxvk")anisotropicFiltering.Checked=true;
    }
    private void ApplyRecommendedGraphics()
    {
        DisplayEnabled();
        ApplyQualityPreset(true);
        detailLevel.Value=visualDetailAvailable?1:0;
        linkShadowRange.Checked=false;
        detailedShadows.Checked=extendedShadowRange.Checked=visualDetailAvailable;
        ultraShadows.Checked=false;
        maximumFx.Checked=false;
        midsummerTone.Checked=contactShadows.Checked=false;
    }
    private void ApplyMaximumGraphics()
    {
        ApplyRecommendedGraphics();
        ultraShadows.Checked=visualDetailAvailable;
        midsummerTone.Checked=midsummerToneAvailable;
        maximumFx.Checked=MaximumGraphicsAvailable;
    }
    private object GraphicsRequest()
    {
        if(GraphicsDisplayIssue is string issue)throw new BackendError(issue,"");
        object? output=null;
        if(!keepDisplay.Checked)
        {
            if(monitor.SelectedItem is not Item item||resolution.SelectedItem is not Item size)throw new BackendError("request_invalid","");
            string[] dimensions=size.Key.Split('x');output=new {device=item.Key,width=int.Parse(dimensions[0]),height=int.Parse(dimensions[1]),mode=window.SelectedIndex==1?"borderless":"windowed"};
        }
        var quality=qualities.ToDictionary(x=>x.Key,x=>x.Value.SelectedIndex);foreach(var pair in effects)quality[pair.Key]=pair.Value.Checked?1:0;
        quality["Antialiasing"]=AntialiasingMode=="game"?1:0;
        string? card=(gpu.SelectedItem as Item)?.Key;
        if(string.IsNullOrEmpty(card))card=null;
        return new {renderer_policy=RendererMode,choice=new {format="s7-graphics-choice-v1",choice=card,simple_menu=simple.Checked,display=output,
            anisotropic_filtering=anisotropicFiltering.Checked,extended_detail=detailLevel.Value>0,
            detail_level=detailLevel.Value,link_shadow_range=linkShadowRange.Checked,
            detailed_shadows=detailedShadows.Checked,extended_shadow_range=extendedShadowRange.Checked,midsummer_tone=midsummerTone.Checked,
            enhanced_aa=AntialiasingMode=="smaa",contact_shadows=contactShadows.Checked,ultra_shadows=ultraShadows.Checked,maximum_fx=maximumFx.Checked,
            native_graphics=NativeGraphicsValues(),on12=On12Values()},quality,
            player_name=snapshot.GetProperty("player_name").GetString()};
    }
    private static string ValidName(string name)
    {
        name=name.Trim();
        if(Encoding.UTF8.GetByteCount(name) is <1 or >24||name.EnumerateRunes().Any(r=>
            r.Value is 0x2028 or 0x2029||Rune.GetUnicodeCategory(r) is UnicodeCategory.Control or UnicodeCategory.Format or UnicodeCategory.PrivateUse or UnicodeCategory.OtherNotAssigned or UnicodeCategory.Surrogate))throw new BackendError("nameInvalid","");
        return name;
    }
    private async Task SaveGraphics()
    {
        ApplySettingsResult(await RunUiBackend("save",GraphicsRequest()));
    }
    private async Task RestoreGraphics()
    {
        // Unlike the other controls of the page this one saves at once and replaces the whole selection.
        if(GraphicsDirty&&!Confirm("graphicsRestoreQuestion",graphicsRestore.Text))return;
        ApplySettingsResult(await RunUiBackend("restore-graphics",new {}));
        if(status.Text!=Lang.T("settings_saved_refresh_failed"))status.Text=Lang.T("graphics_restored");
    }
    private async Task Probe()
    {
        await RunUiBackend("probe",new {});
        LoadSnapshot(await RunUiBackend("snapshot",new {}),false,preserveDirectoryConnection:true);
        status.Text=Lang.T(graphicsProbeFailure switch {
            "unsupported"=>"graphicsProbeUnconfirmed",
            "probe_failed"=>"graphicsProbeFailed",
            _=>"graphicsProbeComplete"});
        if(graphicsProbeFailure is "unsupported" or "probe_failed")Tell(status.Text);
    }
    private static bool OnlineFilesDiffer(JsonElement result)=>
        result.TryGetProperty("online_files_differ",out var differ)&&differ.ValueKind==JsonValueKind.True;
    private async Task Verify()
    {
        bool differ=OnlineFilesDiffer(await RunUiBackend("verify",new {}));
        status.Text=Lang.T(differ?"onlineFilesTitle":"verified");
        if(differ&&!testing)MessageBox.Show(this,Lang.T("online_files_differ"),Lang.T("onlineFilesTitle"),MessageBoxButtons.OK,MessageBoxIcon.Warning);
    }
    private bool cleaningUp;
    private async Task Cleanup()
    {
        if(Confirm("cleanupConfirm"))await RemoveOldCopies();
    }
    private async Task RemoveOldCopies()
    {
        JsonElement result;cleaningUp=true;
        try{result=await RunUiBackend("cleanup",new {});}
        finally{cleaningUp=false;}
        LoadSnapshot(await RunUiBackend("snapshot",new {}));
        int cleaned=result.GetProperty("cleaned").GetInt32();
        int remaining=result.TryGetProperty("remaining",out var left)?left.GetInt32():0;
        status.Text=remaining>0?string.Format(Lang.T("cleanupRemaining"),cleaned,remaining):
            cleaned>0?string.Format(Lang.T("cleanupDone"),cleaned):Lang.T("cleanupNothing");
        if(remaining>0)Tell(status.Text);
    }
    private async Task Diagnostics()
    {
        var value=await CollectDiagnostics();
        if(testing)return;
        using var dialog=new SaveFileDialog { Title=Lang.T("supportBundleTitle"),FileName="S7-Supportpaket.zip",Filter=Lang.T("supportBundleFilter")+" (*.zip)|*.zip|JSON (*.json)|*.json" };
        if(dialog.ShowDialog(this)!=DialogResult.OK)return;
        string report=JsonSerializer.Serialize(value,new JsonSerializerOptions {WriteIndented=true});
        if(string.Equals(Path.GetExtension(dialog.FileName),".json",StringComparison.OrdinalIgnoreCase))
        {
            await File.WriteAllTextAsync(dialog.FileName,report);status.Text=Lang.T("reportSaved");return;
        }
        await SaveSupportBundle(dialog.FileName,report);
    }
    private async Task SaveSupportBundle(string destination,string report)
    {
        // The backend collects recent game logs, crash dumps, the desync save
        // and replays; the report is always included, even if that fails.
        string expected=Path.Combine(Program.AppRoot,"State","support-bundle.zip");
        bool collected=false;
        try
        {
            var result=await RunReadOnly("support-bundle");
            collected=result.ValueKind==JsonValueKind.Object&&result.TryGetProperty("path",out var path)&&
                string.Equals(Path.GetFullPath(path.GetString()??""),Path.GetFullPath(expected),StringComparison.OrdinalIgnoreCase)&&
                File.Exists(expected);
        }
        catch(Exception error) when(error is not (OperationCanceledException or BackendError {Code:"cancelled"})){collected=false;}
        string temporary=destination+".tmp";
        try
        {
            if(collected)File.Copy(expected,temporary,true);
            using(var stream=new FileStream(temporary,collected?FileMode.Open:FileMode.Create,FileAccess.ReadWrite))
            using(var archive=new System.IO.Compression.ZipArchive(stream,System.IO.Compression.ZipArchiveMode.Update))
            {
                var entry=archive.CreateEntry("S7-Diagnose.json",System.IO.Compression.CompressionLevel.Optimal);
                using var writer=new StreamWriter(entry.Open());
                await writer.WriteAsync(report);
            }
            File.Move(temporary,destination,true);
        }
        finally
        {
            if(File.Exists(temporary))File.Delete(temporary);
            if(collected)try{File.Delete(expected);}catch(IOException){}
        }
        status.Text=Lang.T(collected?"supportBundleSaved":"supportBundleReportOnly");
        if(testing)return;
        var notice=BuildSupportNotice(destination,collected);using(notice.Dialog)notice.Dialog.ShowDialog(this);
    }
    private async Task<System.Text.Json.Nodes.JsonObject> CollectDiagnostics()
    {
        JsonElement backend=default;
        Exception? failure=null;
        try{backend=await RunReadOnly("diagnostics");}
        catch(Exception error){failure=error;}
        return LauncherDiagnostics.Export(Program.AppRoot,Program.ReleaseVersion,backend,failure);
    }
    private async Task Firewall()
    {
        await RunUiBackend("firewall",new {});
        status.Text=Lang.T("permissionDone");
    }
    private async Task SaveLanDiscoveryPort(int port)
    {
        var result=await RunUiBackend("lan-port",new {port});
        savedLanDiscoveryPort=result.GetProperty("lan_discovery_port").GetInt32();
        lanDiscoveryPort.Value=savedLanDiscoveryPort;
        status.Text=Lang.T("lanPortSaved");
    }
    private async Task Play(bool sharedLan=false)
    {
        // History starts with a player name, in-game lobby list and late join ("lan-play") or, with the LAN button,
        // for the game's own LAN page with the coordinator all PCs of the network share ("lan-shared-play").
        // Gold has no name until its in-game lobby exists.
        bool lan=!singlePlayerOnly;
        if(sharedLan&&!lan)return;
        string? name=lan?ValidName(player.Text):null;
        if(!await ResolveGraphicsDraft())return;
        // The Internet permission for WePlay Online is asked here, once, before S7 starts; never while the game runs.
        // A LAN start uses no Internet and does not ask.
        if(!sharedLan){SaveLobbyTitle();AskInternetConsentBeforeStart();}
        string remaster=await PrepareRemaster();
        if(remaster=="")return;
        bool without=remaster=="without";
        for(int starts=0;;starts++)
        {
            JsonElement result;
            if(lan)
            {
                if(lanDiscoveryPort.Value!=savedLanDiscoveryPort)await SaveLanDiscoveryPort((int)lanDiscoveryPort.Value);
                result=await RunUiBackend(sharedLan?"lan-shared-play":"lan-play",without?new {player_name=name,without_remaster=true}:new {player_name=name});
            }
            else result=await RunUiBackend("play",without?new {without_remaster=true}:new {});
            QueueDirectorySwitch(result);
            // The player asked in the game for a restart (a new lobby in a game that stays bound to its old room):
            // the same start again, without a window in between. The panel then opens by itself on the main menu.
            if(!RestartRequested(result)||starts>=8)break;
            SetGameRunning(false);status.Text=Lang.T("onlineRestarting");
        }
        SetGameRunning(false);RestoreWindow();LoadSnapshot(await RunUiBackend("snapshot",new {}));status.Text=Lang.T("ready");
    }
    private static bool RestartRequested(JsonElement result)=>result.ValueKind==JsonValueKind.Object
        &&result.TryGetProperty("weplay_restart",out var restart)&&restart.ValueKind==JsonValueKind.True;
    private Func<InternetChannel>? testInternetChannelFactory;
    private void UpdateInternetControls()
    {
        UpdateDirectoryControls();
    }
    private void BeginInternetOperation(bool publicRoom)
    {
        publicRoomOperation=publicRoom;
        internetStage="connecting";internetOperation=true;
        ResetLobby();SetBusy(true);
        tabs.SelectedTab=homePage;
    }
    private void EndInternetOperation()
    {
        ResetLobby();
        internetOperation=false;publicRoomOperation=false;
        UpdateInternetControls();
    }
    private void Receive(JsonElement value)
    {
        if(InvokeRequired){BeginInvoke(new Action(()=>Receive(value)));return;}
        string? kind=value.GetProperty("kind").GetString();
        if(kind=="lobby"){ReceiveLobby(value);return;}
        if(kind=="directory_switch")
        {
            // A running game joins or opens a lobby by itself (crossplay_late_join.py): it uses the permission the
            // player gave before the start and reports through its own status line. Nothing opens here; an event
            // marked "late" (an older backend) is not answered, so nothing connects without the remembered consent.
            // Otherwise the awaited result owns the switch. Progress notifications may
            // arrive later and must not change a subsequent operation's status.
            return;
        }
        else if(kind=="progress")
        {
            string phase=value.GetProperty("phase").GetString()!;long current=value.GetProperty("current").GetInt64(),total=value.GetProperty("total").GetInt64();
            if(internetOperation)
            {
                if(phase=="internet_hosting")internetStage="hosting";
                else if(phase is "internet_ready" or "starting")internetStage="ready";
                UpdateInternetControls();
            }
            // A room the game takes from its WePlay Online panel reports its steps there; the launcher keeps "the game is
            // running" (chain lab 2026-12-17: it still said the room was being checked after the game had given up).
            if(gameRunning)return;
            if(cancelRequested){status.Text=Lang.T("cancelRequested");progress.Style=ProgressBarStyle.Marquee;return;}
            status.Text=phase=="on12_data"&&value.TryGetProperty("parts",out var parts)&&parts.GetInt32()>1?RemasterProgress(value):Lang.T("phase_"+phase)+Amount(phase,current,total);
            progress.Visible=true;progress.Style=total>0?ProgressBarStyle.Continuous:ProgressBarStyle.Marquee;
            if(total>0)progress.Value=(int)Math.Clamp(current*100/total,0,100);
        }
        else if(kind=="game_started")
        {
            gameRanInOperation=true;
            SetGameRunning(true);status.Text=Lang.T("running");progress.Visible=false;
            if(internetOperation)internetStage="playing";UpdateInternetControls();
        }
        else if(kind=="game_finished")
        {
            SetGameRunning(false);
            if(internetOperation)internetStage="hosting";status.Text=Lang.T("ready");UpdateInternetControls();
        }
        else if(kind=="operation_state")
        {
            // Only the backend knows whether stopping is still safe.
            operationCancellable=value.GetProperty("phase").GetString()=="cancellable";UpdateCancelButton();
        }
        else if(kind is "online_session" or "online_note" or "on12_note")
        {
            // The in-game panel shows these; the launcher history records them. Nothing changes here.
        }
        else if(kind=="warning")
        {
            string code=value.GetProperty("code").GetString()!;
            // A quiet launcher while the game runs: no status line and no balloon for something the player cannot
            // act on there. Memory notes are for the diagnostics only. The launcher history has every code.
            if(gameRunning||code.StartsWith("memory_",StringComparison.Ordinal))return;
            // The cleanup itself reports how many copies are left; a balloon would say it a second time.
            if(cleaningUp&&code=="cleanup_deferred")return;
            if(!cancelRequested)status.Text=Lang.T(code);
            if(!testing)
            {
                tray.BalloonTipTitle=Lang.T("app");tray.BalloonTipText=Lang.T(code);tray.Visible=true;tray.ShowBalloonTip(10000);
            }
        }
    }
    private void SetBusy(bool value)
    {
        using var once=OneLayout();
        if(value){InvalidateDirectoryRefresh();if(!busy)focusBeforeBusy=ActiveControl;operationCancellable=false;cancelDelay.Start();}
        else cancelDelay.Stop();
        busy=value;source.Enabled=destination.Enabled=installButton.Enabled=setupNetwork.Enabled=!value;
        UpdatePages();
        foreach(var button in Descendants(setup).OfType<Button>())button.Enabled=!value;
        cancelButton.Visible=false;cancelButton.Enabled=true;
        if(value){status.Text=Lang.T("working");progress.Visible=true;progress.Style=ProgressBarStyle.Marquee;}
        else
        {
            cancelRequested=false;progress.Visible=false;DisplayEnabled();if(setup.Visible)installButton.Enabled=recoverState||source.SelectedIndex>=0;
            if(status.Text==Lang.T("working"))status.Text=Lang.T(gameRunning?"running":"ready");
        }
        UpdateInternetControls();
        RefreshUpdateControls();
        UpdateDirectoryControls();
        UpdateGraphicsDraft();
        UpdateRecoveryControls();
        ApplyEditionCapabilities();
        if(value)focusWhileBusy=ActiveControl;
        else{RestoreFocus();RefreshStaleDirectory();}
    }
    private static IEnumerable<Control> Descendants(Control parent)
    { foreach(Control control in parent.Controls){yield return control;foreach(var child in Descendants(control))yield return child;} }
    private async Task Guard(Func<Task> action,bool showErrors=true)
    {
        if(busy)return;
        SetBusy(true);gameRanInOperation=false;
        try{await action();}
        catch(Exception error)
        {
            pendingDirectoryGame=null;
            if(showErrors)
            {
                // A game that ran and ended with the generic failure: the status line and the history say so. No box
                // for something the player cannot act on (the specific codes below keep their explanation).
                // Neither for an operation the player stopped himself.
                bool quiet=gameRanInOperation&&error is BackendError {Code:"game_failed" or "operation_failed"}
                    ||cancelRequested&&error is BackendError {Code:"cancelled"};
                SetGameRunning(false);RestoreWindow();
                if(error is BackendError {Code:"graphics_start_reverted"})
                {
                    try{LoadSnapshot(await RunUiBackend("snapshot",new {}),acceptGraphics:true);}
                    catch(BackendError){} // Keep the error that explains the completed rollback.
                }
                if(!await TryShowSettingsRecovery(error))ShowError(error,quiet);
            }
            else status.Text=Lang.T(error is BackendError backend?backend.Code:"operation_failed");
        }
        finally
        {
            SetBusy(false);
        }
        if(pendingDirectoryGame is string pending)
        {
            pendingDirectoryGame=null;RestoreWindow();
            if(crossplayAvailable)await Guard(()=>JoinCrossplayLobby(pending));
        }
    }
    private bool gameRanInOperation;
    private void ShowError(Exception error,bool quiet=false)
    {
        string code=error is BackendError backend?backend.Code:"operation_failed";lastError=error.Message;details.Text=lastError;
        if(!testing)LauncherDiagnostics.RecordUiError(Program.AppRoot,error);
        startupDiagnosticsLink.Visible=!tabs.Visible&&!setup.Visible;
        if(setup.Visible)
        {
            setupErrorCode=code;
            RefreshSetupDetails();
            setupDetails.Visible=true;
            if(setupDetails.Parent?.Parent is Panel scroll)scroll.ScrollControlIntoView(setupDetails);
        }
        visibleErrorCode=code;status.Text=Lang.T(code);
        if(!testing&&!quiet)MessageBox.Show(this,Lang.T(code)+Environment.NewLine+Environment.NewLine+
            string.Format(Lang.T("diagnosticErrorHint"),code),Lang.T("errorTitle"),MessageBoxButtons.OK,MessageBoxIcon.Warning);
    }
    private void RestoreWindow()
    {
        ShowInTaskbar=true;
        if(WindowState==FormWindowState.Minimized)WindowState=FormWindowState.Normal;
        tray.Visible=false;Show();
    }

    internal static int SelfTest(string folder)
    {
        Directory.CreateDirectory(folder);
        var menuLayouts=new List<object>();
        try
        {
            string? pipeProbe=Environment.GetEnvironmentVariable("S7_TEST_PRIVATE_PROBE");
            string? testPython=Environment.GetEnvironmentVariable("S7_TEST_PYTHON");
            if(pipeProbe!=null&&testPython!=null)
            {
                Task.Run(async()=>
                {
                    using var channel=new InternetChannel();string received="";
                    Task pump=channel.Run(null,value=>received=value);
                    var start=new ProcessStartInfo(testPython){UseShellExecute=false,CreateNoWindow=true,RedirectStandardOutput=true,RedirectStandardError=true};
                    foreach(string argument in new[]{"-I","-B",pipeProbe,"--channel",channel.Name})start.ArgumentList.Add(argument);
                    using var client=Process.Start(start)??throw new Exception("Private channel client failed");
                    await client.WaitForExitAsync().WaitAsync(TimeSpan.FromSeconds(15));
                    await pump.WaitAsync(TimeSpan.FromSeconds(5));
                    string output=await client.StandardOutput.ReadToEndAsync();
                    if(client.ExitCode!=0||received!="weplay1.synthetic-pipe-fixture"||output.Contains("weplay1"))throw new Exception("Private channel round trip failed");
                }).GetAwaiter().GetResult();
            }
            if(!Lang.Read("en").Keys.ToHashSet().SetEquals(Lang.Read("de").Keys))throw new Exception("Translation keys differ");
            foreach(string locale in new[]{"en","de"})
                if(Lang.Read(locale).Values.Any(text=>text.Contains("\u00c3")||text.Contains("\u00c2")||text.Contains("\ufffd")))
                    throw new Exception("Translation encoding damaged: "+locale);
            string fixture="""
            {"installed":true,"updates_supported":true,"displays":[{"device":"\\\\.\\DISPLAY1","adapter":"Fixture GPU","primary":true,"x":0,"y":0,"width":1920,"height":1080,"resolutions":[[1280,720],[1920,1080]]}],"data_default":"C:\\Fixture\\Instances","source":"C:\\Fixture\\Original","renderer_policy":"dxvk","renderer_modes":["dxvk","async","gplasync","native"],"probe":{"devices":["Fixture GPU"],"failure":null},"choice":{"format":"s7-graphics-choice-v1","choice":"Fixture GPU","simple_menu":true,"display":{"device":"\\\\.\\DISPLAY1","width":1920,"height":1080,"mode":"borderless"}},"quality":{"ShaderQuality":1,"TextureQuality":1,"ObjectQuality":1,"DistanceCulling":1,"ShadowQuality":1,"WaterQuality":1,"ClutterQuality":1,"Shadows":1,"SSAO":0,"DepthOfField":0,"SunShafts":0,"Parallax":0,"Antialiasing":1},"player_name":"Tester","renderer":"dxvk","current":"C:\\Fixture\\Game","update_available":false}
            """;
            using var json=JsonDocument.Parse(fixture);
            foreach(string language in new[]{"en","de"})
            {
                Lang.Set(language,false);
                foreach(bool publicLobby in new[]{false,true})
                {
                    var consent=BuildInternetConsent(publicLobby);using var dialog=consent.Dialog;
                    if(dialog.TopMost)throw new Exception("The consent dialog must never be forced on top of other windows");
                    if(dialog.AcceptButton!=consent.Connect||consent.Connect.DialogResult!=DialogResult.OK)throw new Exception("Allow must answer the consent question");
                    dialog.StartPosition=FormStartPosition.Manual;dialog.Location=new Point(-30000,-30000);dialog.ShowInTaskbar=false;
                    dialog.Show();Application.DoEvents();
                    if(consent.Body.Visible||!consent.Details.Visible)throw new Exception("The consent question must start short, with its details on demand");
                    using var consentImage=new Bitmap(dialog.Width,dialog.Height);
                    dialog.DrawToBitmap(consentImage,new Rectangle(0,0,dialog.Width,dialog.Height));
                    consentImage.Save(Path.Combine(folder,language+(publicLobby?"-public-consent.png":"-private-consent.png")));dialog.Close();
                }
                Lang.Set(language,false);using var form=new MainForm(false,true);form.StartPosition=FormStartPosition.Manual;form.Location=new Point(-30000,-30000);form.ShowInTaskbar=false;
                if(form.releaseVersion.Text!="rc4.23-dev.4"||Program.ReleaseVersion!="rc4.23-dev.4")throw new Exception("Release version label must be exactly rc4.23-dev.4");
                if(Program.DisplayVersion("2.0.0-rc4.0+fixture")!="rc4.00")throw new Exception("Technical update version leaked into display");
                form.LoadSnapshot(json.RootElement,acceptGraphics:true);form.ShowMain();form.Show();Application.DoEvents();
                form.ShowSettings(form.networkPage);
                if(form.networkAdvancedBody.Visible)throw new Exception("The LAN discovery port must stay behind Advanced");
                form.networkAdvanced.Checked=true;Application.DoEvents();
                if(!form.networkAdvancedBody.Visible)throw new Exception("Advanced did not reveal the LAN discovery port");
                if(form.lanDiscoveryPort.Value!=DefaultLanDiscoveryPort)throw new Exception("LAN discovery must default to 9112");
                int requestedPort=0;
                form.testUiBackend=(action,data)=>{
                    if(action!="lan-port")throw new Exception("Unexpected LAN settings action");
                    requestedPort=JsonSerializer.SerializeToElement(data).GetProperty("port").GetInt32();
                    return Task.FromResult(JsonSerializer.SerializeToElement(new {lan_discovery_port=requestedPort}));
                };
                try
                {
                    form.lanDiscoveryPort.Value=19112;
                    ((Button)form.labels.Single(item=>item.Value=="lanSavePort").Key).PerformClick();
                    if(requestedPort!=19112||form.savedLanDiscoveryPort!=19112)throw new Exception("LAN port was not saved");
                    ((Button)form.labels.Single(item=>item.Value=="lanResetPort").Key).PerformClick();
                    if(requestedPort!=DefaultLanDiscoveryPort||form.lanDiscoveryPort.Value!=DefaultLanDiscoveryPort)
                        throw new Exception("LAN port was not restored");
                }
                finally{form.testUiBackend=null;form.networkAdvanced.Checked=false;form.tabs.SelectedTab=form.homePage;}
                form.TestStandaloneEdition(json.RootElement,folder,language);
                form.TestCrossplayEdition(json.RootElement,folder,language);
                form.TestLauncherResilience(json.RootElement);
                TestLauncherAudit(json.RootElement);
                TestLauncherInteractions(json.RootElement);
                TestLauncherPresentation(json.RootElement);
                TestLauncherRooms(json.RootElement);
                TestLauncherDirectoryState(json.RootElement);
                TestLauncherLifecycle(json.RootElement);
                TestLauncherStartup(json.RootElement,folder,language);
                TestLauncherComfort(json.RootElement,folder,language);
                form.tabs.SelectedTab=form.homePage;Application.DoEvents();
                if(form.tabs.TabPages.Count!=3||!form.tabs.TabPages.Cast<TabPage>().SequenceEqual(new[]{form.homePage,form.settingsPage,form.helpPage}))
                    throw new Exception("The launcher must have exactly the tabs Start, Settings and Help");
                if(!form.settingsTabs.TabPages.Cast<TabPage>().SequenceEqual(new[]{form.graphicsPage,form.gameLanguagePage,form.networkPage,form.updatesPage,form.communityPage}))
                    throw new Exception("Settings must hold the sections Graphics, Game language, Network, Updates and Community");
                var startKeys=Descendants(form).OfType<Button>().Where(button=>form.labels.TryGetValue(button,out var key)&&key is "playButton" or "lanPlayButton").Select(button=>form.labels[button]).ToArray();
                if(!startKeys.SequenceEqual(new[]{"playButton","lanPlayButton"})||!form.startButton.Visible||!form.lanStartButton.Visible
                    ||form.startButton.Parent!=form.startActionBar||form.lanStartButton.Parent!=form.startActionBar)
                    throw new Exception("There must be exactly the start button and the LAN start: "+string.Join(",",startKeys));
                if(form.homePage.Contains(form.directoryGames)==false||!form.playerField.Visible)throw new Exception("Start page lost the games list or the name field");
                using var request=JsonDocument.Parse(JsonSerializer.Serialize(form.GraphicsRequest()));
                var output=request.RootElement.GetProperty("choice").GetProperty("display");
                if(output.GetProperty("mode").GetString()!="borderless"||output.GetProperty("width").GetInt32()!=1920||form.resolution.Enabled)throw new Exception("Borderless controls failed");
                if(form.anisotropicFiltering.Checked)throw new Exception("Legacy preferences force texture filtering");
                if(form.detailLevel.Value!=0||form.detailedShadows.Checked||form.extendedShadowRange.Checked)throw new Exception("Legacy preferences force visual detail");
                if(form.detailLevel.Enabled||form.detailedShadows.Enabled||form.extendedShadowRange.Enabled)throw new Exception("Unsupported adapter exposes visual controls");
                form.visualDetailAvailable=true;form.DisplayEnabled();
                form.detailLevel.Value=1;form.detailedShadows.Checked=true;form.extendedShadowRange.Checked=true;
                using(var detailed=JsonDocument.Parse(JsonSerializer.Serialize(form.GraphicsRequest())))
                {
                    var detailChoice=detailed.RootElement.GetProperty("choice");
                    if(!detailChoice.GetProperty("extended_detail").GetBoolean()||!detailChoice.GetProperty("detailed_shadows").GetBoolean()||!detailChoice.GetProperty("extended_shadow_range").GetBoolean())
                        throw new Exception("Visual detail choices lost in request");
                }
                form.midsummerToneAvailable=true;form.DisplayEnabled();form.midsummerTone.Checked=true;
                form.SetAntialiasingMode("smaa");form.contactShadows.Checked=true;form.ultraShadows.Checked=true;form.maximumFx.Checked=true;
                using(var tone=JsonDocument.Parse(JsonSerializer.Serialize(form.GraphicsRequest())))
                    if(!form.midsummerTone.Enabled||!form.antialiasing.Enabled||!form.contactShadows.Enabled
                        ||!tone.RootElement.GetProperty("choice").GetProperty("midsummer_tone").GetBoolean()
                        ||!tone.RootElement.GetProperty("choice").GetProperty("enhanced_aa").GetBoolean()
                        ||!tone.RootElement.GetProperty("choice").GetProperty("contact_shadows").GetBoolean()
                        ||!tone.RootElement.GetProperty("choice").GetProperty("ultra_shadows").GetBoolean()
                        ||!tone.RootElement.GetProperty("choice").GetProperty("maximum_fx").GetBoolean())throw new Exception("Visual quality choice lost");
                form.midsummerTone.Checked=form.contactShadows.Checked=form.ultraShadows.Checked=form.maximumFx.Checked=false;
                form.SetAntialiasingMode("off");
                form.detailLevel.Value=0;form.detailedShadows.Checked=false;form.extendedShadowRange.Checked=false;
                form.ApplyQualityPreset(false);
                using(var preset=JsonDocument.Parse(JsonSerializer.Serialize(form.GraphicsRequest())))
                {
                    var values=preset.RootElement.GetProperty("quality");
                    if(values.GetProperty("DepthOfField").GetInt32()!=0||values.GetProperty("ObjectQuality").GetInt32()!=1||
                        values.GetProperty("TextureQuality").GetInt32()!=2||!preset.RootElement.GetProperty("choice").GetProperty("anisotropic_filtering").GetBoolean())
                        throw new Exception("Clear landscape preset failed");
                }
                form.ApplyQualityPreset(true);
                if(form.qualities["ObjectQuality"].SelectedIndex!=2)throw new Exception("Object detail preset failed");
                form.visualDetailAvailable=true;form.midsummerToneAvailable=true;
                form.ApplyRecommendedGraphics();
                using(var recommended=JsonDocument.Parse(JsonSerializer.Serialize(form.GraphicsRequest())))
                {
                    var choice=recommended.RootElement.GetProperty("choice");
                    if(recommended.RootElement.GetProperty("renderer_policy").GetString()!="dxvk"
                        ||recommended.RootElement.GetProperty("quality").GetProperty("Antialiasing").GetInt32()!=0
                        ||choice.GetProperty("ultra_shadows").GetBoolean()||choice.GetProperty("maximum_fx").GetBoolean()
                        ||choice.GetProperty("midsummer_tone").GetBoolean()||choice.GetProperty("contact_shadows").GetBoolean()
                        ||!new[]{"extended_detail","detailed_shadows","extended_shadow_range","enhanced_aa"}.All(name=>choice.GetProperty(name).GetBoolean()))
                        throw new Exception("Recommended graphics profile failed");
                }
                form.ShowSettings(form.graphicsPage);Application.DoEvents();
                var beforeMaximum=JsonSerializer.SerializeToElement(form.GraphicsRequest()).GetProperty("choice");
                form.graphicsMaximum.PerformClick();
                var maximum=JsonSerializer.SerializeToElement(form.GraphicsRequest());
                var maximumChoice=maximum.GetProperty("choice");
                var maximumQuality=maximum.GetProperty("quality");
                if(maximum.GetProperty("renderer_policy").GetString()!="dxvk"
                    ||maximumQuality.GetProperty("Antialiasing").GetInt32()!=0
                    ||maximumQuality.GetProperty("DepthOfField").GetInt32()!=0
                    ||form.qualities.Keys.Any(name=>maximumQuality.GetProperty(name).GetInt32()!=2)
                    ||!new[]{"Shadows","SSAO","SunShafts","Parallax"}.All(name=>maximumQuality.GetProperty(name).GetInt32()==1)
                    ||!new[]{"anisotropic_filtering","extended_detail","detailed_shadows","extended_shadow_range",
                        "enhanced_aa","midsummer_tone","ultra_shadows","maximum_fx"}.All(name=>maximumChoice.GetProperty(name).GetBoolean())
                    ||maximumChoice.GetProperty("contact_shadows").GetBoolean()
                    ||!new[]{"choice","simple_menu","display"}.All(name=>maximumChoice.GetProperty(name).GetRawText()==beforeMaximum.GetProperty(name).GetRawText()))
                    throw new Exception("Maximum preset did not keep the sharp foliage settings and local device choices");
                var dualAa=System.Text.Json.Nodes.JsonNode.Parse(json.RootElement.GetRawText())!.AsObject();
                dualAa["midsummer_tone_supported"]=true;
                dualAa["choice"]!["enhanced_aa"]=true;
                form.LoadSnapshot(JsonSerializer.SerializeToElement(dualAa),acceptGraphics:true);
                var legacyAa=JsonSerializer.SerializeToElement(form.GraphicsRequest());
                if(form.AntialiasingMode!="smaa"||legacyAa.GetProperty("quality").GetProperty("Antialiasing").GetInt32()!=0)
                    throw new Exception("A legacy double-AA configuration did not resolve to SMAA");
                foreach(var mode in new[]{"game","off","smaa"})
                {
                    form.SetAntialiasingMode(mode);
                    var aaRequest=JsonSerializer.SerializeToElement(form.GraphicsRequest());
                    if(aaRequest.GetProperty("quality").GetProperty("Antialiasing").GetInt32()!=(mode=="game"?1:0)
                        ||aaRequest.GetProperty("choice").GetProperty("enhanced_aa").GetBoolean()!=(mode=="smaa"))
                        throw new Exception("Antialiasing is not exclusive");
                }
                form.graphicsEffectDetails.Checked=true;
                for(int i=1;i<form.renderer.Items.Count;i++)
                {
                    form.renderer.SelectedIndex=i;
                    form.ApplyRecommendedGraphics();
                    using var alternative=JsonDocument.Parse(JsonSerializer.Serialize(form.GraphicsRequest()));
                    if(!form.GraphicsDirty||form.graphicsGpuField.Visible||form.antialiasing.Items.Count!=2
                        ||form.anisotropicFiltering.Visible||form.midsummerTone.Visible||form.contactShadows.Visible||form.graphicsMaximum.Visible
                        ||form.AntialiasingMode!="game"
                        ||alternative.RootElement.GetProperty("renderer_policy").GetString()!=new[]{"async","gplasync","native"}[i-1])
                        throw new Exception("Graphics override is unavailable or exposes a DXVK 3 setting");
                }
                form.DiscardGraphicsDraft();
                if(form.RendererMode!="dxvk"||form.AntialiasingMode!="smaa"||form.GraphicsDirty)
                    throw new Exception("Renderer draft was not discarded");
                dualAa["visual_detail_supported"]=true;
                dualAa["lod_steps_supported"]=true;
                dualAa["compat_smaa_supported"]=true;
                dualAa["choice"]!["extended_detail"]=true;
                form.LoadSnapshot(JsonSerializer.SerializeToElement(dualAa),acceptGraphics:true);
                if(form.detailLevel.Maximum!=4||form.detailLevel.Value!=1)
                    throw new Exception("The old LOD choice did not become the +50% step");
                dualAa["lod_maximum"]=5;
                form.LoadSnapshot(JsonSerializer.SerializeToElement(dualAa),acceptGraphics:true);
                if(form.detailLevel.Maximum!=5)throw new Exception("The adapter's extended LOD step is unavailable");
                foreach(int index in new[]{1,2})
                {
                    form.renderer.SelectedIndex=index;
                    form.ApplyRecommendedGraphics();
                    form.detailLevel.Value=5;
                    form.linkShadowRange.Checked=true;
                    var compat=JsonSerializer.SerializeToElement(form.GraphicsRequest());
                    var compatChoice=compat.GetProperty("choice");
                    if(form.graphicsMaximum.Visible||form.midsummerTone.Visible||form.extendedShadowRange.Visible
                        ||form.AntialiasingMode!="smaa"||compat.GetProperty("quality").GetProperty("Antialiasing").GetInt32()!=0
                        ||compatChoice.GetProperty("detail_level").GetInt32()!=5||!compatChoice.GetProperty("link_shadow_range").GetBoolean()
                        ||form.detailLevelValue.Text!="+400 %")
                        throw new Exception("Compatibility SMAA or linked LOD range is unavailable");
                }
                form.LoadSnapshot(json.RootElement,acceptGraphics:true);
                form.visualDetailAvailable=true;form.DisplayEnabled();
                if(!form.detailLevel.Enabled||!form.detailedShadows.Enabled||!form.extendedShadowRange.Enabled||!form.ultraShadows.Enabled)throw new Exception("DXVK visual detail controls unavailable");
                form.tabs.SelectedTab=form.homePage;form.internetAvailable=true;form.UpdateInternetControls();Application.DoEvents();
                void Capture(string name)
                {
                    Application.DoEvents();using var image=new Bitmap(form.Width,form.Height);
                    form.DrawToBitmap(image,new Rectangle(0,0,form.Width,form.Height));image.Save(Path.Combine(folder,language+"-"+name+".png"));
                }
                form.SetBusy(true);form.SetBusy(false);
                if(form.status.Text!=Lang.T("ready"))throw new Exception("Navigation leaves a stale busy message");
                string share=Community.InvitationMessage("weplay1.synthetic-pipe-fixture",language);
                if(Community.InvitationCode(share)!="weplay1.synthetic-pipe-fixture"||!share.Contains(Community.DiscordUrl)||Community.DiscordCode!="j2eQgVzssc")
                    throw new Exception("Discord sharing failed");
                foreach(string invalid in new[]{Community.DiscordUrl,"https://example.invalid/#weplay1.secret","text\nweplay1.secret","weplay1.secret\nuntrusted"})
                {try{Community.InvitationCode(invalid);throw new Exception("Unsafe invitation accepted");}catch(BackendError){}}
                form.directoryAvailable=true;form.crossplayAvailable=true;form.directoryConnected=true;form.publicHostingAvailable=true;form.UpdateInternetControls();
                using(var directory=JsonDocument.Parse("""{"connected":true,"games":[{"id":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa","title":"Community game","state":"open","players":1,"capacity":4,"free_slots":3,"version":"2.0.0-rc3.12","compatible":true,"crossplay":true}]}"""))
                    form.ShowDirectory(directory.RootElement);
                form.tabs.SelectedTab=form.homePage;Application.DoEvents();form.UpdateDirectoryControls();
                if(form.directoryGames.Items.Count!=1||!form.directoryRefresh.Enabled)throw new Exception("The open-games list did not show a compatible game");
                Capture("start-with-games");
                form.SetBusy(true);if(form.startButton.Enabled||form.lanStartButton.Enabled||form.directoryRefresh.Enabled)throw new Exception("Start enabled during another operation");form.SetBusy(false);
                foreach(string row in new[]{"""{"compatible":false,"state":"open","free_slots":3}""","""{"compatible":true,"state":"full","free_slots":0}""","""{"compatible":true,"state":"started","free_slots":0}"""})
                {using var unavailable=JsonDocument.Parse(row);if(DirectoryJoinable(unavailable.RootElement))throw new Exception("Unavailable directory game enabled");}
                using(var switched=JsonDocument.Parse("""{"kind":"directory_switch","game_id":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"}"""))form.Receive(switched.RootElement);
                if(form.busy||form.internetOperation)throw new Exception("Progress notification bypassed per-room consent");
                form.status.Text=Lang.T("ready");
                foreach(var page in new[]{form.homePage,form.graphicsPage,form.networkPage,form.updatesPage,form.communityPage,form.helpPage})
                {
                    form.SelectPage(page);Application.DoEvents();form.FitMenuHeight();Application.DoEvents();
                    var scroll=page.Controls.OfType<Panel>().Single(panel=>panel.AutoScroll);
                    int overflow=scroll.DisplayRectangle.Height-scroll.ClientSize.Height;
                    int available=Screen.FromControl(form).WorkingArea.Height-16;
                    if(overflow>0&&form.Height<available)throw new Exception("Menu has unused vertical screen space");
                    menuLayouts.Add(new {language,page=page.Text,height=form.Height,available,overflow});
                    using var bitmap=new Bitmap(form.Width,form.Height);
                    form.DrawToBitmap(bitmap,new Rectangle(0,0,form.Width,form.Height));bitmap.Save(Path.Combine(folder,language+"-"+Array.IndexOf(new[]{form.homePage,form.graphicsPage,form.networkPage,form.updatesPage,form.communityPage,form.helpPage},page)+".png"));
                }
                form.ShowSettings(form.graphicsPage);form.ApplyQualityPreset(false);
                var graphicsScroll=form.graphicsPage.Controls.OfType<Panel>().Single(panel=>panel.AutoScroll);
                form.graphicsQualityDetails.Checked=true;form.graphicsEffectDetails.Checked=true;Application.DoEvents();
                graphicsScroll.ScrollControlIntoView(form.qualities["ShaderQuality"]);Capture("graphics-quality");
                graphicsScroll.ScrollControlIntoView(form.anisotropicFiltering);Capture("graphics-effects");
                form.visualDetailAvailable=true;form.DisplayEnabled();
                graphicsScroll.ScrollControlIntoView(form.simple);Capture("graphics-detail");
                Size normalSize=form.Size;form.automaticMenuHeight=false;form.Size=form.MinimumSize;
                foreach(var page in new[]{form.homePage,form.graphicsPage,form.networkPage,form.updatesPage,form.communityPage})
                {
                    form.SelectPage(page);Capture("minimum-"+Array.IndexOf(new[]{form.homePage,form.graphicsPage,form.networkPage,form.updatesPage,form.communityPage},page));form.AssertPrimaryActionVisible(page);
                    if(page==form.homePage&&!(form.startButton.Visible&&form.lanStartButton.Visible))throw new Exception("A start button is not visible at the minimum window size");
                }
                form.Size=normalSize;form.automaticMenuHeight=true;
                var discordButtons = Descendants(form).OfType<ButtonBase>().Where(button => ReferenceEquals(button.Image, form.discordSymbol))
                    .Select(button => form.labels[button]).OrderBy(key => key, StringComparer.Ordinal).ToArray();
                var discordMarks = Descendants(form).OfType<PictureBox>().Where(mark => ReferenceEquals(mark.Image, form.discordSymbol)).ToArray();
                if(discordMarks.Length != 1 || discordMarks[0].Parent != form.discordLink.Parent
                    ||!discordButtons.SequenceEqual(new[]{"discordOpen","discordOpen"})
                    ||Descendants(form).OfType<Label>().Any(label => ReferenceEquals(label.Image,form.discordSymbol))
                    ||form.labels.Any(item => (item.Value=="startGuide") && item.Key.Padding.Left != 0))
                    throw new Exception("Discord symbols must appear only on controls that open Discord");
                form.tabs.SelectedTab=form.helpPage;
                var helpScroll=(Panel)form.helpPage.Controls[0];
                helpScroll.AutoScrollPosition=Point.Empty;
                Application.DoEvents();Capture("help-start-guide");
                helpScroll.AutoScrollPosition=new Point(0,helpScroll.DisplayRectangle.Height);Application.DoEvents();
                using(var supportImage=new Bitmap(form.Width,form.Height))
                {form.DrawToBitmap(supportImage,new Rectangle(0,0,form.Width,form.Height));supportImage.Save(Path.Combine(folder,language+"-help-community.png"));}
                form.updatesSupported=true;
                using(var offered=JsonDocument.Parse("""{"available":true,"version":"2.0.0-rc4.12","sequence":41,"notes":"UI fixture","reason":"available"}"""))form.ShowUpdateResult(offered.RootElement);
                form.tabs.SelectedTab=form.homePage;Application.DoEvents();
                if(!form.homeUpdateInstall.Visible||!form.homeUpdateInstall.Enabled||!form.homeUpdateNotice.Text.Contains("rc4.12")||form.homeUpdateNotice.Text.Contains("2.0.0")||form.globalUpdateLink.Text.Contains("2.0.0"))throw new Exception("Update notice must display rc4.12 without a technical prefix");
                form.SetBusy(true);if(form.homeUpdateInstall.Enabled)throw new Exception("Update enabled during another operation");form.SetBusy(false);
                using(var updateImage=new Bitmap(form.Width,form.Height))
                {form.DrawToBitmap(updateImage,new Rectangle(0,0,form.Width,form.Height));updateImage.Save(Path.Combine(folder,language+"-update-found.png"));}
                // Opt-in version selection: switching back defaults to the release below the installed one.
                form.updateVersions=[(58,"rc4.18-dev.5",true),(57,"rc4.18-dev.4",false),(56,"rc4.18-dev.3",false)];
                form.updateVersionsKey="updateVersionsReady";form.updateVersionChoice.SelectedIndex=-1;form.FillUpdateVersions();
                form.ShowSettings(form.updatesPage);form.updateShowVersions.Checked=true;Application.DoEvents();
                if(!form.updateVersionsPanel.Visible||form.updateVersionChoice.SelectedIndex!=1||!form.updateVersionInstall.Enabled
                    ||form.updateVersionChoice.Items[0]?.ToString()?.Contains("rc4.18-dev.5 (")!=true||!form.updateVersionsNotice.Text.Contains('3'))
                    throw new Exception("Version selection must list signed releases and preselect the previous one");
                form.updateVersionChoice.SelectedIndex=0;if(form.updateVersionInstall.Enabled)throw new Exception("The installed version must not be installable again");
                form.updateVersionChoice.SelectedIndex=1;
                using(var versionsImage=new Bitmap(form.Width,form.Height))
                {form.DrawToBitmap(versionsImage,new Rectangle(0,0,form.Width,form.Height));versionsImage.Save(Path.Combine(folder,language+"-update-versions.png"));}
                form.updateShowVersions.Checked=false;
                form.tabs.Visible=false;form.setup.Visible=true;form.source.Items.Add(new Item("C:\\Fixture\\Original","C:\\Fixture\\Original"));form.source.SelectedIndex=0;form.setupNotice.Text=Lang.T("found");Application.DoEvents();
                if(!form.setupNetwork.Visible||!form.setupNetwork.Enabled||!form.setupNetwork.Text.Contains("Windows"))
                    throw new Exception("Setup network permissions must be visible and say what deselecting them means");
                var savedSetup=System.Text.Json.Nodes.JsonNode.Parse(json.RootElement.GetRawText())!.AsObject();
                savedSetup.Remove("network_setup_preferred");
                form.LoadSnapshot(JsonSerializer.SerializeToElement(savedSetup),acceptGraphics:true);
                if(!form.setupNetwork.Checked)throw new Exception("Setup network permissions must be on without a saved decision");
                savedSetup["network_setup_preferred"]=false;
                form.LoadSnapshot(JsonSerializer.SerializeToElement(savedSetup),acceptGraphics:true);
                if(form.setupNetwork.Checked)throw new Exception("Setup did not restore the saved deselection of the network setup");
                savedSetup["network_setup_preferred"]=true;
                form.LoadSnapshot(JsonSerializer.SerializeToElement(savedSetup),acceptGraphics:true);
                if(!form.setupNetwork.Checked)throw new Exception("Setup did not restore the saved network preference");
                if(!form.setupHelp.Visible||!form.setupHelp.Enabled)throw new Exception("Setup help is unreachable");
                form.setupHelp.PerformClick();Application.DoEvents();
                if(!form.setupDetails.Visible||form.setupDetails.Text!=Lang.T("setupHelpIntro"))throw new Exception("Setup help requires a successful install");
                form.ShowError(new BackendError("operation_failed","Repair diagnostic fixture"));
                if(!form.setupDetails.Visible||!form.setupDetails.Text.Contains("Repair diagnostic fixture"))throw new Exception("Setup error details are hidden");
                form.testUiBackend=(action,_)=>Task.FromException<JsonElement>(new BackendError("package_invalid","private fixture path"));
                try
                {
                    var report=form.CollectDiagnostics().GetAwaiter().GetResult();
                    if(report["backend_status"]?.GetValue<string>()!="unavailable"||report.ToJsonString().Contains("private fixture path"))
                        throw new Exception("Setup diagnostics should remain exportable without the backend");
                }
                finally{form.testUiBackend=null;}
                using var setupImage=new Bitmap(form.Width,form.Height);form.DrawToBitmap(setupImage,new Rectangle(0,0,form.Width,form.Height));setupImage.Save(Path.Combine(folder,language+"-setup.png"));
                form.TestNativeGraphicsUi(folder,language);
                form.TestOn12Ui(folder,language);
                form.TestRemasterDataUi(folder,language);
                form.TestGameLanguageUi(folder,language);
                form.DiscardGraphicsDraft();form.Close();
                TestPrimaryActionScaling(json.RootElement,folder,language);
            }
            File.WriteAllText(Path.Combine(folder,"result.json"),JsonSerializer.Serialize(new {
                native_graphics_ui_checked=true,
                passed=true,checks=new[]{"translation_keys","release_version_exact_rc411_and_update_prefix_hidden","lan_port_save_and_restore","setup_help_and_error_details","setup_diagnostics_without_backend","setup_network_permission_default_on","borderless_native_resolution","renderer_selection_and_draft","maximum_preset_uses_smaa_without_game_aa","exclusive_antialiasing_and_pipeline_options","compatibility_smaa_and_linked_lod_steps",
                    "graphics_presets_and_filtering","bilingual_pages_rendered","navigation_ready_status","invitation_join_guard","internet_game_lifecycle_guidance",
                    "discord_community_and_share","minimum_window_pages_rendered","menus_fit_or_screen_height_limit","home_update_notice_and_busy_guard",
                    "easytier_consent_defaults_denied","discord_symbols_only_on_community_links","room_switch_requires_fresh_consent","three_tabs_and_four_settings_sections","one_start_button_and_display_only_game_list",
                    "start_button_visible_at_minimum_size","lan_port_behind_advanced",
                    "wheel_scrolls_focus_returns_cancel_and_pages_during_a_match","uninstall_window_says_what_happened",
                    "graphics_draft_save_discard_cancel","hardware_refresh_preserves_draft","local_refresh_stale_and_obsolete_results",
                    "language_and_cancel_io_error_boundaries","primary_actions_visible_at_minimum_size",
                    "silent_join_cancel_click_cancels_while_busy",
                    "save_refresh_failure_discard_save_uses_committed_generation","unsupported_modern_presets_explained_and_disabled",
                    "settings_conflict_diagnostics_confirm_stale_token_restore_detach_journey","recovery_actions_visible_at_125_150_percent",
                    "primary_actions_at_125_150_percent_geometry_and_text_scale",
                    "gold_and_history_start_pages","lobby_consent_asks_seat_count_only_when_creating"},menu_layouts=menuLayouts,private_pipe_roundtrip=pipeProbe!=null&&testPython!=null}));return 0;
        }
        catch(Exception error){File.WriteAllText(Path.Combine(folder,"failure.txt"),error.ToString());return 2;}
    }
}

