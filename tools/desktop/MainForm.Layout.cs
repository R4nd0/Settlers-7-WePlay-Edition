namespace S7Desktop;

internal sealed partial class MainForm
{
    private bool updateCheckIncomplete;
    private ExpandLink graphicsQualityDetails=null!,graphicsEffectDetails=null!;
    private int maintenanceCount;
    private readonly LinkLabel maintenanceNotice=new() {AutoSize=true,MaximumSize=new Size(840,0),Visible=false,Margin=new Padding(0,2,0,4)};
    private Button maintenanceCleanup=null!;
    private Button graphicsRecommended=null!,graphicsMaximum=null!;
    private Control graphicsGpuField=null!;
    private Control detailLevelField=null!;
    private Label detailLevelValue=null!;
    private Label graphicsDisplayUnavailable=null!;
    private readonly Dictionary<CheckBox,Label> additionalGraphics = [];
    private string? graphicsProbeFailure;
    private readonly Label graphicsPresetNotice=new() {AutoSize=true,MaximumSize=new Size(840,0),ForeColor=SystemColors.GrayText};
    private void UpdateGraphicsPresets()
    {
        if(graphicsRecommended==null)return;
        graphicsRecommended.Enabled=Editable;
        graphicsMaximum.Enabled=Editable&&MaximumGraphicsAvailable;
        graphicsMaximum.Visible=MaximumGraphicsAvailable;
        graphicsPresetNotice.Visible=RendererMode=="dxvk"&&(graphicsProbeFailure!=null||!midsummerToneAvailable);
        graphicsPresetNotice.Text=Lang.T(graphicsProbeFailure switch {
            "unsupported"=>"graphicsProbeUnconfirmed",
            "probe_failed"=>"graphicsProbeFailed",
            _=>"graphicsMaximumUnavailable"});
    }
    private void UpdateMaintenanceNotice()
    {
        maintenanceNotice.Visible=maintenanceCount>0;
        maintenanceNotice.Text=maintenanceCount>0?string.Format(Lang.T("maintenancePending"),maintenanceCount):"";
        maintenanceNotice.AccessibleName=Lang.T("openMaintenance");
    }
    private static void DockActions(Control host,Control actions)
    {
        actions.Dock=DockStyle.Bottom;actions.Padding=new Padding(14,2,14,2);
        // Dock bottom before the fill sibling consumes the remaining space.
        host.Controls.Add(actions);
    }
    private TableLayoutPanel GraphicsSection(TableLayoutPanel parent,string title)
    {
        var group=Quiet(new GroupBox {AutoSize=true,Dock=DockStyle.Top,Padding=new Padding(8,4,8,6),Margin=new Padding(0,4,0,10)});
        Bind(group,title);Add(parent,group);return Stack(group);
    }
    private TableLayoutPanel GraphicsDetails(TableLayoutPanel parent,string title,out ExpandLink disclosure)
    {
        disclosure=new ExpandLink {Margin=new Padding(0,6,0,6)};Bind(disclosure,title);Add(parent,disclosure);
        var body=Quiet(new TableLayoutPanel {AutoSize=true,Dock=DockStyle.Top,ColumnCount=1,Visible=false});
        body.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));Add(parent,body);
        var toggle=disclosure;toggle.CheckedChanged+=(_,_)=>{body.Visible=toggle.Checked;FitMenuHeight();};
        return body;
    }
    private void BuildGraphicsPage()
    {
        var scroll=Quiet(new Panel {Dock=DockStyle.Fill,AutoScroll=true});graphicsPage.Controls.Add(scroll);var root=Stack(scroll);
        root.Padding=new Padding(14,6,14,2);
        var display=GraphicsSection(root,"graphicsDisplayGroup");
        Add(display,Field("activeRenderer",renderer));Add(display,Label("rendererAdvice"));
        BuildOn12Fields(display);
        graphicsGpuField=Field("gpu",gpu);Add(display,graphicsGpuField);
        renderer.SelectedIndexChanged+=(_,_)=>{if(!loading){OfferOn12Settings();DisplayEnabled();}};
        Bind(keepDisplay,"keepDisplay");Add(display,keepDisplay);
        var outputs=Quiet(new TableLayoutPanel {AutoSize=true,Dock=DockStyle.Top,ColumnCount=2});
        outputs.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,50));outputs.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,50));
        outputs.Controls.Add(Field("display",monitor),0,0);outputs.Controls.Add(Field("window",window),1,0);
        outputs.Controls.Add(Field("resolution",resolution),0,1);Add(display,outputs);
        graphicsDisplayUnavailable=Label("graphicsDisplayUnavailable");Add(display,graphicsDisplayUnavailable);
        var displayInfo=GraphicsDetails(display,"graphicsDisplayInfo",out _);
        Add(displayInfo,Label("rendererInfo"));Add(displayInfo,Label("graphicsModeInfo"));Add(displayInfo,Label("borderlessInfo"));

        var quality=GraphicsSection(root,"graphicsQualityGroup");
        graphicsRecommended=Button("qualityRecommended",()=>{ApplyRecommendedGraphics();return Task.CompletedTask;},exclusive:false);
        graphicsMaximum=Button("qualityMaximum",()=>{ApplyMaximumGraphics();return Task.CompletedTask;},exclusive:false);
        Add(quality,Buttons(Button("qualityClear",()=>{ApplyQualityPreset(false);return Task.CompletedTask;},exclusive:false),
            Button("qualityDetail",()=>{ApplyQualityPreset(true);return Task.CompletedTask;},exclusive:false),
            graphicsRecommended,graphicsMaximum));
        Add(quality,graphicsPresetNotice);
        Add(quality,Label("qualityRecommendedInfo"));
        Add(quality,Field("antialiasingMode",antialiasing));
        var custom=GraphicsDetails(quality,"graphicsCustomQuality",out graphicsQualityDetails);
        Add(custom,Label("qualityPresetInfo"));
        var grid=Quiet(new TableLayoutPanel {AutoSize=true,Dock=DockStyle.Top,ColumnCount=2});
        grid.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,50));grid.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,50));
        string[] levels=["ShaderQuality","TextureQuality","ObjectQuality","DistanceCulling","ShadowQuality","WaterQuality","ClutterQuality"];
        for(int i=0;i<levels.Length;i++){var combo=Combo();qualities[levels[i]]=combo;grid.Controls.Add(Field(levels[i],combo),i%2,i/2);}
        Add(custom,grid);
        var effectsRow=Quiet(new FlowLayoutPanel {AutoSize=true,Dock=DockStyle.Top,WrapContents=true});
        foreach(string key in new[]{"Shadows","SSAO","DepthOfField","SunShafts","Parallax"})
        {var box=new CheckBox {AutoSize=true,Margin=new Padding(0,8,18,8)};Bind(box,key);effects[key]=box;effectsRow.Controls.Add(box);}
        Add(custom,effectsRow);

        BuildNativeGraphics(root);
        var extras=GraphicsSection(root,"graphicsEffectsGroup");
        var advanced=GraphicsDetails(extras,"graphicsShowEffects",out graphicsEffectDetails);
        ScrollInsteadOfChange(detailLevel);
        detailLevelField=Field("extendedDetail",detailLevel);Add(advanced,detailLevelField);
        detailLevelValue=new Label {AutoSize=true,Margin=new Padding(0,0,0,6)};Add(advanced,detailLevelValue);
        Bind(linkShadowRange,"linkShadowRange");Add(advanced,linkShadowRange);
        detailLevel.ValueChanged+=(_,_)=>{if(!loading)DisplayEnabled();};
        linkShadowRange.CheckedChanged+=(_,_)=>{if(!loading)DisplayEnabled();};
        foreach(var item in new[]{(anisotropicFiltering,"anisotropicFiltering","anisotropicInfo"),
            (detailedShadows,"detailedShadows","detailedShadowsInfo"),
            (extendedShadowRange,"extendedShadowRange","extendedShadowRangeInfo"),(ultraShadows,"ultraShadows","ultraShadowsInfo"),
            (midsummerTone,"midsummerTone","midsummerToneInfo"),
            (contactShadows,"contactShadows","contactShadowsInfo"),(maximumFx,"maximumFx","maximumFxInfo")})
        {
            Bind(item.Item1,item.Item2);Add(advanced,item.Item1);
            var description=Label(item.Item3);
            additionalGraphics.Add(item.Item1,description);Add(advanced,description);
        }
        Bind(simple,"simple");Add(advanced,simple);
        var footer=Quiet(new TableLayoutPanel {AutoSize=true,Dock=DockStyle.Bottom,ColumnCount=1,Padding=new Padding(14,2,14,2)});
        footer.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));
        graphicsDiscard=Button("graphicsDiscard",()=>{DiscardGraphicsDraft();return Task.CompletedTask;},exclusive:false);
        graphicsSave=Button("save",SaveGraphics,true);
        graphicsRestore=Button("graphicsUseSafe",RestoreGraphics);
        Add(footer,graphicsDraftNotice);Add(footer,Buttons(graphicsSave,graphicsDiscard,graphicsRestore));
        graphicsPage.Controls.Add(footer);
        monitor.SelectedIndexChanged+=(_,_)=>{if(!loading)UpdateResolutions();};
        window.SelectedIndexChanged+=(_,_)=>{if(!loading)UpdateResolutions();};
        keepDisplay.CheckedChanged+=(_,_)=>DisplayEnabled();
        resolution.SelectedIndexChanged+=(_,_)=>ResolutionSelected();
    }
}
