using System.Text.Json;
using System.Text.Json.Nodes;

namespace S7Desktop;

internal sealed partial class MainForm
{
    private static JsonElement RemasterState(int ready,bool needed=true,params string[] failed)
    {
        string[] names=["farground","foliage","cloth","roads","effects","materials","classes","units","water","motion"];
        return JsonSerializer.SerializeToElement(new {parts=10,ready,bytes=ready*1486764L,missing=names.Skip(ready).Except(failed),failed,needed});
    }
    /// <summary>The start with missing data: every answer, cancel and resume, failures, and a picture of every state.</summary>
    private void TestRemasterDataUi(string folder,string language)
    {
        var previous=snapshot.Clone();
        var fixture=JsonNode.Parse(previous.GetRawText())!.AsObject();
        fixture["renderer_modes"]=new JsonArray("dxvk","on12");fixture["renderer_policy"]="on12";fixture["on12_remaster_supported"]=true;
        fixture["choice"]!["on12"]=new JsonObject {["frame_generation"]="auto",["upscale"]="quality",["remaster"]="full"};
        void Picture(Control shown,string name)
        {
            Application.DoEvents();
            using var image=new Bitmap(shown.Width,shown.Height);shown.DrawToBitmap(image,new Rectangle(0,0,shown.Width,shown.Height));
            image.Save(Path.Combine(folder,language+"-remaster-"+name+".png"));
        }
        bool single=singlePlayerOnly;var consent=testInternetConsent;
        try
        {
            LoadSnapshot(JsonSerializer.SerializeToElement(fixture),acceptGraphics:true);
            setup.Visible=false;tabs.Visible=true;singlePlayerOnly=true;testInternetConsent=_=>true;
            // The settings: state and buttons.
            ShowSettings(graphicsPage);
            foreach(var (state,name) in new[] {(RemasterState(0),"settings-none"),(RemasterState(4),"settings-part"),(RemasterState(10,false),"settings-complete"),(RemasterState(8,false,"water","units"),"settings-failed")})
            {
                ShowRemasterData(state);DisplayEnabled();
                int ready=state.GetProperty("ready").GetInt32();
                if(!remasterDataPanel!.Visible||remasterDataMake!.Enabled!=ready<10||remasterDataDelete!.Enabled!=ready>0)throw new Exception("Remaster data buttons: "+name);
                Application.DoEvents();((Panel)graphicsPage.Controls[0]).ScrollControlIntoView(remasterDataPanel);Picture(this,name);
            }
            // The questions.
            foreach(var (state,kind,name,count) in new[] {(RemasterState(0),"first","question-first",3),(RemasterState(4),"first","question-resume",4),
                (RemasterState(4),"stopped","question-stopped",4),(RemasterState(8,true,"water","units"),"failed","question-failed",4)})
            {
                ShowRemasterData(state);
                var (dialog,_)=BuildRemasterQuestion(kind);
                using(dialog)
                {
                    dialog.StartPosition=FormStartPosition.Manual;dialog.Location=new Point(-4000,0);dialog.Show();
                    if(Descendants(dialog).OfType<Button>().Count()!=count)throw new Exception("Remaster question: "+name);
                    Picture(dialog,name);
                }
            }
            // The progress line, with a bar that moves inside a part.
            SetBusy(true);cancelDelay.Stop();makingRemasterData=true;UpdateRemasterFooter();
            Receive(JsonSerializer.SerializeToElement(new {kind="operation_state",phase="cancellable"}));
            foreach(var (share,part,done,left,name) in new (int,string,int,int?,string)[] {(0,"",0,null,"progress-start"),(312,"effects",3,38,"progress-part"),(640,"water",8,150,"progress-long")})
            {
                Receive(JsonSerializer.SerializeToElement(new {kind="progress",phase="on12_data",current=share,total=1000,part,done,parts=10,elapsed=share/10,left}));
                if(progress.Value!=share/10||!cancelButton.Visible||!cancelButton.Enabled)throw new Exception("Remaster progress: "+name);
                if(part!=""&&(!status.Text.Contains(Lang.T("remasterPart_"+part))||!status.Text.Contains((done+1)+"")))throw new Exception("Remaster progress text: "+status.Text);
                ShowSettings(graphicsPage);Application.DoEvents();
                if(status.PreferredWidth>status.Width)throw new Exception("The progress does not fit: "+status.Text);
                Picture(this,name);
            }
            makingRemasterData=false;UpdateRemasterFooter();SetBusy(false);
            // The start: what the player answers, what the backend is asked.
            void Start(string wanted,string[] answers,Func<int,Task<JsonElement>> build,bool needed=true)
            {
                var actions=new List<string>();var questions=new List<string>();int asked=0,builds=0;
                testRemasterQuestion=kind=>{questions.Add(kind);return answers[asked++];};
                testUiBackend=(action,data)=>
                {
                    var value=JsonSerializer.SerializeToElement(data);
                    actions.Add(action+(value.TryGetProperty("without_remaster",out _)?"-without":value.TryGetProperty("again",out var again)&&again.GetBoolean()?"-again":""));
                    if(action=="remaster-status")return Task.FromResult(RemasterState(builds==0?0:4,needed));
                    if(action=="remaster-build")return build(builds++);
                    if(action=="play")return Task.FromResult(JsonSerializer.SerializeToElement(new {exit_code=0}));
                    return Task.FromResult(JsonSerializer.SerializeToElement(fixture));
                };
                singlePlayerOnly=true;
                try{AwaitUi(Guard(()=>Play()));}
                finally{testUiBackend=null;testRemasterQuestion=null;}
                string got=string.Join(" ",actions)+" | "+string.Join(" ",questions);
                if(got!=wanted)throw new Exception("Remaster start: "+got+" instead of "+wanted);
                if(busy||cancelRequested)throw new Exception("The start left the launcher busy");
            }
            Task<JsonElement> Stopped(){RequestCancellation(()=>{});return Task.FromException<JsonElement>(new BackendError("cancelled",""));}
            var complete=Task.FromResult(RemasterState(10,false));
            Start("remaster-status play snapshot | ",[],_=>complete,needed:false);
            Start("remaster-status remaster-build play snapshot | first",["make"],_=>complete);
            Start("remaster-status play-without snapshot | first",["without"],_=>complete);
            Start("remaster-status | first",[""],_=>complete);
            Start("remaster-status remaster-build remaster-status remaster-build play snapshot | first stopped",["make","make"],n=>n==0?Stopped():complete);
            Start("remaster-status remaster-build remaster-status play snapshot | first stopped",["make","partly"],_=>Stopped());
            Start("remaster-status remaster-build remaster-status play-without snapshot | first stopped",["make","without"],_=>Stopped());
            Start("remaster-status remaster-build remaster-status | first stopped",["make",""],_=>Stopped());
            Start("remaster-status remaster-build remaster-build-again play snapshot | first failed",["make","make"],n=>n==0?Task.FromResult(RemasterState(9,true,"water")):complete);
            Start("remaster-status remaster-build play snapshot | first failed",["make","partly"],_=>Task.FromException<JsonElement>(new BackendError("disk_low","")));
            // Another mode never asks.
            on12Remaster.SelectedIndex=0;fixture["choice"]!["on12"]!["remaster"]="off";LoadSnapshot(JsonSerializer.SerializeToElement(fixture),acceptGraphics:true);
            Start("play snapshot | ",[],_=>complete);
        }
        finally{testUiBackend=null;singlePlayerOnly=single;testInternetConsent=consent;ShowRemasterData(null);LoadSnapshot(previous,acceptGraphics:true);}
    }
}
