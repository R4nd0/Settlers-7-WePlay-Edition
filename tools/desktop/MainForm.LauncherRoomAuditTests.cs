using System.Text.Json;
using System.Text.Json.Nodes;

namespace S7Desktop;

internal sealed partial class MainForm
{
    private static void TestLauncherRooms(JsonElement fixture)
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
            finally{form.gameRunning=false;form.busy=false;form.savedGraphicsDraft=null;form.Close();}
        }

        Check("copying-a-markdown-code-block-can-paste-directly",_=>{
            const string invitation="weplayx1.synthetic";
            if(Community.InvitationCode("```\n"+invitation+"\n```")!=invitation||
                Community.InvitationCode("`"+invitation+"`")!=invitation)
                throw new Exception("An invitation copied from a Markdown code block was refused.");
            try{Community.InvitationCode("unrelated message "+invitation);throw new Exception("Invitation parsing should not scan arbitrary messages.");}
            catch(BackendError error)when(error.Code=="internet_invitation_invalid"){}
        });

        Check("graphics-probe-replaces-progress-with-an-outcome",form=>{
            form.status.Text=Lang.T("phase_graphics_probe");
            form.testUiBackend=(action,data)=>Task.FromResult(action=="snapshot"?fixture:JsonSerializer.SerializeToElement(new {}));
            AwaitUi(form.Probe());
            if(form.status.Text!=Lang.T("graphicsProbeComplete"))
                throw new Exception("Graphics status continued to show a check in progress after success.");
            var unsupported=JsonNode.Parse(fixture.GetRawText())!.AsObject();
            unsupported["probe"]!["devices"]=new JsonArray();unsupported["probe"]!["failure"]="unsupported";
            form.testUiBackend=(action,data)=>Task.FromResult(action=="snapshot"?JsonSerializer.SerializeToElement(unsupported):JsonSerializer.SerializeToElement(new {}));
            AwaitUi(form.Probe());
            if(form.status.Text!=Lang.T("graphicsProbeUnconfirmed"))
                throw new Exception("The completed graphics check did not explain unsupported hardware.");
        });

        if(failures.Count>0)throw new Exception(string.Join(Environment.NewLine,failures));
    }
}
