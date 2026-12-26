using System.Text.Json;
using System.Text.Json.Nodes;

namespace S7Desktop;

internal sealed partial class MainForm
{
    private void TestOn12Ui(string folder,string language)
    {
        var previous=snapshot.Clone();
        var fixture=JsonNode.Parse(previous.GetRawText())!.AsObject();
        fixture["renderer_modes"]=new JsonArray("dxvk","async","gplasync","native","on12");
        fixture["renderer_policy"]="on12";
        fixture["choice"]!["on12"]=new JsonObject {["frame_generation"]="on",["upscale"]="performance",["upscaler"]="fsr23",["remaster"]="full",["ultrawide"]=true};
        fixture["on12_remaster_supported"]=true;
        try
        {
            LoadSnapshot(JsonSerializer.SerializeToElement(fixture),acceptGraphics:true);
            setup.Visible=false;tabs.Visible=true;ShowSettings(graphicsPage);
            if(RendererMode!="on12")throw new Exception("The saved On12 renderer was not selected");
            if(!(renderer.SelectedItem as Item)!.Label.Contains("D3D12 Remaster"))throw new Exception("On12 renderer label missing");
            DisplayEnabled();
            if(on12Options==null||!on12Options.Visible||!on12FrameGeneration.Enabled)throw new Exception("On12 options hidden for the On12 renderer");
            if(keepDisplay.Checked)throw new Exception("On12 keeps an implicit display size");
            if(on12FrameGeneration.SelectedIndex!=1||on12Upscale.SelectedIndex!=2||on12Upscaler.SelectedIndex!=3)throw new Exception("Saved On12 settings were not loaded");
            if(on12Remaster.SelectedIndex!=2||!on12Ultrawide.Checked)throw new Exception("The saved Remaster level was not loaded");
            if(!on12RemasterField!.Visible||on12Ultrawide.Visible)throw new Exception("Remaster fields do not match the saved level");
            on12Remaster.SelectedIndex=0;if(!on12Ultrawide.Visible)throw new Exception("The filled sides cannot be chosen without the Remaster");
            on12Ultrawide.Checked=false;on12Remaster.SelectedIndex=1;
            monitor.SelectedIndex=0;window.SelectedIndex=0;
            if(resolution.Items.Count>0)resolution.SelectedIndex=0;
            on12FrameGeneration.SelectedIndex=2;on12Upscale.SelectedIndex=1;on12Upscaler.SelectedIndex=2;
            using(var request=JsonDocument.Parse(JsonSerializer.Serialize(GraphicsRequest())))
            {
                var on12=request.RootElement.GetProperty("choice").GetProperty("on12");
                if(request.RootElement.GetProperty("renderer_policy").GetString()!="on12"
                    ||on12.GetProperty("frame_generation").GetString()!="auto"||on12.GetProperty("upscale").GetString()!="quality"
                    ||on12.GetProperty("upscaler").GetString()!="fsr31"
                    ||on12.GetProperty("remaster").GetString()!="subtle"||on12.GetProperty("ultrawide").GetBoolean())
                    throw new Exception("On12 settings did not survive the desktop request");
            }
            Application.DoEvents();
            var scroll=(Panel)graphicsPage.Controls[0];scroll.ScrollControlIntoView(on12Options);
            using(var image=new Bitmap(Width,Height))
            {DrawToBitmap(image,new Rectangle(0,0,Width,Height));image.Save(Path.Combine(folder,language+"-on12-fixture.png"));}
            // First choice of this mode: the whole Remaster. So does a choice saved before there were levels; Off is saved as such.
            fixture["choice"]!["on12"]=new JsonObject {["frame_generation"]="auto",["upscale"]="quality"};
            LoadSnapshot(JsonSerializer.SerializeToElement(fixture),acceptGraphics:true);
            if(on12Remaster.SelectedIndex!=2)throw new Exception("A saved choice without a level left the Remaster off");
            fixture["choice"]!["on12"]!["remaster"]="off";LoadSnapshot(JsonSerializer.SerializeToElement(fixture),acceptGraphics:true);
            if(on12Remaster.SelectedIndex!=0)throw new Exception("A Remaster switched off by the player came back");
            fixture["choice"]!.AsObject().Remove("on12");
            LoadSnapshot(JsonSerializer.SerializeToElement(fixture),acceptGraphics:true);
            if(on12Remaster.SelectedIndex!=2)throw new Exception("The first choice of this mode starts without the Remaster");
            // Picking the mode for the first time raises the game settings under it; a saved choice is left alone.
            void Pick(string key){for(int i=0;i<renderer.Items.Count;i++)if(renderer.Items[i] is Item item&&item.Key==key)renderer.SelectedIndex=i;}
            fixture["renderer_policy"]="dxvk";LoadSnapshot(JsonSerializer.SerializeToElement(fixture),acceptGraphics:true);
            foreach(var quality in qualities.Values)quality.SelectedIndex=0;
            Pick("on12");
            if(qualities.Values.Any(quality=>quality.SelectedIndex!=2))throw new Exception("The Remaster starts on low game settings");
            foreach(var quality in qualities.Values)quality.SelectedIndex=0;
            Pick("dxvk");Pick("on12");
            if(qualities.Values.Any(quality=>quality.SelectedIndex!=0))throw new Exception("The player's own settings were raised again");
            fixture["renderer_policy"]="on12";
            // A payload without the Remaster: no field for it.
            fixture.Remove("on12_remaster_supported");fixture["choice"]!["on12"]=new JsonObject {["frame_generation"]="auto",["upscale"]="quality"};
            LoadSnapshot(JsonSerializer.SerializeToElement(fixture),acceptGraphics:true);DisplayEnabled();
            if(on12RemasterField.Visible||on12RemasterInfo!.Visible||on12Ultrawide.Visible||on12Remaster.SelectedIndex!=0)throw new Exception("An older payload offers the Remaster");
            for(int i=0;i<renderer.Items.Count;i++)if(renderer.Items[i] is Item {Key:"dxvk"})renderer.SelectedIndex=i;
            DisplayEnabled();
            if(on12Options.Visible)throw new Exception("On12 options stay visible for DXVK");
        }
        finally {LoadSnapshot(previous,acceptGraphics:true);}
    }
}
