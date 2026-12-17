using System.Collections;
using System.Diagnostics;
using System.Net;
using System.Net.NetworkInformation;
using System.Net.Sockets;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Security.Principal;
using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;
using WePlay.Helpers;

internal sealed record Rule(string Name,string Program,int Protocol,int Profiles,string Remote,string Local="*",string? Interface=null,string? Port=null,bool Install=true);

internal static class Program
{
    private static readonly string[] Programs=["Base/Bin/Settlers7R.exe","Runtime/dotnet/dotnet.exe","Runtime/python/python.exe"];
    private const string Group="WePlay managed networking";

    [STAThread]
    private static int Main(string[] args)
    {
        Console.OutputEncoding=new UTF8Encoding(false);
        try
        {
            if(args is ["capabilities"]){Print(new {format="weplay-windows-capabilities-v1",directory_crypto=1,internet_firewall=3,crossplay_firewall=1,network_rules=3});return 0;}
            if(args is ["directory-crypto",string operation]){Print(DirectoryCrypto.Run(operation));return 0;}
            if(args is ["interfaces"]){Print(Interfaces());return 0;}
            if(args is ["processes"]){Print(Processes());return 0;}
            if(args is ["inspect-firewall",string prefix]){Print(Inspect(prefix));return 0;}
            if(args.Length>0&&args[0]=="adapter-cleanup")
            {
                if(args.Length is not (4 or 5)||args.Length==5&&args[4]!="crossplay")throw new InvalidDataException("helper_invalid");
                Bundle(args[1],args.Length==5);if(!IsAdmin())throw new UnauthorizedAccessException("helper_admin_required");
                AdapterCleanup.Remove(args[2],args[3]);Print(new {ok=true});return 0;
            }
            bool plan=args.Length>0&&args[0].StartsWith("plan-",StringComparison.Ordinal);
            if(args is ["firewall-sweep"] or ["plan-sweep"])
            {
                // Own rules whose program is gone (a game copy that was replaced and removed): nothing else.
                var stale=StaleRules();
                if(plan){Print(stale);return 0;}
                if(!IsAdmin())throw new UnauthorizedAccessException("helper_admin_required");
                RemoveRules(stale);Print(new {ok=true,removed=stale.Count});return 0;
            }
            if(args.Length>0&&args[0] is "lan-firewall" or "plan-lan")
            {
                // <root> apply|remove [listener <program>]      a Gold copy is accepted like any other
                if(args.Length is not (3 or 5)||args[2] is not ("apply" or "remove")||args.Length==5&&args[3]!="listener")throw new InvalidDataException("helper_invalid");
                string root=Bundle(args[1],true);var rules=LanRules(root,args.Length==5?args[4]:null,args[2]=="remove");
                if(plan){Print(rules);return 0;}
                if(!IsAdmin())return Elevate(args);
                Apply(rules,args[2]=="remove");
                string marker=SafePaths.Plain(Path.Combine(root,"LocalData/desktop-firewall.json"));
                if(args[2]=="remove")File.Delete(marker);
                else
                {
                    Directory.CreateDirectory(Path.GetDirectoryName(marker)!);
                    // v2: the rules cover every network profile (v1 was the private profile only).
                    // v3: the launcher's own Python has a rule too, and a Gold copy has rules at all.
                    WriteAtomic(marker,JsonSerializer.Serialize(new {format="s7-private-firewall-v3",key=LanKey(root)}));
                }
                Print(new {ok=true});return 0;
            }
            if(args.Length>0&&args[0] is "internet-firewall" or "plan-internet")
            {
                // <root> <key> remove [listener <program>] [crossplay]
                // <root> <key> prepare [crossplay]                      the two rules of easytier-core, before it starts
                // <root> <key> apply <address> <adapter> [listener <program>] [crossplay]
                if(args.Length is <4 or >9||!Regex.IsMatch(args[2],"\\A[0-9a-f]{32}\\z"))throw new InvalidDataException("helper_invalid");
                var rest=args.Skip(3).ToList();
                bool crossplay=rest[^1]=="crossplay";
                if(crossplay)rest.RemoveAt(rest.Count-1);
                if(rest.Count==0)throw new InvalidDataException("helper_invalid");
                string mode=rest[0];rest.RemoveAt(0);
                string? listener=null;
                if(rest.Count>=2&&rest[^2]=="listener"){listener=rest[^1];rest.RemoveRange(rest.Count-2,2);}
                bool remove=mode=="remove",prepare=mode=="prepare";
                if(!(remove&&rest.Count==0||prepare&&rest.Count==0&&listener==null||mode=="apply"&&rest.Count==2)||listener!=null&&!crossplay)
                    throw new InvalidDataException("helper_invalid");
                string root=Bundle(args[1],crossplay);
                // Removal needs only owned names; no live adapter is required after failure.
                var rules=InternetRules(root,args[2],mode=="apply"?rest[0]:null,mode=="apply"?rest[1]:null,crossplay,listener,prepare);
                if(plan){Print(rules);return 0;}
                if(!IsAdmin())throw new UnauthorizedAccessException("helper_admin_required");
                Apply(rules,remove);Print(new {ok=true});return 0;
            }
            throw new InvalidDataException("helper_invalid");
        }
        catch(Exception error)
        {
            string code=error.Message;
            if(!Regex.IsMatch(code,"\\Ahelper_[a-z_]+\\z"))code=error is UnauthorizedAccessException?"helper_permission_denied":"helper_failed";
            Console.Error.WriteLine(code);
#if HELPER_DIAGNOSTICS
            Console.Error.WriteLine(error);
#endif
            return 2;
        }
    }
    private static void Print(object value)=>Console.WriteLine(JsonSerializer.Serialize(value));
    private static bool IsAdmin()=>new WindowsPrincipal(WindowsIdentity.GetCurrent()).IsInRole(WindowsBuiltInRole.Administrator);
    private static int Elevate(string[] args)
    {
        // Do not pass runtime startup hooks/profilers to the elevated helper.
        // This changes only our process environment, never a user/machine setting.
        foreach(string key in Environment.GetEnvironmentVariables().Keys)
            if(new[]{"DOTNET_","CORECLR_","COR_","COMPLUS_"}.Any(prefix=>key.StartsWith(prefix,StringComparison.OrdinalIgnoreCase)))
                Environment.SetEnvironmentVariable(key,null,EnvironmentVariableTarget.Process);
        string self=SafePaths.Plain(Environment.ProcessPath??throw new InvalidDataException("helper_invalid"));
        var start=new ProcessStartInfo(self){UseShellExecute=true,Verb="runas",WindowStyle=ProcessWindowStyle.Hidden};
        foreach(string argument in args)start.ArgumentList.Add(argument);
        try{using var child=Process.Start(start)??throw new InvalidDataException("helper_failed");child.WaitForExit();return child.ExitCode;}
        catch(System.ComponentModel.Win32Exception error) when(error.NativeErrorCode==1223){throw new InvalidDataException("helper_cancelled");}
    }
    private static bool GoldRoot(string root)=>File.Exists(Path.Combine(root,"gold-install.json"));
    private static string[] NetworkPrograms(string root,bool crossplay)=>crossplay&&GoldRoot(root)
        ?["Data/Base/_Dbg/Bin/Release/Settlers7R.exe",Programs[1],Programs[2]]:Programs;
    private static string Bundle(string path,bool crossplay=false)
    {
        string root=SafePaths.Plain(path);
        bool gold=crossplay&&GoldRoot(root);
        string manifest=SafePaths.FileAt(root,gold?"gold-install.json":"compatibility.json");
        if(new FileInfo(manifest).Length>4*1024*1024)throw new InvalidDataException("helper_invalid");
        using(var json=JsonDocument.Parse(File.ReadAllBytes(manifest)))
            if(json.RootElement.GetProperty("format").GetString()!=(gold?"weplay-gold-install-v1":"s7-content-v1")
                ||gold&&json.RootElement.GetProperty("platform_independent").ValueKind!=JsonValueKind.True)
                throw new InvalidDataException("helper_invalid");
        foreach(string program in NetworkPrograms(root,crossplay))SafePaths.FileAt(root,program);
        if(gold)
        {
            string descriptor=SafePaths.FileAt(root,"Launcher/platform-standalone.json");
            if(new FileInfo(descriptor).Length>16384)throw new InvalidDataException("helper_invalid");
            using(var json=JsonDocument.Parse(File.ReadAllBytes(descriptor)))
                if(json.RootElement.GetProperty("format").GetString()!="weplay-platform-independent-v1"
                    ||json.RootElement.GetProperty("edition").GetString()!="gold")throw new InvalidDataException("helper_invalid");
            using var image=File.OpenRead(SafePaths.FileAt(root,"Data/Base/_Dbg/Bin/Release/Settlers7R.exe"));
            if(Convert.ToHexString(SHA256.HashData(image)).ToLowerInvariant()!="76ae5c8a9f74d997a662d347803398cf39ea034e5344725c0ccb0a1ea94bf5ab")
                throw new InvalidDataException("helper_invalid");
        }
        return root;
    }
    private static string LanKey(string root)=>Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(root.ToLowerInvariant())))[..16];
    private static List<Rule> LanRules(string root,string? listener=null,bool remove=false)
    {
        var result=new List<Rule>();string key=LanKey(root);bool gold=GoldRoot(root);string[] programs=NetworkPrograms(root,true);
        // One rule per program and protocol, for every network profile, without a port: Windows asks about a
        // program the moment it listens without a rule that covers that listener in the active profile, and many
        // home networks are "public" to Windows. What limits the rule is the remote scope, the local subnet.
        // A Gold copy runs neither the LAN service (1) nor the LAN hub (2): only its game gets a rule.
        for(int i=0;i<programs.Length;i++)foreach(int protocol in new[]{6,17})
            result.Add(new($"S7LAN-{key}-{i}-{(protocol==6?"TCP":"UDP")}",SafePaths.FileAt(root,programs[i]),protocol,int.MaxValue,"LocalSubnet",Install:!gold||i==0));
        // 3: the launcher's backend, the Python of the app package. It searches the LAN and accepts LAN lobbies
        // in its own process, for every edition. Removal takes the rule by its name and this helper's group.
        string? program=remove?null:Listener(root,listener);
        if(remove||program!=null)foreach(int protocol in new[]{6,17})
            result.Add(new($"S7LAN-{key}-3-{(protocol==6?"TCP":"UDP")}",program??"",protocol,int.MaxValue,"LocalSubnet",Install:program!=null));
        return result;
    }
    // The lobby of a crossplay room is accepted by the launcher's backend, and that is the Python of the app package,
    // not the one of the game copy that rule 2 names. It gets its own rule, but only when it is byte for byte the
    // interpreter of this verified copy: the firewall is never opened for any other program.
    private static string? Listener(string root,string? program)
    {
        if(program==null)return null;
        string path=SafePaths.Plain(program),own=SafePaths.FileAt(root,Programs[2]);
        if(!File.Exists(path)||!string.Equals(Path.GetFileName(path),"python.exe",StringComparison.OrdinalIgnoreCase)
            ||SafePaths.Hash(path)!=SafePaths.Hash(own))throw new InvalidDataException("helper_invalid");
        return string.Equals(path,own,StringComparison.OrdinalIgnoreCase)?null:path;
    }
    private static List<Rule> InternetRules(string root,string key,string? address,string? name,bool crossplay=false,string? listener=null,bool prepare=false)
    {
        string core=SafePaths.FileAt(root,"Runtime/easytier/easytier-core.exe");
        var coreRules=new List<Rule>{new($"S7ET-{key}-core-TCP",core,6,int.MaxValue,"*",Port:"11010"),new($"S7ET-{key}-core-UDP",core,17,int.MaxValue,"*")};
        // Before easytier-core starts: Windows asks about a program the moment it listens without a rule for it.
        // These two rules need neither the overlay address nor the adapter, so they can stand before the core runs.
        if(prepare)return coreRules;
        string local="*",remote="*";
        if(address!=null)
        {
            if(name==null||!Regex.IsMatch(name,"\\AWePlay-[0-9a-f]{8}\\z")||!IPAddress.TryParse(address,out var ip)||ip.AddressFamily!=AddressFamily.InterNetwork||ip.ToString()!=address)throw new InvalidDataException("helper_invalid");
            byte[] b=ip.GetAddressBytes();
            if(!(b[0]==10||b[0]==172&&b[1]>=16&&b[1]<=31||b[0]==192&&b[1]==168)||b[3] is 0 or 255)throw new InvalidDataException("helper_invalid");
            var adapters=NetworkInterface.GetAllNetworkInterfaces().Where(x=>x.Name==name&&x.OperationalStatus==OperationalStatus.Up).ToArray();
            if(adapters.Length!=1)throw new InvalidDataException("helper_overlay_changed");
            var addresses=adapters[0].GetIPProperties().UnicastAddresses.Where(x=>x.Address.AddressFamily==AddressFamily.InterNetwork).ToArray();
            if(addresses.Length!=1||addresses[0].Address.ToString()!=address||addresses[0].PrefixLength!=24)throw new InvalidDataException("helper_overlay_changed");
            local=address;remote=$"{b[0]}.{b[1]}.{b[2]}.0/24";
        }
        var result=new List<Rule>();
        for(int i=0;i<Programs.Length;i++)foreach(int protocol in new[]{6,17})
        {
            // Keep the old owned names so removal also reclaims earlier broad
            // rules. Unused combinations remain removal-only plans.
            // Overlay ACLs enforce the default deny.
            string? port=crossplay?((i,protocol)==(2,6)?"9113":null):(i,protocol) switch
            {
                (0,17)=>"3074,6200,9103",
                (1,6)=>"9110", (1,17)=>"9111", (2,17)=>"9112",
                _=>null
            };
            result.Add(new($"S7ET-{key}-{i}-{(protocol==6?"TCP":"UDP")}",SafePaths.FileAt(root,NetworkPrograms(root,crossplay)[i]),protocol,int.MaxValue,remote,local,name,port,port!=null));
        }
        if(crossplay)
        {
            // Same scope as rule 2 (overlay address, its /24, the adapter, TCP 9113). Removal without the program
            // (an empty program) takes the rule by its name and this helper's group.
            string? program=Listener(root,listener);
            if(program!=null||listener==null)
                result.Add(new($"S7ET-{key}-listener-TCP",program??"",6,int.MaxValue,remote,local,name,"9113",program!=null));
        }
        result.AddRange(coreRules);
        return result;
    }
    // Rules of this helper's group with one of its two name forms whose program file no longer exists. The rule
    // of the launcher's Python (3) belongs to a game copy: it goes when no other rule of that copy has its program.
    private static List<string> StaleRules()
    {
        dynamic policy=Com("HNetCfg.FwPolicy2"),rules=policy.Rules;var result=new List<string>();
        var launcher=new List<string>();var alive=new HashSet<string>();
        try
        {
            foreach(dynamic rule in (IEnumerable)rules)
            {
                try
                {
                    string name=(string)rule.Name;
                    if(!Regex.IsMatch(name,"\\A(?:S7LAN-[0-9A-F]{16}-[0-3]-(?:TCP|UDP)|S7ET-[0-9a-f]{32}-(?:[0-2]|core|listener)-(?:TCP|UDP))\\z"))continue;
                    if(!string.Equals((string?)rule.Grouping,Group,StringComparison.Ordinal)||(int)rule.Direction!=1)continue;
                    string? program=(string?)rule.ApplicationName;
                    if(string.IsNullOrEmpty(program)||!Path.IsPathFullyQualified(program))continue;
                    bool lan=name.StartsWith("S7LAN-",StringComparison.Ordinal);
                    if(lan&&name[23]=='3'){launcher.Add(name);continue;}
                    if(File.Exists(program)){if(lan)alive.Add(name[..22]);continue;}
                    if(result.Count<4096)result.Add(name);
                }
                finally{Marshal.FinalReleaseComObject(rule);}
            }
        }
        finally{Marshal.FinalReleaseComObject(rules);Marshal.FinalReleaseComObject(policy);}
        foreach(string name in launcher)if(!alive.Contains(name[..22])&&result.Count<4096)result.Add(name);
        return result;
    }
    private static void RemoveRules(List<string> names)
    {
        dynamic policy=Com("HNetCfg.FwPolicy2"),rules=policy.Rules;
        try{foreach(string name in names){try{rules.Remove(name);}catch(Exception error) when((uint)error.HResult==0x80070002){}}}
        finally{Marshal.FinalReleaseComObject(rules);Marshal.FinalReleaseComObject(policy);}
    }
    private static dynamic Com(string progId)=>Activator.CreateInstance(Type.GetTypeFromProgID(progId,true)!)!;
    private static void Apply(List<Rule> plans,bool remove)
    {
        dynamic policy=Com("HNetCfg.FwPolicy2");dynamic rules=policy.Rules;
        var added=new List<string>();
        try
        {
            // Group policy can disallow locally added rules. Report failure instead of pretending success.
            if(!remove&&(int)policy.LocalPolicyModifyState!=0)throw new UnauthorizedAccessException("helper_policy_blocked");
            foreach(var plan in plans)
            {
                dynamic? existing=null;
                // The CLR maps this COM HRESULT to FileNotFoundException on some systems.
                try{existing=rules.Item(plan.Name);}catch(Exception error) when((uint)error.HResult==0x80070002){}
                if(existing!=null)
                {
                    try
                    {
                        // The rules of the launcher's Python are owned by this helper's group: their program is not
                        // part of the game copy and is not named at removal.
                        bool owned=plan.Program.Length==0||Regex.IsMatch(plan.Name,"-(?:3|listener)-(?:TCP|UDP)\\z")
                            ?string.Equals((string?)existing.Grouping,Group,StringComparison.Ordinal)
                            :string.Equals((string)existing.ApplicationName,plan.Program,StringComparison.OrdinalIgnoreCase);
                        if(!owned||(int)existing.Direction!=1||(int)existing.Action!=1)throw new InvalidDataException("helper_rule_conflict");
                        rules.Remove(plan.Name);
                    }
                    finally{Marshal.FinalReleaseComObject(existing);}
                }
                if(remove||!plan.Install||plan.Program.Length==0)continue;
                dynamic rule=Com("HNetCfg.FWRule");
                try
                {
                    rule.Name=plan.Name;rule.Description="Scoped rule owned by this WePlay installation/room.";
                    rule.Grouping=Group;rule.ApplicationName=plan.Program;rule.Protocol=plan.Protocol;
                    rule.Direction=1;rule.Action=1;rule.Profiles=plan.Profiles;rule.RemoteAddresses=plan.Remote;rule.LocalAddresses=plan.Local;
                    if(plan.Interface!=null)rule.Interfaces=new object[]{plan.Interface};
                    if(plan.Port!=null)rule.LocalPorts=plan.Port;
                    rule.EdgeTraversal=false;rule.Enabled=true;rules.Add(rule);added.Add(plan.Name);
                }
                finally{Marshal.FinalReleaseComObject(rule);}
            }
        }
        catch
        {
            foreach(string name in added){try{rules.Remove(name);}catch(COMException){}}
            throw;
        }
        finally{Marshal.FinalReleaseComObject(rules);Marshal.FinalReleaseComObject(policy);}
    }
    private static object[] Interfaces()
    {
        var result=new List<object>();
        foreach(var adapter in NetworkInterface.GetAllNetworkInterfaces().Where(x=>x.OperationalStatus==OperationalStatus.Up))
        {
            var properties=adapter.GetIPProperties();
            bool gateway=properties.GatewayAddresses.Any(x=>x.Address.AddressFamily==AddressFamily.InterNetwork&&!x.Address.Equals(IPAddress.Any));
            foreach(var address in properties.UnicastAddresses.Where(x=>x.Address.AddressFamily==AddressFamily.InterNetwork&&x.DuplicateAddressDetectionState==DuplicateAddressDetectionState.Preferred))
            {
                if(result.Count==64)throw new InvalidDataException("helper_invalid");
                result.Add(new {address=address.Address.ToString(),prefix_length=address.PrefixLength,name=adapter.Name,default_route=gateway});
            }
        }
        return result.ToArray();
    }
    private static object[] Processes()
    {
        var result=new List<object>();
        foreach(string name in new[]{"Settlers7R","Settlers7","S7Patcher","dotnet","python","easytier-core"})
        {
            foreach(var process in Process.GetProcessesByName(name))
            {
                using(process)
                {
                    if(result.Count>=4096)throw new InvalidDataException("helper_invalid");
                    string? image=null;
                    try{if(process.HasExited)continue;image=process.MainModule?.FileName;}
                    catch(System.ComponentModel.Win32Exception){}catch(InvalidOperationException){continue;}
                    bool service=name=="S7Patcher";
                    if(image!=null&&name=="dotnet")
                    {
                        var directory=new DirectoryInfo(Path.GetDirectoryName(image)!);
                        service=directory.Name.Equals("dotnet",StringComparison.OrdinalIgnoreCase)&&directory.Parent?.Name.Equals("Runtime",StringComparison.OrdinalIgnoreCase)==true&&
                            File.Exists(Path.Combine(directory.Parent.Parent!.FullName,"Server/S7Patcher.dll"));
                    }
                    result.Add(new {pid=process.Id,name=name+".exe",path=image,s7_service=service});
                }
            }
        }
        return result.ToArray();
    }
    private static object[] Inspect(string prefix)
    {
        if(!Regex.IsMatch(prefix,"\\A(?:S7LAN-[0-9A-F]{16}-|S7ET-[0-9a-f]{32}-)\\z"))throw new InvalidDataException("helper_invalid");
        dynamic policy=Com("HNetCfg.FwPolicy2"),rules=policy.Rules;var result=new List<object>();
        try
        {
            foreach(dynamic rule in (IEnumerable)rules)
            {
                try
                {
                    if(!((string)rule.Name).StartsWith(prefix,StringComparison.Ordinal))continue;
                    result.Add(new {name=(string)rule.Name,program=(string)rule.ApplicationName,protocol=(int)rule.Protocol,
                        profiles=(int)rule.Profiles,remote=(string)rule.RemoteAddresses,local=(string)rule.LocalAddresses,
                        port=(string)rule.LocalPorts,interfaces=(object?)rule.Interfaces,enabled=(bool)rule.Enabled});
                }
                finally{Marshal.FinalReleaseComObject(rule);}
            }
        }
        finally{Marshal.FinalReleaseComObject(rules);Marshal.FinalReleaseComObject(policy);}
        return result.ToArray();
    }
    private static void WriteAtomic(string path,string value)
    {
        string temporary=SafePaths.Plain(path+"."+Guid.NewGuid().ToString("N")+".tmp");
        try{File.WriteAllText(temporary,value,new UTF8Encoding(false));File.Move(temporary,path,true);}
        finally{File.Delete(temporary);}
    }
}
