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

        Check("late-join-consent-is-asked-only-while-the-game-runs-and-answers-the-operation",form=>{
            form.crossplayAvailable=true;
            var sent=new List<string>();bool approve=true;int asked=0;
            form.testLateJoinCommand=sent.Add;form.testInternetConsent=_=>{asked++;return approve;};
            var late=JsonSerializer.SerializeToElement(new {kind="directory_switch",game_id=gameId,late=true});
            form.Receive(late);
            if(asked!=0||sent.Count!=0)throw new Exception("A late-join request without a running game asked for consent.");
            form.Receive(JsonSerializer.SerializeToElement(new {kind="game_started"}));
            form.Receive(late);
            approve=false;form.Receive(late);
            if(asked!=2||!sent.SequenceEqual(new[]{"late-join:yes","late-join:no"}))
                throw new Exception("The late-join consent answers were not sent: "+string.Join(",",sent));
            // A new lobby carries the number of human seats chosen in the consent dialog.
            approve=true;form.selectedHumans=3;
            form.Receive(JsonSerializer.SerializeToElement(new {kind="directory_switch",game_id=new string('0',32),late=true,create=true}));
            form.selectedHumans=2;
            if(sent.Last()!="late-join:yes:3")throw new Exception("A new lobby did not carry its seat count: "+sent.Last());
        });

        Check("late-join-asks-lan-or-public-for-a-new-lobby-and-needs-no-internet-consent-for-lan",form=>{
            form.crossplayAvailable=true;form.Receive(JsonSerializer.SerializeToElement(new {kind="game_started"}));
            var sent=new List<string>();int asked=0;string? kind="lan";
            form.testLateJoinCommand=sent.Add;form.testInternetConsent=_=>{asked++;return true;};form.testLobbyKind=()=>kind;
            int humansAsked=0;int? humans=3;form.testHumans=()=>{humansAsked++;return humans;};
            var zero=new string('0',32);
            // Without a LAN transport the backend sends no lan_create: the Internet consent path is unchanged.
            form.Receive(JsonSerializer.SerializeToElement(new {kind="directory_switch",game_id=zero,late=true,create=true,lan_create=false}));
            if(sent.Last()!="late-join:yes:2"||asked!=1)throw new Exception("A new lobby without the LAN choice changed: "+sent.Last());
            form.Receive(JsonSerializer.SerializeToElement(new {kind="directory_switch",game_id=zero,late=true,create=true,lan_create=true}));
            if(sent.Last()!="late-join:yes:3:lan"||asked!=1||humansAsked!=1)
                throw new Exception("A LAN lobby asked for Internet consent, skipped the seat count or lost its kind: "+sent.Last());
            humans=null;
            form.Receive(JsonSerializer.SerializeToElement(new {kind="directory_switch",game_id=zero,late=true,create=true,lan_create=true}));
            if(sent.Last()!="late-join:no"||humansAsked!=2)throw new Exception("Cancelling the LAN seat count still created a lobby: "+sent.Last());
            humans=3;
            kind="public";form.selectedHumans=2; // test consent bypasses the dialog that would set it
            form.Receive(JsonSerializer.SerializeToElement(new {kind="directory_switch",game_id=zero,late=true,create=true,lan_create=true}));
            if(sent.Last()!="late-join:yes:2"||asked!=2)throw new Exception("A public lobby skipped the Internet consent: "+sent.Last());
            kind=null;
            form.Receive(JsonSerializer.SerializeToElement(new {kind="directory_switch",game_id=zero,late=true,create=true,lan_create=true}));
            if(sent.Last()!="late-join:no"||asked!=2||humansAsked!=2)throw new Exception("Cancelling the kind choice still created a lobby: "+sent.Last());
            // Joining a LAN row needs no Internet consent.
            form.Receive(JsonSerializer.SerializeToElement(new {kind="directory_switch",game_id=gameId,late=true,create=false,lobby_kind="lan"}));
            if(sent.Last()!="late-join:yes"||asked!=2)throw new Exception("A LAN row asked for Internet consent: "+sent.Last());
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
