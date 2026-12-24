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
        fixture["choice"]!["on12"]=new JsonObject {["frame_generation"]="on",["upscale"]="performance",["upscaler"]="fsr23"};
        try
        {
            LoadSnapshot(JsonSerializer.SerializeToElement(fixture),acceptGraphics:true);
            setup.Visible=false;tabs.Visible=true;ShowSettings(graphicsPage);
            if(RendererMode!="on12")throw new Exception("The saved On12 renderer was not selected");
            if(!(renderer.SelectedItem as Item)!.Label.Contains("On12"))throw new Exception("On12 renderer label missing");
            DisplayEnabled();
            if(on12Options==null||!on12Options.Visible||!on12FrameGeneration.Enabled)throw new Exception("On12 options hidden for the On12 renderer");
            if(keepDisplay.Checked)throw new Exception("On12 keeps an implicit display size");
            if(on12FrameGeneration.SelectedIndex!=1||on12Upscale.SelectedIndex!=2||on12Upscaler.SelectedIndex!=3)throw new Exception("Saved On12 settings were not loaded");
            monitor.SelectedIndex=0;window.SelectedIndex=0;
            if(resolution.Items.Count>0)resolution.SelectedIndex=0;
            on12FrameGeneration.SelectedIndex=2;on12Upscale.SelectedIndex=1;on12Upscaler.SelectedIndex=2;
            using(var request=JsonDocument.Parse(JsonSerializer.Serialize(GraphicsRequest())))
            {
                var on12=request.RootElement.GetProperty("choice").GetProperty("on12");
                if(request.RootElement.GetProperty("renderer_policy").GetString()!="on12"
                    ||on12.GetProperty("frame_generation").GetString()!="auto"||on12.GetProperty("upscale").GetString()!="quality"
                    ||on12.GetProperty("upscaler").GetString()!="fsr31")
                    throw new Exception("On12 settings did not survive the desktop request");
            }
            Application.DoEvents();
            var scroll=(Panel)graphicsPage.Controls[0];scroll.ScrollControlIntoView(on12Options);
            using(var image=new Bitmap(Width,Height))
            {DrawToBitmap(image,new Rectangle(0,0,Width,Height));image.Save(Path.Combine(folder,language+"-on12-fixture.png"));}
            for(int i=0;i<renderer.Items.Count;i++)if(renderer.Items[i] is Item {Key:"dxvk"})renderer.SelectedIndex=i;
            DisplayEnabled();
            if(on12Options.Visible)throw new Exception("On12 options stay visible for DXVK");
        }
        finally {LoadSnapshot(previous,acceptGraphics:true);}
    }
}
