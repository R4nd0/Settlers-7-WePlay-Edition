using System.Reflection;
using System.Text.Json;

namespace S7Desktop;

internal sealed partial class MainForm
{
    private static void TestLauncherLifecycle(JsonElement fixture)
    {
        var failures=new List<string>();
        void Check(string name,Action<MainForm> exercise)
        {
            using var form=new MainForm(test:true) {
                StartPosition=FormStartPosition.Manual,Location=new Point(-30000,-30000),
                ShowInTaskbar=false,Opacity=0
            };
            try
            {
                form.LoadSnapshot(fixture,acceptGraphics:true);
                form.ShowMain();form.Show();Application.DoEvents();
                exercise(form);
            }
            catch(Exception error){failures.Add(name+" — "+error.Message);}
            finally
            {
                form.CloseGameInvitation();
                form.gameRunning=false;form.busy=false;form.savedGraphicsDraft=null;form.Close();
            }
        }

        const string gameId="aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
        Check("failed-action-does-not-open-the-next-room-consent",form=>{
            form.crossplayAvailable=true;form.pendingDirectoryGame=gameId;
            int prompts=0;
            form.testInternetConsent=_=>{prompts++;return false;};
            form.testUiBackend=(action,data)=>Task.FromResult(JsonSerializer.SerializeToElement(new {pending=false}));
            AwaitUi(form.Guard(()=>Task.FromException(new BackendError("operation_failed","Synthetic failure before room switch"))));
            if(prompts!=0||form.pendingDirectoryGame!=null)
                throw new Exception("A failed operation started the queued room switch.");
        });

        Check("nothing-opens-or-changes-in-the-launcher-while-the-game-handles-weplay-online",form=>{
            form.crossplayAvailable=true;
            int asked=0;form.testInternetConsent=_=>{asked++;return true;};
            form.Receive(JsonSerializer.SerializeToElement(new {kind="game_started"}));
            string running=form.status.Text;
            // An in-game Create or Join: the backend uses the remembered permission and reports through the game's
            // own status line. Neither its events nor an older backend's late request open or change anything here.
            form.Receive(JsonSerializer.SerializeToElement(new {kind="directory_switch",game_id=gameId,late=true}));
            form.Receive(JsonSerializer.SerializeToElement(new {kind="directory_switch",game_id=new string('0',32),late=true,create=true}));
            foreach(var state in new[]{"consent","verifying","connecting","failed","in_lobby","idle","restarting"})
                form.Receive(JsonSerializer.SerializeToElement(new {kind="online_session",state,reason=state=="failed"?"overlay_failed":"",detail=""}));
            foreach(var phase in new[]{"internet_connect","internet_connected","lan_search","lan_connect"})
                form.Receive(JsonSerializer.SerializeToElement(new {kind="progress",phase,current=0L,total=0L}));
            form.Receive(JsonSerializer.SerializeToElement(new {kind="online_note",code="directory_unavailable"}));
            // Warnings while the game runs are for the history only: no status line, no balloon.
            form.Receive(JsonSerializer.SerializeToElement(new {kind="warning",code="directory_unavailable"}));
            form.Receive(JsonSerializer.SerializeToElement(new {kind="warning",code="memory_warning",level="low"}));
            if(asked!=0||form.status.Text!=running||form.tray.Visible||Application.OpenForms.OfType<Form>().Any(open=>open!=form&&open.Owner==form))
                throw new Exception("The launcher asked, warned or opened a window while the game was running: "+form.status.Text);
        });

        Check("the-internet-permission-is-asked-once-before-the-start-and-remembered-with-its-version",form=>{
            string root=Path.Combine(Path.GetTempPath(),"weplay-consent-"+Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(root);
            try
            {
                form.testOnlineSettingsRoot=root;form.LoadOnlineSettings();form.crossplayAvailable=true;
                int asked=0;bool answer=false;form.testInternetConsent=_=>{asked++;return answer;};
                // Declined: remembered as asked, so the next start does not ask again; no consent is stored.
                form.AskInternetConsentBeforeStart();form.AskInternetConsentBeforeStart();
                if(asked!=1||form.InternetConsentGiven||ReadOnlineSettings(root)!=new OnlineSettings(0,InternetConsentVersion,""))
                    throw new Exception("A declined consent was not remembered as asked: "+asked);
                // Settings, Network gives it later; the backend reads the same record at the next in-game click.
                form.onlineConsent.Checked=true;
                if(!form.InternetConsentGiven||ReadOnlineSettings(root).Consent!=InternetConsentVersion)
                    throw new Exception("The settings checkbox did not store the consent.");
                form.AskInternetConsentBeforeStart();
                if(asked!=1||!form.ConfirmInternetConnection(true))throw new Exception("A remembered consent was asked again.");
                // Withdrawn in Settings: gone at once, and not asked again by itself for the same text.
                form.onlineConsent.Checked=false;
                if(form.InternetConsentGiven||ReadOnlineSettings(root).Consent!=0)throw new Exception("The consent could not be withdrawn.");
                // A consent for another text version does not count, and the launcher asks again.
                WriteOnlineSettings(root,new OnlineSettings(InternetConsentVersion+1,InternetConsentVersion+1,"Friday round"));
                form.LoadOnlineSettings();answer=true;
                if(form.InternetConsentGiven||form.lobbyTitle.Text!="Friday round")throw new Exception("A consent of another text version was accepted.");
                form.AskInternetConsentBeforeStart();
                if(asked!=2||!form.InternetConsentGiven||ReadOnlineSettings(root)!=new OnlineSettings(InternetConsentVersion,InternetConsentVersion,"Friday round"))
                    throw new Exception("A changed consent text did not ask again.");
                // Never while the game runs: the in-game panel reports the missing permission instead.
                form.onlineConsent.Checked=false;form.Receive(JsonSerializer.SerializeToElement(new {kind="game_started"}));
                if(form.ConfirmInternetConnection(true)||asked!=2)throw new Exception("The consent was asked while the game was running.");
                // An edition without crossplay is never asked.
                form.Receive(JsonSerializer.SerializeToElement(new {kind="game_finished",exit_code=0}));
                WriteOnlineSettings(root,new OnlineSettings(0,0,""));form.LoadOnlineSettings();form.crossplayAvailable=false;
                form.AskInternetConsentBeforeStart();
                if(asked!=2)throw new Exception("An edition without WePlay Online was asked for the Internet permission.");
            }
            finally{form.testOnlineSettingsRoot=null;try{Directory.Delete(root,true);}catch(IOException){}}
        });

        Check("a-restart-asked-for-in-the-game-starts-s7-again-without-a-window",form=>{
            form.singlePlayerOnly=true;form.crossplayAvailable=true;form.testInternetConsent=_=>true;
            var actions=new List<string>();int plays=0;
            form.testUiBackend=(action,data)=>{
                actions.Add(action);
                // The closing snapshot is not part of this check: the fixture ends there.
                if(action!="play")return Task.FromException<JsonElement>(new BackendError("fixture_end",""));
                return Task.FromResult(JsonSerializer.SerializeToElement(plays++==0?new {exit_code=0,weplay_restart=true}:new {exit_code=0,weplay_restart=false}));
            };
            try{AwaitUi(form.Play());}
            catch(BackendError error)when(error.Code=="fixture_end"){}
            finally{form.testUiBackend=null;}
            if(!actions.SequenceEqual(new[]{"play","play","snapshot"}))
                throw new Exception("The restart request did not start the game again exactly once: "+string.Join(",",actions));
        });

        Check("the-lan-button-starts-the-shared-lan-game-without-an-internet-question",form=>{
            form.singlePlayerOnly=false;form.crossplayAvailable=true;form.player.Text="Tester";
            var actions=new List<string>();int asked=0;
            form.testInternetConsent=_=>{asked++;return true;};
            form.testUiBackend=(action,data)=>{
                actions.Add(action);
                if(action!="lan-shared-play")return Task.FromException<JsonElement>(new BackendError("fixture_end",""));
                if(JsonSerializer.SerializeToElement(data).GetProperty("player_name").GetString()!="Tester")throw new Exception("The LAN start lost the player name.");
                return Task.FromResult(JsonSerializer.SerializeToElement(new {exit_code=0}));
            };
            try{AwaitUi(form.Play(sharedLan:true));}
            catch(BackendError error)when(error.Code=="fixture_end"){}
            finally{form.testUiBackend=null;}
            if(asked!=0||!actions.SequenceEqual(new[]{"lan-shared-play","snapshot"}))
                throw new Exception("The LAN button did not start the shared LAN game: "+asked+" "+string.Join(",",actions));
        });

        Check("stale-directory-switch-progress-does-not-replace-the-game-state",form=>{
            form.Receive(JsonSerializer.SerializeToElement(new {kind="game_started"}));
            form.Receive(JsonSerializer.SerializeToElement(new {kind="directory_switch",game_id=gameId}));
            if(form.status.Text!=Lang.T("running")||form.pendingDirectoryGame!=null)
                throw new Exception("A delayed progress event replaced the running game's status with a consent notice.");
        });

        Check("silent-join-offers-cancel-only-while-it-runs",form=>{
            form.tabs.SelectedTab=form.homePage;
            form.UpdateDirectoryControls();
            if(form.startCancel.Visible)throw new Exception("Cancel was offered without a running join.");
            form.internetOperation=form.publicRoomOperation=true;form.internetStage="connecting";form.UpdateDirectoryControls();
            if(!form.startCancel.Visible||!form.startCancel.Enabled||form.startCancel.Text!=Lang.T("internetCancel"))
                throw new Exception("A connecting restart-path join cannot be cancelled.");
            form.internetOperation=form.publicRoomOperation=false;form.UpdateDirectoryControls();
            if(form.startCancel.Visible)throw new Exception("Cancel stayed visible after the join ended.");
        });

        Check("incomplete-invitation-notification-cannot-interrupt-an-active-game",form=>{
            form.gameRunning=form.internetOperation=form.internetCreating=true;
            form.invitationRun=gameId;
            form.Receive(JsonSerializer.SerializeToElement(new {kind="invitation_requested",run=gameId}));
            form.publicRoomOperation=true;
            form.Receive(JsonSerializer.SerializeToElement(new {kind="invitation_requested",run=gameId,mode="public"}));
            if(form.invitationDialog!=null||!form.gameRunning)
                throw new Exception("An incomplete local invitation notification changed the running game.");
        });

        Check("invalid-next-game-id-is-never-queued",form=>{
            form.QueueDirectorySwitch(JsonSerializer.SerializeToElement(new {directory_game_id="missing"}));
            if(form.pendingDirectoryGame!=null)
                throw new Exception("The launcher queued a room switch without a usable game ID.");
            form.QueueDirectorySwitch(JsonSerializer.SerializeToElement(new {directory_game_id=gameId}));
            if(form.pendingDirectoryGame!=gameId)
                throw new Exception("A valid next-game selection was dropped.");
        });

        Check("escape-dismisses-the-modeless-game-invitation",form=>{
            form.gameRunning=form.internetOperation=form.internetCreating=true;
            form.invitationRun=gameId;form.internetInvite.Text="weplay1.synthetic";
            form.Receive(JsonSerializer.SerializeToElement(new {kind="invitation_requested",run=gameId,mode="private"}));
            var dialog=form.invitationDialog??throw new Exception("Invitation fixture did not open.");
            typeof(Form).GetMethod("ProcessDialogKey",BindingFlags.Instance|BindingFlags.NonPublic)!
                .Invoke(dialog,[Keys.Escape]);
            if(form.invitationDialog!=null)
                throw new Exception("Escape did not dismiss the in-game invitation.");
        });

        Check("warning-does-not-hide-a-pending-cancellation",form=>{
            form.SetBusy(true);form.RequestCancellation(()=>{});
            form.Receive(JsonSerializer.SerializeToElement(new {kind="warning",code="memory_physical_warning"}));
            if(!form.cancelRequested||form.status.Text!=Lang.T("cancelRequested"))
                throw new Exception("A warning hid the visible status of the pending cancellation.");
        });

        if(failures.Count>0)throw new Exception(string.Join(Environment.NewLine,failures));
    }
}
