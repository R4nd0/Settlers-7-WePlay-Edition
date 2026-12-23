using System.Runtime.InteropServices;
using System.Text;

namespace S7Desktop;

/// <summary>Lets a second start bring the running launcher of the same folder to the front.</summary>
internal static class RunningWindow
{
    internal static readonly nint Answer=0x5337;
    // One message per application folder: another WePlay copy does not answer.
    internal static readonly int Request=(int)RegisterWindowMessage("S7Launcher-Show-"+Program.FolderKey);

    /// <summary>The second start has no administrator rights yet; Windows would drop its message.</summary>
    internal static void Accept(nint window){if(Request!=0)ChangeWindowMessageFilterEx(window,(uint)Request,1,0);}
    internal static void ToFront(nint window)=>SetForegroundWindow(GetLastActivePopup(window));

    internal static bool Exists(string name)
    {
        try
        {
            if(!Mutex.TryOpenExisting(name,out var running))return false;
            running.Dispose();return true;
        }
        catch(UnauthorizedAccessException){return true;} // It runs as administrator, this start does not.
    }
    internal static bool Show(TimeSpan patience,nint only=0)
    {
        if(Request==0)return false;
        var waiting=System.Diagnostics.Stopwatch.StartNew();
        while(true)
        {
            bool answered=false;
            EnumWindows((window,_)=>
            {
                var name=new StringBuilder(64);
                if(only!=0&&window!=only)return true;
                if(GetClassName(window,name,name.Capacity)==0||!name.ToString().StartsWith("WindowsForms",StringComparison.Ordinal))return true;
                GetWindowThreadProcessId(window,out uint process);AllowSetForegroundWindow(process);
                answered=SendMessageTimeout(window,(uint)Request,0,0,2,1000,out nint answer)!=0&&answer==Answer;
                return !answered;
            },0);
            if(answered||waiting.Elapsed>=patience)return answered;
            Thread.Sleep(200); // The other start may not have its window yet.
        }
    }

    private delegate bool WindowVisitor(nint window,nint data);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] private static extern uint RegisterWindowMessage(string name);
    [DllImport("user32.dll")] private static extern bool ChangeWindowMessageFilterEx(nint window,uint message,uint action,nint status);
    [DllImport("user32.dll")] private static extern bool EnumWindows(WindowVisitor visitor,nint data);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] private static extern int GetClassName(nint window,StringBuilder name,int size);
    [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(nint window,out uint process);
    [DllImport("user32.dll")] private static extern bool AllowSetForegroundWindow(uint process);
    [DllImport("user32.dll")] private static extern bool SetForegroundWindow(nint window);
    [DllImport("user32.dll")] private static extern nint GetLastActivePopup(nint window);
    [DllImport("user32.dll",EntryPoint="SendMessageTimeoutW")]
    private static extern nint SendMessageTimeout(nint window,uint message,nint first,nint second,uint flags,uint milliseconds,out nint result);
}
