using System.Text.Json;

namespace S7Desktop;

// On12 (experimental): D3D9On12 + FSR reconstruction + AMD frame generation.
// The backend lists "on12" only with a qualified payload and falls back to
// DXVK at start when the compatibility probe fails (docs/ON12-PRODUCT-INTEGRATION.md).
internal sealed partial class MainForm
{
    private readonly ComboBox on12FrameGeneration=Combo();
    private readonly ComboBox on12Upscale=Combo();
    private readonly ComboBox on12Upscaler=Combo();
    private readonly ComboBox on12Remaster=Combo();
    private readonly CheckBox on12Ultrawide=new() {AutoSize=true,Margin=new Padding(0,4,0,8)};
    private Control? on12Options,on12RemasterField,on12RemasterInfo;
    private bool on12RemasterAvailable,on12Chosen;
    private static readonly string[] On12FrameGenerationModes=["off","on","auto"];
    private static readonly string[] On12UpscaleModes=["native","quality","performance"];
    private static readonly string[] On12Upscalers=["auto","fsr41","fsr31","fsr23"];
    private static readonly string[] On12RemasterLevels=["off","subtle","full"];

    private void BuildOn12Fields(TableLayoutPanel parent)
    {
        var options=Quiet(new TableLayoutPanel {AutoSize=true,Dock=DockStyle.Top,ColumnCount=1,Visible=false});
        options.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));
        var fields=Quiet(new TableLayoutPanel {AutoSize=true,Dock=DockStyle.Top,ColumnCount=2});
        fields.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,50));fields.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,50));
        fields.Controls.Add(Field("on12FrameGeneration",on12FrameGeneration),0,0);
        fields.Controls.Add(Field("on12Upscale",on12Upscale),1,0);
        fields.Controls.Add(Field("on12Upscaler",on12Upscaler),0,1);
        on12RemasterField=Field("on12Remaster",on12Remaster);fields.Controls.Add(on12RemasterField,1,1);
        Bind(on12Ultrawide,"on12Ultrawide");on12RemasterInfo=Label("on12RemasterInfo");
        options.Controls.Add(fields,0,0);options.Controls.Add(on12Ultrawide,0,1);
        options.Controls.Add(on12RemasterInfo,0,2);options.Controls.Add(BuildRemasterData(),0,3);options.Controls.Add(Label("rendererOn12Info"),0,4);
        on12Remaster.SelectedIndexChanged+=(_,_)=>UpdateOn12();
        Add(parent,options);on12Options=options;
        ApplyOn12Language();
        on12FrameGeneration.SelectedIndex=2;on12Upscale.SelectedIndex=1;on12Upscaler.SelectedIndex=0;on12Remaster.SelectedIndex=0;
    }

    private void ApplyOn12Language()
    {
        int frameGeneration=on12FrameGeneration.SelectedIndex,upscale=on12Upscale.SelectedIndex,upscaler=on12Upscaler.SelectedIndex,remaster=on12Remaster.SelectedIndex;
        on12FrameGeneration.Items.Clear();
        on12FrameGeneration.Items.AddRange([Lang.T("on12FgOff"),Lang.T("on12FgOn"),Lang.T("on12FgAuto")]);
        on12Upscale.Items.Clear();
        on12Upscale.Items.AddRange([Lang.T("on12UpscaleNative"),Lang.T("on12UpscaleQuality"),Lang.T("on12UpscalePerformance")]);
        on12Upscaler.Items.Clear();
        on12Upscaler.Items.AddRange([Lang.T("on12UpscalerAuto"),"FSR 4.1","FSR 3.1","FSR 2.3"]);
        on12Upscaler.SelectedIndex=upscaler>=0?upscaler:0;
        on12Remaster.Items.Clear();
        on12Remaster.Items.AddRange([Lang.T("on12RemasterOff"),Lang.T("on12RemasterSubtle"),Lang.T("on12RemasterFull")]);
        on12Remaster.SelectedIndex=remaster>=0?remaster:0;
        on12FrameGeneration.SelectedIndex=frameGeneration>=0?frameGeneration:2;
        on12Upscale.SelectedIndex=upscale>=0?upscale:1;
    }

    private void LoadOn12(JsonElement value,bool replaceFields)
    {
        on12RemasterAvailable=value.TryGetProperty("on12_remaster_supported",out var remaster)&&remaster.ValueKind==JsonValueKind.True;
        remasterDataAsked=false;
        if(!replaceFields)return;
        // The Remaster belongs to this mode: a choice without a level, new or saved before there was one, means all of it.
        on12FrameGeneration.SelectedIndex=2;on12Upscale.SelectedIndex=1;on12Upscaler.SelectedIndex=0;
        on12Remaster.SelectedIndex=on12RemasterAvailable?2:0;on12Ultrawide.Checked=false;
        on12Chosen=value.GetProperty("choice").TryGetProperty("on12",out var saved)&&saved.ValueKind==JsonValueKind.Object;
        if(!on12Chosen)return;
        if(saved.TryGetProperty("frame_generation",out var mode)&&Array.IndexOf(On12FrameGenerationModes,mode.GetString()) is int fg and >=0)
            on12FrameGeneration.SelectedIndex=fg;
        if(saved.TryGetProperty("upscale",out var scale)&&Array.IndexOf(On12UpscaleModes,scale.GetString()) is int up and >=0)
            on12Upscale.SelectedIndex=up;
        if(saved.TryGetProperty("upscaler",out var version)&&Array.IndexOf(On12Upscalers,version.GetString()) is int chosen and >=0)
            on12Upscaler.SelectedIndex=chosen;
        if(saved.TryGetProperty("remaster",out var level)&&on12RemasterAvailable&&Array.IndexOf(On12RemasterLevels,level.GetString()) is int look and >=0)
            on12Remaster.SelectedIndex=look;
        on12Ultrawide.Checked=saved.TryGetProperty("ultrawide",out var fill)&&fill.ValueKind==JsonValueKind.True;
    }

    private Dictionary<string,object> On12Values()=>new() {
        ["frame_generation"]=On12FrameGenerationModes[Math.Clamp(on12FrameGeneration.SelectedIndex,0,2)],
        ["upscale"]=On12UpscaleModes[Math.Clamp(on12Upscale.SelectedIndex,0,2)],
        ["upscaler"]=On12Upscalers[Math.Clamp(on12Upscaler.SelectedIndex,0,3)],
        ["remaster"]=on12RemasterAvailable?On12RemasterLevels[Math.Clamp(on12Remaster.SelectedIndex,0,2)]:"full",["ultrawide"]=on12Ultrawide.Checked};

    // The first time a player picks this mode, the game settings under it are raised to what the Remaster is made for.
    // Only upward, and only then: later the player's own values stay. Low screens render at full size, where
    // two thirds of it are visibly soft and the extra work is small.
    private void OfferOn12Settings()
    {
        if(on12Chosen||RendererMode!="on12"||!on12RemasterAvailable)return;
        on12Chosen=true;
        foreach(var quality in qualities.Values)quality.SelectedIndex=2;
        if(visualDetailAvailable&&detailLevel.Value==0)detailLevel.Value=1;
        if(resolution.SelectedItem is Item {Key:var size}&&size.Split('x') is [_,var lines]&&int.TryParse(lines,out int height)&&height<=1200)
            on12Upscale.SelectedIndex=0;
    }

    private void UpdateOn12()
    {
        bool active=RendererMode=="on12";
        if(on12Options!=null)on12Options.Visible=active;
        UpdateRemasterData(active);
        on12FrameGeneration.Enabled=on12Upscale.Enabled=on12Upscaler.Enabled=on12Remaster.Enabled=on12Ultrawide.Enabled=active&&Editable;
        // An older payload has neither; the Remaster includes the filled sides, so the box is only asked without it.
        if(on12RemasterField!=null)on12RemasterField.Visible=on12RemasterAvailable;
        if(on12RemasterInfo!=null)on12RemasterInfo.Visible=on12RemasterAvailable;
        on12Ultrawide.Visible=on12RemasterAvailable&&on12Remaster.SelectedIndex<=0;
        // On12 needs an explicit output size for FSR; the backend refuses "keep display".
        if(active&&keepDisplay.Checked&&!loading)keepDisplay.Checked=false;
    }
}
