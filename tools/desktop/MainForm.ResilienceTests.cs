using System.Text.Json;

namespace S7Desktop;

internal sealed partial class MainForm
{
    private static void AwaitUi(Task task)
    {
        var watch=System.Diagnostics.Stopwatch.StartNew();
        while(!task.IsCompleted&&watch.Elapsed<TimeSpan.FromSeconds(5)){Application.DoEvents();Thread.Sleep(1);}
        if(!task.IsCompleted)throw new Exception("UI fixture exceeded its bounded completion time");
        task.GetAwaiter().GetResult();
    }
    private void TestLauncherResilience(JsonElement original)
    {
        LoadSnapshot(original,acceptGraphics:true);
        var fourK=System.Text.Json.Nodes.JsonNode.Parse(original.GetRawText())!.AsObject();
        var screen=fourK["displays"]![0]!;
        screen["width"]=3840;screen["height"]=2160;
        screen["resolutions"]=System.Text.Json.Nodes.JsonNode.Parse("[[1280,720],[1920,1080],[3840,2160]]");
        var selected=fourK["choice"]!["display"]!;
        selected["mode"]="windowed";selected["width"]=1280;selected["height"]=720;
        LoadSnapshot(JsonSerializer.SerializeToElement(fourK),acceptGraphics:true);
        if((resolution.SelectedItem as Item)?.Key!="1280x720")throw new Exception("Saved window size was lost");
        window.SelectedIndex=1;
        if((resolution.SelectedItem as Item)?.Key!="3840x2160")throw new Exception("Borderless did not take the desktop size");
        window.SelectedIndex=0;
        if((resolution.SelectedItem as Item)?.Key!="1280x720")throw new Exception("Windowed inherited the borderless size");
        LoadSnapshot(original,acceptGraphics:true);
        string saved=CaptureGraphicsDraft();qualities["TextureQuality"].SelectedIndex=2;
        if(!GraphicsDirty||!graphicsDiscard.Enabled)throw new Exception("Graphics draft is not marked unsaved");
        string draft=CaptureGraphicsDraft();LoadSnapshot(original);
        if(CaptureGraphicsDraft()!=draft||!GraphicsDirty)throw new Exception("Hardware snapshot overwrites an unsaved graphics draft");
        bool allowed=false;AwaitUi(ResolveGraphicsDraft(DialogResult.Cancel).ContinueWith(t=>allowed=t.Result));
        if(allowed||CaptureGraphicsDraft()!=draft)throw new Exception("Cancel discards the graphics draft");
        player.Text="Draft player";AwaitUi(ResolveGraphicsDraft(DialogResult.No));
        if(GraphicsDirty||CaptureGraphicsDraft()!=saved)throw new Exception("Discard does not restore saved graphics values");
        if(player.Text!="Draft player")throw new Exception("Discarding graphics overwrites unrelated name edits");
        qualities["TextureQuality"].SelectedIndex=2;int saves=0;
        AwaitUi(ResolveGraphicsDraft(DialogResult.Yes,()=>{saves++;AcceptGraphicsDraft();return Task.CompletedTask;}));
        if(saves!=1||GraphicsDirty)throw new Exception("Save decision does not commit the graphics draft");
        LoadSnapshot(original,acceptGraphics:true);

        string previous=Lang.Current;changingLanguage=true;language.SelectedIndex=previous=="de"?1:0;changingLanguage=false;
        ChangeLanguage((value,_)=>{Lang.Set(value,false);throw new IOException("Synthetic language persistence failure");});
        if(Lang.Current!=previous||language.SelectedIndex!=(previous=="de"?0:1))throw new Exception("Failed language persistence changes the selection");
        cancelRequested=false;RequestCancellation(()=>throw new IOException("Synthetic cancellation request failure"));
        if(cancelRequested||status.Text!=Lang.T("cancel_request_failed"))throw new Exception("Failed cancellation is shown as requested");
        lastError="";details.Clear();status.Text=Lang.T("ready");

        directoryAvailable=directoryConnected=internetAvailable=crossplayAvailable=true;tabs.SelectedTab=homePage;
        using var listed=JsonDocument.Parse("""{"connected":true,"games":[{"id":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa","title":"UI fixture game","compatible":true,"crossplay":true,"state":"open","free_slots":3,"players":1,"capacity":4,"version":"UI fixture"}]}""");
        ShowDirectory(listed.RootElement,"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");Application.DoEvents();
        var completion=new TaskCompletionSource<JsonElement>();
        Task refresh=RefreshDirectoryCore(true,_=>completion.Task);
        if(busy||!tabs.Enabled||directoryRows.Count!=1||!directoryRefreshing)
            throw new Exception("Background refresh locks navigation, clears rows or permits stale joining");
        using var obsolete=JsonDocument.Parse(listed.RootElement.GetRawText().Replace("UI fixture game","Obsolete result"));
        SetBusy(true);SetBusy(false);completion.SetResult(obsolete.RootElement.Clone());AwaitUi(refresh);
        if(directoryRefreshing||directoryRows.Count!=1||directoryRows[0].GetProperty("title").GetString()!="UI fixture game")
            throw new Exception("Obsolete refresh overwrites current rows without fresh data");
        var failed=RefreshDirectoryCore(true,_=>Task.FromException<JsonElement>(new IOException("Synthetic list failure")));AwaitUi(failed);
        if(!directoryLoadFailed||directoryRows.Count!=1)throw new Exception("Failed refresh loses stale rows");
        AwaitUi(RefreshDirectoryCore(true,_=>Task.FromResult(listed.RootElement.Clone())));
        if(directoryLoadFailed||directoryRefreshing)throw new Exception("Successful refresh does not clear the stale state");
        string firstId="aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",secondId="bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
        string firstRow=listed.RootElement.GetProperty("games")[0].GetRawText();
        using var twoGames=JsonDocument.Parse("{\"connected\":true,\"games\":["+firstRow+","+firstRow.Replace(firstId,secondId)+"]}");
        ShowDirectory(twoGames.RootElement,firstId);Application.DoEvents();
        var refreshed=new TaskCompletionSource<JsonElement>();
        Task pendingRefresh=RefreshDirectoryCore(true,_=>refreshed.Task);
        directoryGames.Items[0].Selected=false;directoryGames.Items[1].Selected=true;
        Application.DoEvents();
        refreshed.SetResult(twoGames.RootElement.Clone());AwaitUi(pendingRefresh);
        if(SelectedDirectoryGame()?.GetProperty("id").GetString()!=secondId)
            throw new Exception("Directory refresh overwrote a selection made while waiting");
        ShowDirectory(listed.RootElement,"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
        LoadSnapshot(original,acceptGraphics:true);tabs.SelectedTab=homePage;
        maintenanceCount=2;UpdateMaintenanceNotice();
        if(!maintenanceNotice.Visible||!maintenanceNotice.Text.Contains('2'))throw new Exception("Pending maintenance has no reachable launcher notice");
        maintenanceCount=0;UpdateMaintenanceNotice();
        TestFreshReviewWorkflows(original);
    }
    private void AssertPrimaryActionVisible(TabPage page)
    {
        if(page==homePage)
        {
            // The start buttons live in the header: they must be visible and fully inside it, never behind a scroll.
            foreach(var button in singlePlayerOnly?new[]{startButton}:new[]{startButton,lanStartButton})
            {
                if(!button.Visible)throw new Exception("Primary action hidden on "+page.Text);
                Rectangle headerBounds=headerBar.RectangleToClient(button.RectangleToScreen(button.ClientRectangle));
                if(!headerBar.ClientRectangle.Contains(headerBounds))throw new Exception("Primary action does not fit the header on "+page.Text);
            }
            return;
        }
        Control[] actions=page==graphicsPage?[graphicsSave]:[];
        foreach(var action in actions)
        {
            if(!action.Visible)throw new Exception("Primary action hidden on "+page.Text);
            Rectangle bounds=page.RectangleToClient(action.RectangleToScreen(action.ClientRectangle));
            if(!page.ClientRectangle.Contains(bounds))throw new Exception("Primary action requires scrolling on "+page.Text);
            var hit=page.GetChildAtPoint(new Point(bounds.Left+bounds.Width/2,bounds.Top+bounds.Height/2),GetChildAtPointSkip.Invisible);
            if(hit==null||(hit!=action&&!hit.Contains(action)))throw new Exception("Primary action is covered by another panel on "+page.Text);
        }
    }
    private static void TestPrimaryActionScaling(JsonElement fixture,string folder,string locale)
    {
        // Deterministic 125/150% geometry and text scaling. This supplements the
        // current monitor render; it does not claim a physical multi-monitor test.
        foreach(float scale in new[]{1.25f,1.5f})
        {
            using var form=new MainForm(test:true) {StartPosition=FormStartPosition.Manual,Location=new Point(-30000,-30000),ShowInTaskbar=false};
            var fonts=Descendants(form).Prepend(form).Select(control=>(Control:control,Font:control.Font)).ToArray();
            form.Scale(new SizeF(scale,scale));
            var ownedFonts=new List<Font>();
            try
            {
                foreach(var item in fonts){var font=new Font(item.Font.FontFamily,item.Font.Size*scale,item.Font.Style);ownedFonts.Add(font);item.Control.Font=font;}
                form.LoadSnapshot(fixture,acceptGraphics:true);form.ShowMain();form.automaticMenuHeight=false;
                form.Size=form.MinimumSize;form.Show();Application.DoEvents();
                foreach(var page in new[]{form.homePage,form.graphicsPage})
                {
                    if(page==form.graphicsPage)form.ShowSettings(page);else form.tabs.SelectedTab=page;
                    Application.DoEvents();form.AssertPrimaryActionVisible(page);
                    if(page==form.homePage||page==form.graphicsPage)
                    {
                        using var render=new Bitmap(form.Width,form.Height);form.DrawToBitmap(render,new Rectangle(0,0,form.Width,form.Height));
                        render.Save(Path.Combine(folder,locale+"-scaled-"+(int)(scale*100)+"-"+form.tabs.SelectedIndex+".png"));
                    }
                }
                form.ShowSettingsRecovery(JsonSerializer.SerializeToElement(new {pending=true,recoverable=true,can_detach=true,conflicts=new[]{"quality","choice"},token=new string('a',64)}));
                Application.DoEvents();
                foreach(var action in new[]{form.recoveryRestore,form.recoveryDetach,form.recoveryDiagnostics,form.recoveryRetry})
                {
                    Rectangle bounds=form.settingsRecovery.RectangleToClient(action.RectangleToScreen(action.ClientRectangle));
                    if(!action.Visible||!form.settingsRecovery.ClientRectangle.Contains(bounds))throw new Exception("Recovery action is hidden or requires scrolling at scale "+scale);
                    var hit=form.settingsRecovery.GetChildAtPoint(new Point(bounds.Left+bounds.Width/2,bounds.Top+bounds.Height/2),GetChildAtPointSkip.Invisible);
                    if(hit==null||(hit!=action&&!hit.Contains(action)))throw new Exception("Recovery action is covered at scale "+scale);
                }
                using(var render=new Bitmap(form.Width,form.Height))
                {form.DrawToBitmap(render,new Rectangle(0,0,form.Width,form.Height));render.Save(Path.Combine(folder,locale+"-recovery-scaled-"+(int)(scale*100)+".png"));}
                form.recoveryVisible=false;form.settingsRecovery.Visible=false;form.ShowMain();
                form.DiscardGraphicsDraft();form.Close();
            }
            finally{foreach(var font in ownedFonts)font.Dispose();}
        }
    }
}
