using System.Security;
using System.Security.AccessControl;
using System.Security.Principal;
using Microsoft.Win32;

namespace S7Desktop;

/// <summary>
/// The launcher runs as administrator. Whoever can change its folder decides what runs then, so a
/// folder open to other Windows accounts is shown to the player first. Nothing here changes rights.
/// </summary>
internal static class FolderAccess
{
    // Marks the elevated restart: the account that answers the question already did.
    internal const string Checked="--folder-checked";
    // The answer belongs to the player's account; in the folder itself others could write it.
    private const string Answers=@"Software\WePlay Community\Settlers7WePlay\SharedFolders";
    private const string TrustedInstaller="S-1-5-80-956008885-3418522649-1831038044-1853292631-2271478464";
    private const int Change=(int)(FileSystemRights.WriteData|FileSystemRights.AppendData|FileSystemRights.Delete
        |FileSystemRights.DeleteSubdirectoriesAndFiles|FileSystemRights.ChangePermissions|FileSystemRights.TakeOwnership)
        |0x10000000|0x40000000; // GENERIC_ALL, GENERIC_WRITE

    /// <summary>True when WePlay may start with administrator rights from this folder.</summary>
    internal static bool Confirm(string root,string key)
    {
        string[] others=[];
        // A slow account lookup (for example a domain that is not reachable) must not hold up the start.
        try{var check=Task.Run(()=>Others(root));if(check.Wait(TimeSpan.FromSeconds(3)))others=check.Result;}
        catch(AggregateException){}
        return Decide(others,()=>Remembered(key),value=>Remember(key,value),()=>
            MessageBox.Show(string.Format(Lang.T("folderShared"),root,string.Join(", ",others.Select(Name))),Lang.T("app"),
                MessageBoxButtons.YesNo,MessageBoxIcon.Warning,MessageBoxDefaultButton.Button2)==DialogResult.Yes);
    }
    internal static bool Decide(string[] others,Func<string?> remembered,Action<string> remember,Func<bool> ask)
    {
        if(others.Length==0)return true;
        // Asked again as soon as further accounts get access.
        string found=string.Join(";",others);
        if(remembered()==found)return true;
        if(!ask())return false;
        remember(found);return true;
    }

    /// <summary>Accounts and groups, besides the player and Windows itself, that can change the program files.</summary>
    internal static string[] Others(string root)
    {
        using var identity=WindowsIdentity.GetCurrent();
        var user=identity.User;var found=new SortedSet<string>(StringComparer.Ordinal);
        // The folders and files that decide what runs; checking every file would take too long.
        foreach(string path in new[]{root,Path.Combine(root,"S7Launcher.exe"),Path.Combine(root,"Package"),
            Path.Combine(root,"Package","Runtime","python"),Path.Combine(root,"Package","Runtime","python","python.exe"),
            Path.Combine(root,"Package","Tools","installer"),Path.Combine(root,"Package","Tools","installer","desktop_backend.py")})
        {
            try
            {
                const AccessControlSections parts=AccessControlSections.Access|AccessControlSections.Owner;
                FileSystemSecurity? security=Directory.Exists(path)?new DirectoryInfo(path).GetAccessControl(parts):
                    File.Exists(path)?new FileInfo(path).GetAccessControl(parts):null;
                if(security!=null)foreach(string sid in Others(security,user))found.Add(sid);
            }
            catch(Exception error)when(error is IOException or UnauthorizedAccessException or SystemException){} // Unreadable rights are no reason to refuse the start.
        }
        return found.ToArray();
    }
    internal static IEnumerable<string> Others(FileSystemSecurity security,SecurityIdentifier? user)
    {
        var allowed=new Dictionary<SecurityIdentifier,int>();var denied=new Dictionary<SecurityIdentifier,int>();
        foreach(FileSystemAccessRule rule in security.GetAccessRules(true,true,typeof(SecurityIdentifier)))
        {
            // Applies to new content only; what exists is checked by itself.
            if((rule.PropagationFlags&PropagationFlags.InheritOnly)!=0)continue;
            var sid=(SecurityIdentifier)rule.IdentityReference;
            var list=rule.AccessControlType==AccessControlType.Allow?allowed:denied;
            list[sid]=list.GetValueOrDefault(sid)|(int)rule.FileSystemRights;
        }
        foreach(var item in allowed)
            if((item.Value&~denied.GetValueOrDefault(item.Key)&Change)!=0&&Foreign(item.Key,user))yield return item.Key.Value;
        // An owner can always give himself the missing rights.
        if(security.GetOwner(typeof(SecurityIdentifier)) is SecurityIdentifier owner&&Foreign(owner,user))yield return owner.Value;
    }
    private static bool Foreign(SecurityIdentifier sid,SecurityIdentifier? user)
    {
        string value=sid.Value;
        if(sid==user||value==TrustedInstaller||value=="S-1-3-4"||sid.IsWellKnown(WellKnownSidType.LocalSystemSid)
            ||sid.IsWellKnown(WellKnownSidType.BuiltinAdministratorsSid)||sid.IsWellKnown(WellKnownSidType.CreatorOwnerSid)
            ||sid.IsWellKnown(WellKnownSidType.AccountAdministratorSid)||sid.IsWellKnown(WellKnownSidType.AccountDomainAdminsSid)
            ||value.StartsWith("S-1-15-",StringComparison.Ordinal))return false; // S-1-15: app sandboxes, not accounts.
        if(!value.StartsWith("S-1-5-21-",StringComparison.Ordinal))return true;
        // Left over from an earlier Windows installation: nobody can sign in with it.
        try{sid.Translate(typeof(NTAccount));return true;}
        catch(IdentityNotMappedException){return false;}
    }
    private static string Name(string sid)
    {
        try{return ((NTAccount)new SecurityIdentifier(sid).Translate(typeof(NTAccount))).Value;}
        catch(SystemException){return sid;}
    }
    private static string? Remembered(string key)
    {
        try{using var store=Registry.CurrentUser.OpenSubKey(Answers);return store?.GetValue(key) as string;}
        catch(Exception error)when(error is IOException or UnauthorizedAccessException or SecurityException){return null;}
    }
    private static void Remember(string key,string value)
    {
        try{using var store=Registry.CurrentUser.CreateSubKey(Answers);store.SetValue(key,value);}
        catch(Exception error)when(error is IOException or UnauthorizedAccessException or SecurityException){} // Asked again next time.
    }
}
