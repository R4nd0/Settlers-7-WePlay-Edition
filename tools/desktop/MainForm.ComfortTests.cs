using System.Runtime.InteropServices;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace S7Desktop;

internal sealed partial class MainForm
{
    [DllImport("user32.dll",EntryPoint="SendMessageW")]
    private static extern IntPtr SendTestMessage(IntPtr window,int message,IntPtr wide,IntPtr data);

    [DllImport("user32.dll",EntryPoint="GetWindowLongW")]
    private static extern int GetTestStyle(IntPtr window,int index);

    private static void TestLauncherComfort(JsonElement fixture,string folder,string locale)
    {
        var failures=new List<string>();
        void Check(string name,Action<MainForm> exercise)
        {
            using var form=new MainForm(test:true) {StartPosition=FormStartPosition.Manual,Location=new Point(-30000,-30000),ShowInTaskbar=false,Opacity=0};
            try
            {
                form.LoadSnapshot(fixture,acceptGraphics:true);form.ShowMain();form.Show();Application.DoEvents();exercise(form);
            }
            catch(Exception error){failures.Add(name+" — "+error.Message);}
            finally{Lang.Set(locale,false);form.gameRunning=false;form.busy=false;form.savedGraphicsDraft=null;form.Close();}
        }
        void Render(Form window,string name)
        {
            using var image=new Bitmap(window.Width,window.Height);
            window.DrawToBitmap(image,new Rectangle(Point.Empty,window.Size));image.Save(Path.Combine(folder,locale+"-"+name+".png"));
        }

        Check("wheel-scrolls-the-page-and-changes-no-value",form=>{
            form.automaticMenuHeight=false;form.Size=form.MinimumSize;form.ShowSettings(form.graphicsPage);Application.DoEvents();
            var page=form.graphicsPage.Controls.OfType<Panel>().Single(panel=>panel.AutoScroll);
            form.visualDetailAvailable=true;form.DisplayEnabled();form.renderer.SelectedIndex=0;
            void Wheel(Control control)=>SendTestMessage(control.Handle,0x20A,unchecked((IntPtr)(-120<<16)),IntPtr.Zero);
            Wheel(form.renderer);
            if(form.renderer.SelectedIndex!=0)throw new Exception("The wheel changed a closed list.");
            if(page.AutoScrollPosition.Y==0)throw new Exception("The wheel over a list did not scroll the page.");
            int detail=form.detailLevel.Value;Wheel(form.detailLevel);
            decimal port=form.lanDiscoveryPort.Value;form.networkAdvanced.Checked=true;form.ShowSettings(form.networkPage);Application.DoEvents();Wheel(form.lanDiscoveryPort);
            if(form.detailLevel.Value!=detail||form.lanDiscoveryPort.Value!=port)throw new Exception("The wheel changed a slider or a number.");
        });

        Check("focus-returns-after-an-operation",form=>{
            form.ActiveControl=form.player;form.SetBusy(true);
            if(form.ActiveControl==form.player)throw new Exception("The fixture kept its focus while disabled.");
            form.SetBusy(false);
            if(form.ActiveControl!=form.player)throw new Exception("The focus went to "+form.ActiveControl?.GetType().Name);
        });

        Check("closing-during-a-match-explains-itself-and-exit-is-off",form=>{
            form.SetBusy(true);form.SetGameRunning(true);form.Close();
            if(form.IsDisposed||!form.tray.Visible||form.trayExplanations!=1)throw new Exception("The launcher went to the tray without a word.");
            if(form.trayExit.Enabled||form.trayExit.Text!=Lang.T("exitRunning")||form.tray.Icon!=form.Icon)throw new Exception("The tray offers an exit that does nothing.");
            form.RestoreWindow();form.SetGameRunning(false);
            if(!form.trayExit.Enabled||form.trayExit.Text!=Lang.T("exit"))throw new Exception("Exit stayed off after the match.");
        });

        Check("pages-stay-usable-during-a-match",form=>{
            form.SetBusy(true);
            if(form.tabs.Enabled)throw new Exception("A normal operation left the pages usable.");
            form.SetGameRunning(true);
            foreach(var page in new[]{form.homePage,form.settingsPage,form.helpPage})if(!page.Enabled)throw new Exception("Page is disabled: "+page.Text);
            form.ShowSettings(form.graphicsPage);form.qualities["TextureQuality"].SelectedIndex=form.qualities["TextureQuality"].SelectedIndex==2?1:2;Application.DoEvents();
            if(!form.renderer.Enabled||!form.graphicsRecommended.Enabled||!form.graphicsDiscard.Enabled)throw new Exception("Settings cannot be prepared during a match.");
            foreach(var action in new Control[]{form.graphicsSave,form.graphicsRestore,form.startButton,form.lanStartButton,form.maintenanceCleanup,
                form.lanDiscoveryPort,form.updateVersionInstall,form.directoryRefresh})
                if(action.Enabled)throw new Exception("Available during a match: "+action.Text);
            if(!form.helpDiagnostics.Enabled||!form.language.Enabled||form.cancelButton.Visible)throw new Exception("Help, language or Cancel is wrong during a match.");
            Render(form,"during-a-match");
            form.SetGameRunning(false);form.SetBusy(false);
            if(!form.graphicsSave.Enabled||!form.startButton.Enabled)throw new Exception("Saving stayed off after the match.");
        });

        Check("cancel-only-where-stopping-is-safe",form=>{
            void Phase(string phase)=>form.Receive(JsonSerializer.SerializeToElement(new {kind="operation_state",phase}));
            int cancels=0;form.testCancellation=()=>cancels++;
            form.SetBusy(true);form.cancelDelay.Stop();form.UpdateCancelButton();
            if(form.cancelButton.Visible)throw new Exception("Cancel was offered before the backend allowed it.");
            Phase("cancellable");
            if(!form.cancelButton.Visible||!form.cancelButton.Enabled)throw new Exception("Cancel is missing.");
            form.Receive(JsonSerializer.SerializeToElement(new {kind="progress",phase="update_download",current=52428800L,total=209715200L}));
            if(!form.status.Text.Contains("50 / 200 MB"))throw new Exception("The download shows no size: "+form.status.Text);
            Application.DoEvents();Render(form,"cancel");
            form.cancelButton.PerformClick();
            if(cancels!=1||form.cancelButton.Enabled)throw new Exception("Cancel did not reach the operation once.");
            Phase("critical");if(form.cancelButton.Visible)throw new Exception("Cancel stayed in a critical phase.");
            form.testCancellation=null;form.SetBusy(false);
        });

        Check("list-says-why-it-stands-still",form=>{
            form.directoryAvailable=true;using var listing=JsonDocument.Parse("""{"connected":true,"games":[]}""");form.ShowDirectory(listing.RootElement);
            form.SetBusy(true);if(form.directoryNotice.Text!=Lang.T("directoryPaused"))throw new Exception("Busy: "+form.directoryNotice.Text);
            form.SetGameRunning(true);if(form.directoryNotice.Text!=Lang.T("directoryPausedGame"))throw new Exception("Match: "+form.directoryNotice.Text);
            form.SetGameRunning(false);form.SetBusy(false);
            if(form.directoryLoadFailed)throw new Exception("A normal operation was reported as a failed refresh.");
            form.directoryLoadFailed=true;form.UpdateDirectoryControls();
            if(form.directoryNotice.Text!=Lang.T("directoryOffline"))throw new Exception("Offline: "+form.directoryNotice.Text);
        });

        Check("list-is-asked-only-while-somebody-looks",form=>{
            int requests=0;form.directoryAvailable=true;
            form.testDirectoryFetch=_=>{requests++;return Task.FromResult(JsonSerializer.SerializeToElement(new {connected=true,games=Array.Empty<object>()}));};
            form.windowActive=true;form.directoryAnswered=-1;form.RefreshStaleDirectory();
            if(requests!=1||form.directoryTimer.Interval!=60000)throw new Exception("The page did not load its list once.");
            form.RefreshStaleDirectory();form.ShowSettings(form.helpPage);form.tabs.SelectedTab=form.homePage;Application.DoEvents();
            if(requests!=1)throw new Exception("A fresh list was asked for again.");
            form.windowActive=false;form.directoryAnswered-=20000;AwaitUi(form.RefreshVisible());
            if(requests!=1)throw new Exception("An inactive window asked the server.");
            form.windowActive=true;form.SetBusy(true);form.SetGameRunning(true);form.RefreshStaleDirectory();
            if(requests!=1)throw new Exception("The list was asked for during a match.");
            form.SetGameRunning(false);form.SetBusy(false);
            if(requests!=2)throw new Exception("The old list stayed after the match.");
        });

        Check("restore-asks-only-with-unsaved-changes",form=>{
            var asked=new List<string>();int restored=0;form.testConfirm=key=>{asked.Add(key);return false;};
            form.testUiBackend=(_,_)=>{restored++;return Task.FromResult(fixture);};
            AwaitUi(form.RestoreGraphics());
            if(asked.Count!=0||restored!=1)throw new Exception("Restore asked without a reason.");
            form.LoadSnapshot(fixture,acceptGraphics:true);form.qualities["TextureQuality"].SelectedIndex=form.qualities["TextureQuality"].SelectedIndex==2?1:2;
            AwaitUi(form.RestoreGraphics());
            if(!asked.SequenceEqual(["graphicsRestoreQuestion"])||restored!=1||!form.GraphicsDirty)throw new Exception("Restore replaced unsaved changes without a yes.");
        });

        Check("footer-update-asks-first",form=>{
            string? asked=null;int installs=0;form.testConfirm=key=>{asked=key;return false;};form.testUiBackend=(_,_)=>{installs++;return Task.FromResult(fixture);};
            form.remoteUpdateAvailable=true;form.remoteUpdateVersion="rc4.21";AwaitUi(form.InstallUpdate());
            if(asked!="updateConfirm"||installs!=0)throw new Exception("The update started without a question.");
        });

        Check("name-for-online-play-is-offered-not-forced",form=>{
            foreach(var (name,online) in new[]{("Jörg","Joerg"),("Çelik","Celik"),("Straße 7","Strasse 7"),("Łukasz","Lukasz"),("Плей",""),("Plain","Plain"),(new string('ß',16),new string('s',24))})
                if(OnlineName(name)!=online)throw new Exception(name+" became "+OnlineName(name));
            form.crossplayAvailable=true;form.player.Text="Jörg";
            if(!form.nameHint.Visible||!form.nameSuggestion.Text.Contains("Joerg")||ValidName(form.player.Text)!="Jörg")throw new Exception("The hint is missing or the LAN name was changed.");
            Application.DoEvents();Render(form,"name-hint");
            form.player.Text=OnlineName(form.player.Text);if(form.nameHint.Visible)throw new Exception("The hint stayed for a usable name.");
            form.player.Text="  Plain ";if(form.nameHint.Visible||ValidName(form.player.Text)!="Plain")throw new Exception("Spaces around a name are an error.");
        });

        Check("startup-failure-keeps-its-reason-on-screen",form=>{
            form.setup.Visible=true;form.tabs.Visible=false;form.ShowStartupFailure(new BackendError("package_invalid",""));Application.DoEvents();
            if(!form.startupReason.Visible||form.startupReason.Text!=Lang.T("package_invalid"))throw new Exception("The reason is not on the page.");
            Render(form,"startup-failure-reason");
            form.language.SelectedIndex=Lang.Current=="de"?1:0;
            if(form.startupReason.Text!=Lang.T("package_invalid"))throw new Exception("The reason kept its former language.");
        });

        Check("cleanup-reports-what-happened",form=>{
            form.testConfirm=_=>true;object reply=new {cleaned=0};
            form.testUiBackend=(action,_)=>Task.FromResult(action=="cleanup"?JsonSerializer.SerializeToElement(reply):fixture);
            AwaitUi(form.Cleanup());if(form.status.Text!=Lang.T("cleanupNothing"))throw new Exception(form.status.Text);
            reply=new {cleaned=2};AwaitUi(form.Cleanup());if(form.status.Text!=string.Format(Lang.T("cleanupDone"),2))throw new Exception(form.status.Text);
            reply=new {cleaned=1,remaining=1};AwaitUi(form.Cleanup());if(form.status.Text!=string.Format(Lang.T("cleanupRemaining"),1,1))throw new Exception(form.status.Text);
        });

        Check("controls-have-names-for-screen-readers",form=>{
            if(form.language.AccessibleName!=Lang.T("language")||form.progress.AccessibleName!=Lang.T("progressName")
                ||form.openGraphics.AccessibleName!=Lang.T("startGraphicsChangeName"))throw new Exception("An accessible name is missing.");
            var section=form.networkAdvanced;string closed=section.AccessibleDescription??"";section.Checked=true;
            if(closed!=Lang.T("sectionClosed")||section.AccessibleDescription!=Lang.T("sectionOpen"))throw new Exception("A section does not say whether it is open.");
        });

        Check("small-screen-keeps-four-lobbies",form=>{
            form.testScreen=new Rectangle(0,0,1366,680);form.FitSmallScreen(form.ScreenArea);form.automaticMenuHeight=false;
            form.Size=new Size(1000,680);Application.DoEvents();form.FitDirectoryList();
            int line=form.directoryGames.Font.Height;
            if(form.directoryGames.Height<5*line||form.headerMotto.Visible)throw new Exception("The list is too low: "+form.directoryGames.Height);
            Application.DoEvents();
            if((GetTestStyle(form.directoryGames.Handle,-16)&0x100000)!=0||form.directoryGames.Columns.Cast<ColumnHeader>().Sum(column=>column.Width)>form.directoryGames.ClientSize.Width)throw new Exception("The list needs a horizontal scroll bar.");
            Render(form,"small-screen");
        });

        Check("uninstall-says-what-happened",_=>{
            int attempts=0;var told=new List<string>();
            using(var window=new UninstallWindow.Window(false,receive=>{
                receive(JsonSerializer.SerializeToElement(new {kind="progress",phase="cleanup",current=1L,total=2L}));
                return ++attempts==1?Task.FromException<JsonElement>(new BackendError("game_running","")):
                    Task.FromResult(JsonSerializer.SerializeToElement(new {personal_data_kept=true,saves=@"C:\Fixture\Saves"}));
            },()=>{},(text,failed)=>{told.Add(text);return failed;}) {StartPosition=FormStartPosition.Manual,Location=new Point(-30000,-30000),ShowInTaskbar=false})
            {
                window.Show();Application.DoEvents();
                if(window.Result!=0||attempts!=2||told.Count!=2||!told[0].Contains(Lang.T("uninstallFailed"))||!told[1].Contains(@"C:\Fixture\Saves"))
                    throw new Exception("Failure, retry or the place of the saves is missing: "+string.Join(" | ",told));
            }
            told.Clear();
            using var quiet=new UninstallWindow.Window(true,_=>Task.FromException<JsonElement>(new BackendError("game_running","")),()=>{},(text,_)=>{told.Add(text);return true;});
            quiet.Show();Application.DoEvents();
            if(quiet.Result!=2||told.Count!=0)throw new Exception("A silent uninstall showed a message or hid its failure.");
        });

        foreach(bool collected in new[]{true,false})
        {
            var notice=BuildSupportNotice(@"C:\Fixture\Documents\WePlay-Support.zip",collected);
            using(notice.Dialog)
            {
                notice.Dialog.StartPosition=FormStartPosition.Manual;notice.Dialog.Location=new Point(-30000,-30000);notice.Dialog.Show();Application.DoEvents();
                Render(notice.Dialog,"support-notice"+(collected?"":"-report"));notice.Dialog.Close();
            }
        }
        var directoryCode=BuildDirectoryCode();
        using(directoryCode.Dialog)
        {
            directoryCode.Dialog.StartPosition=FormStartPosition.Manual;directoryCode.Dialog.Location=new Point(-30000,-30000);directoryCode.Dialog.Show();
            Application.DoEvents();Render(directoryCode.Dialog,"directory-code");directoryCode.Dialog.Close();
        }
        if(failures.Count>0)throw new Exception(string.Join(Environment.NewLine,failures));
    }
}
