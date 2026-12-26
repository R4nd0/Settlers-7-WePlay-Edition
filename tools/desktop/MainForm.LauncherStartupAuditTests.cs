using System.Security.AccessControl;
using System.Security.Principal;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace S7Desktop;

internal sealed partial class MainForm
{
    private static void TestLauncherStartup(JsonElement fixture,string folder,string locale)
    {
        var failures=new List<string>();
        void Check(string name,Action<MainForm> exercise,bool load=true)
        {
            using var form=new MainForm(test:true) {
                StartPosition=FormStartPosition.Manual,Location=new Point(-30000,-30000),
                ShowInTaskbar=false,Opacity=0
            };
            try
            {
                if(load){form.LoadSnapshot(fixture,acceptGraphics:true);form.ShowMain();}
                form.Show();Application.DoEvents();
                exercise(form);
            }
            catch(Exception error){failures.Add(name+" - "+error.Message);}
            finally{form.gameRunning=false;form.busy=false;form.savedGraphicsDraft=null;form.Close();}
        }
        void Require(bool valid,string message){if(!valid)throw new Exception(message);}
        void Capture(MainForm form,string name)
        {
            using var image=new Bitmap(form.Width,form.Height);
            form.DrawToBitmap(image,new Rectangle(0,0,form.Width,form.Height));image.Save(Path.Combine(folder,locale+"-"+name+".png"));
        }
        JsonElement Update(bool available)=>JsonSerializer.SerializeToElement(new {
            available,version="2.0.0-rc4.99",sequence=99,notes="",reason=available?"available":"current"});

        Check("on12-choices-are-part-of-the-graphics-draft",form=>{
            var remaster=System.Text.Json.Nodes.JsonNode.Parse(fixture.GetRawText())!;remaster["on12_remaster_supported"]=true;
            form.LoadSnapshot(JsonSerializer.SerializeToElement(remaster),acceptGraphics:true);
            var fields=new[]{form.on12FrameGeneration,form.on12Upscale,form.on12Remaster};
            foreach(var field in fields)
            {
                int saved=field.SelectedIndex;field.SelectedIndex=saved==0?1:0;
                Require(form.GraphicsDirty&&form.graphicsDiscard.Enabled&&form.graphicsDraftNotice.Text==Lang.T("graphicsUnsaved"),
                    "An On12 change was shown as saved.");
                form.DiscardGraphicsDraft();
                Require(!form.GraphicsDirty&&field.SelectedIndex==saved,"Discard kept an unsaved On12 change.");
            }
            form.language.SelectedIndex=Lang.Current=="de"?1:0;
            bool dirty=form.GraphicsDirty;form.language.SelectedIndex=Lang.Current=="de"?1:0;
            Require(!dirty&&!form.GraphicsDirty,"Changing the language marked the graphics as unsaved.");
        });

        foreach(string code in new[]{"operation_failed","installation_invalid","standalone_invalid"})
            Check("failed-first-snapshot-offers-retry-and-update-"+code,form=>{
                bool broken=true;int updates=0;
                form.testUiBackend=(action,_)=>action switch {
                    "snapshot"=>broken?Task.FromException<JsonElement>(new BackendError(code,"Synthetic start failure")):Task.FromResult(fixture),
                    "recovery-status"=>Task.FromResult(JsonSerializer.SerializeToElement(new {pending=false})),
                    _=>throw new Exception("Unexpected start action: "+action)};
                form.testUpdateCheck=()=>{updates++;return Task.FromResult(Update(true));};
                AwaitUi(form.Initialise());Application.DoEvents();
                Require(form.startupRetry.Visible&&form.startupRetry.Enabled&&form.startupUpdateCheck.Visible,"No way to try again.");
                Require(updates==1&&form.globalUpdateLink.Visible&&form.globalUpdateLink.Enabled,"The newer version is not offered.");
                Rectangle bounds=form.body.RectangleToClient(form.startupRetry.RectangleToScreen(form.startupRetry.ClientRectangle));
                Require(form.body.ClientRectangle.Contains(bounds),"The retry button is outside the window.");
                Capture(form,"start-failed-"+code);
                form.startupUpdateCheck.PerformClick();Application.DoEvents();
                Require(updates==2,"The update check button did nothing.");
                broken=false;form.startupRetry.PerformClick();Application.DoEvents();
                Require(form.tabs.Visible&&!form.setup.Visible&&!form.startupFailure.Visible&&!form.recoverState,"Trying again did not open the launcher.");
            },load:false);

        Check("repair-opened-by-mistake-has-a-way-back",form=>{
            form.testUiBackend=(action,_)=>action=="detect"?Task.FromResult(JsonSerializer.SerializeToElement(new {sources=Array.Empty<object>()})):
                throw new Exception("Unexpected repair action: "+action);
            form.tabs.SelectedTab=form.helpPage;
            AwaitUi(form.Guard(form.ShowRepair));
            Require(form.setup.Visible&&form.setupBack.Visible&&form.setupBack.Enabled,"Repair has no way back.");
            Capture(form,"repair-back");
            form.setupBack.PerformClick();Application.DoEvents();
            Require(form.tabs.Visible&&!form.setup.Visible&&form.tabs.SelectedTab==form.helpPage,"Back did not return to Help.");
            // A copy that must be updated first cannot be played: no way around the setup.
            var outdated=JsonNode.Parse(fixture.GetRawText())!.AsObject();outdated["update_available"]=true;
            form.LoadSnapshot(JsonSerializer.SerializeToElement(outdated),acceptGraphics:true);
            AwaitUi(form.Guard(form.ShowRepair));
            Require(form.setup.Visible&&!form.setupBack.Visible,"Back skipped a required update.");
        });

        Check("window-closes-during-a-manual-update-check",form=>{
            var answer=new TaskCompletionSource<JsonElement>();
            form.testUpdateCheck=()=>answer.Task;form.ShowSettings(form.updatesPage);form.SetBusy(false);Application.DoEvents();
            form.updateCheck.PerformClick();Application.DoEvents();
            Require(form.updateChecking&&!form.busy&&form.tabs.Enabled&&!form.updateCheck.Enabled,"The update check locks the window.");
            form.Close();Application.DoEvents();
            Require(form.IsDisposed,"The window stayed open during the update check.");
            answer.SetResult(Update(false));Application.DoEvents();
        });

        Check("second-start-brings-the-window-back",form=>{
            form.gameRunning=true;form.WindowState=FormWindowState.Minimized;Application.DoEvents();
            Require(form.tray.Visible,"The fixture window is not in the notification area.");
            bool shown=false;nint window=form.Handle;var second=Task.Run(()=>shown=RunningWindow.Show(TimeSpan.FromSeconds(2),window));
            AwaitUi(second);Application.DoEvents();
            Require(shown&&form.WindowState==FormWindowState.Normal&&!form.tray.Visible,"The running window did not come back.");
        });

        string name="Local\\S7Launcher-Test-"+Guid.NewGuid().ToString("N");
        if(RunningWindow.Exists(name))failures.Add("An unused name counts as a running launcher.");
        using(new Mutex(true,name))if(!RunningWindow.Exists(name))failures.Add("A running launcher was not recognised.");
        try{TestFolderAccess();}catch(Exception error){failures.Add("folder-access - "+error.Message);}
        if(failures.Count>0)throw new Exception(string.Join(Environment.NewLine,failures));
    }

