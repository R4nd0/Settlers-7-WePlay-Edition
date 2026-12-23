using System.Text.Json;

namespace S7Desktop;

/// <summary>Removes the prepared game copy. Setup starts it after the player confirmed the uninstall.
/// Exit code 0: removed. 2: not removed, and unless quiet the player has read why.</summary>
internal static class UninstallWindow
{
    internal static int Run(bool quiet)
    {
        using var window=new Window(quiet,receive=>Backend.Run("uninstall",new { },receive),Shortcuts.RemoveOwn,
            (text,failed)=>MessageBox.Show(text,Lang.T("app"),failed?MessageBoxButtons.RetryCancel:MessageBoxButtons.OK,
                failed?MessageBoxIcon.Warning:MessageBoxIcon.Information)==DialogResult.Retry);
        Application.Run(window);return window.Result;
    }

    internal sealed class Window : Form
    {
        internal int Result { get; private set; }=2;
        internal ProgressBar Bar { get; }=new() { Style=ProgressBarStyle.Marquee,Dock=DockStyle.Bottom,Height=14 };
        private bool finished;

        /// <param name="tell">Shows a text; for a failure the answer says whether to try again.</param>
        internal Window(bool quiet,Func<Action<JsonElement>,Task<JsonElement>> remove,Action removeShortcuts,Func<string,bool,bool> tell)
        {
            SuspendLayout();AutoScaleDimensions=new SizeF(96,96);AutoScaleMode=AutoScaleMode.Dpi;
            Text=Lang.T("uninstallTitle");Font=new Font("Segoe UI",10);ClientSize=new Size(600,130);BackColor=Color.White;
            StartPosition=FormStartPosition.CenterScreen;FormBorderStyle=FormBorderStyle.FixedDialog;MaximizeBox=MinimizeBox=false;
            Bar.AccessibleName=Lang.T("progressName");
            Controls.Add(new Label { Text=Lang.T("uninstallInfo"),Dock=DockStyle.Fill,Padding=new Padding(20) });Controls.Add(Bar);
            if(quiet){ShowInTaskbar=false;StartPosition=FormStartPosition.Manual;Location=new Point(-30000,-30000);}
            ResumeLayout(false);PerformLayout();
            // Half a removal is no state to leave: the window stays until the backend is done.
            FormClosing+=(_,e)=>{if(!finished)e.Cancel=true;};
            Shown+=async(_,_)=>
            {
                try{while(await Remove(quiet,remove,removeShortcuts,tell)){}}
                finally{finished=true;Close();}
            };
        }

        private async Task<bool> Remove(bool quiet,Func<Action<JsonElement>,Task<JsonElement>> remove,Action removeShortcuts,Func<string,bool,bool> tell)
        {
            try
            {
                var value=await remove(Receive);Result=0;
                // The copy is gone; a shortcut that cannot be read is no reason to call that a failure.
                try{removeShortcuts();}
                catch(Exception error)when(error is IOException or UnauthorizedAccessException or System.Runtime.InteropServices.COMException){}
                if(quiet)return false;
                string? saves=value.TryGetProperty("saves",out var place)&&place.ValueKind==JsonValueKind.String?place.GetString():null;
                tell(Lang.T("uninstallDone")+(saves==null?"":Environment.NewLine+Environment.NewLine+string.Format(Lang.T("uninstallSaves"),saves)),false);
                return false;
            }
            catch(Exception error)
            {
                string code=error is BackendError backend?backend.Code:"operation_failed";
                return !quiet&&tell(Lang.T(code)+Environment.NewLine+Environment.NewLine+Lang.T("uninstallFailed"),true);
            }
        }

        private void Receive(JsonElement value)
        {
            if(InvokeRequired){BeginInvoke(()=>Receive(value));return;}
            if(value.GetProperty("kind").GetString()!="progress")return;
            long current=value.GetProperty("current").GetInt64(),total=value.GetProperty("total").GetInt64();
            Bar.Style=total>0?ProgressBarStyle.Continuous:ProgressBarStyle.Marquee;
            if(total>0)Bar.Value=(int)Math.Clamp(current*100/total,0,100);
        }
    }
}
