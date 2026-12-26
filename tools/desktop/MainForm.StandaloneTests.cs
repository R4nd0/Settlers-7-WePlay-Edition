using System.Text.Json;
using System.Text.Json.Nodes;

namespace S7Desktop;

internal sealed partial class MainForm
{
    private void TestStandaloneEdition(JsonElement history,string folder,string language)
    {
        var gold=JsonNode.Parse(history.GetRawText())!.AsObject();
        gold["single_player_only"]=true;gold["edition"]="gold";
        using var value=JsonDocument.Parse(gold.ToJsonString());
        LoadSnapshot(value.RootElement,acceptGraphics:true);SetBusy(false);ShowMain();Application.DoEvents();
        if(tabs.TabPages.Count!=3||settingsTabs.TabPages.Count!=5||!settingsTabs.TabPages.Contains(graphicsPage)||!openGraphics.Visible)
            throw new Exception("Gold must show three tabs with Graphics among the settings sections");
        ShowSettings(networkPage);Application.DoEvents();
        if(playerField.Visible||lanOnly.Any(control=>control.Visible)||networkAdvanced.Visible)
            throw new Exception("Gold exposes LAN-only network settings or a player name it cannot use yet");
        tabs.SelectedTab=homePage;Application.DoEvents();
        if(renderer.Items.Count!=4||RendererMode!="dxvk")throw new Exception("Gold renderer options are unavailable");
        if(graphicsMaximum.Visible||maximumFx.Visible)throw new Exception("Gold exposes unqualified Maximum combination");
        if(!startButton.Visible||!startButton.Enabled||startButton.Text!=Lang.T("playButton")||lanStartButton.Visible)
            throw new Exception("Gold must expose its one start button and no LAN start");
        using(var image=new Bitmap(Width,Height))
        {DrawToBitmap(image,new Rectangle(0,0,Width,Height));image.Save(Path.Combine(folder,language+"-gold-main.png"));}
        gold["maximum_fx_supported"]=true;gold["midsummer_tone_supported"]=true;gold["visual_detail_supported"]=true;
        using(var fullhd=JsonDocument.Parse(gold.ToJsonString()))LoadSnapshot(fullhd.RootElement,acceptGraphics:true);
        ShowSettings(graphicsPage);Application.DoEvents();DisplayEnabled();
        if(graphicsMaximum.Visible||maximumFx.Visible||!detailLevel.Enabled||antialiasing.Items.Count!=3)
            throw new Exception("Gold must expose working effects and omit defective Maximum");
        graphicsEffectDetails.Checked=true;Application.DoEvents();
        using(var image=new Bitmap(Width,Height))
        {DrawToBitmap(image,new Rectangle(0,0,Width,Height));image.Save(Path.Combine(folder,language+"-gold-graphics.png"));}
        keepDisplay.Checked=true;Application.DoEvents();
        if(graphicsMaximum.Visible||maximumFx.Visible)throw new Exception("Gold exposes Maximum for unknown output size");
        keepDisplay.Checked=false;Application.DoEvents();
        ApplyLanguage();
        if(renderer.Items.Count!=4||RendererMode!="dxvk")throw new Exception("Language refresh altered the Gold renderers");
        LoadSnapshot(history,acceptGraphics:true);SetBusy(false);tabs.SelectedTab=homePage;Application.DoEvents();
        if(tabs.TabPages.Count!=3||!playerField.Visible||!startButton.Visible||!lanStartButton.Visible||!openGraphics.Visible)
            throw new Exception("History start page did not recover after Gold snapshot");
        ShowSettings(networkPage);Application.DoEvents();
        if(!networkAdvanced.Visible)throw new Exception("History network settings did not recover after Gold snapshot");
        tabs.SelectedTab=homePage;Application.DoEvents();
    }
}