    private static void TestFolderAccess()
    {
        void Require(bool valid,string message){if(!valid)throw new Exception(message);}
        using var identity=WindowsIdentity.GetCurrent();var user=identity.User!;
        // Rights are only described here, never set on a real folder.
        string[] Read(string rules,string? owner=null)
        {
            var security=new DirectorySecurity();
            security.SetSecurityDescriptorSddlForm("O:"+(owner??user.Value)+"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;"+user.Value+")"+rules);
            return FolderAccess.Others(security,user).ToArray();
        }
        Require(Read("").Length==0,"The player's own folder is reported.");
        Require(Read("(A;OICI;0x1200a9;;;BU)(A;OICIIO;FA;;;CO)").Length==0,"Read access or CREATOR OWNER is reported.");
        Require(Read("(A;;FA;;;S-1-5-80-956008885-3418522649-1831038044-1853292631-2271478464)").Length==0,"TrustedInstaller is reported.");
        Require(Read("(A;OICI;0x1301bf;;;AU)").SequenceEqual(["S-1-5-11"]),"A folder on a drive root is not reported.");
        Require(Read("(A;OICI;GA;;;WD)").SequenceEqual(["S-1-1-0"]),"Full access for everyone is not reported.");
        Require(Read("(D;OICI;0x1301bf;;;AU)(A;OICI;0x1301bf;;;AU)").Length==0,"Denied access is reported.");
        Require(Read("(A;OICI;FA;;;S-1-5-21-1-2-3-4321)").Length==0,"An account of an earlier Windows installation is reported.");
        Require(Read("","S-1-5-32-545").SequenceEqual(["S-1-5-32-545"]),"A foreign owner is not reported.");

        string? kept=null;int asked=0;bool answer=false;
        bool Decide(params string[] others)=>FolderAccess.Decide(others,()=>kept,value=>kept=value,()=>{asked++;return answer;});
        Require(Decide()&&asked==0,"A private folder asks.");
        Require(!Decide("S-1-5-11")&&asked==1&&kept==null,"No was not respected.");
        answer=true;Require(Decide("S-1-5-11")&&Decide("S-1-5-11")&&asked==2,"Yes was not remembered.");
        Require(Decide("S-1-1-0","S-1-5-11")&&asked==3,"More access did not ask again.");
        // A missing folder and the real one: read without an error.
        FolderAccess.Others(Path.Combine(Path.GetTempPath(),"weplay-missing-"+Guid.NewGuid().ToString("N")));
        FolderAccess.Others(Program.AppRoot);
    }
}
