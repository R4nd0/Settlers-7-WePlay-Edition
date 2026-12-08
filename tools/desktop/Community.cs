using System.Diagnostics;
using System.Text.RegularExpressions;

namespace S7Desktop;

internal static class Community
{
    public const string DiscordCode = "j2eQgVzssc";
    public const string DiscordUrl = "https://discord.gg/" + DiscordCode;
    public const string CoffeeUrl = "https://buymeacoffee.com/kingfredo";
    public static void OpenCoffee()
    {
        try { Process.Start(new ProcessStartInfo(CoffeeUrl) { UseShellExecute=true }); }
        catch(Exception error) when(error is System.ComponentModel.Win32Exception or InvalidOperationException)
        { throw new BackendError("coffeeOpenFailed", ""); }
    }
    public static void OpenDiscord()
    {
        try { Process.Start(new ProcessStartInfo(DiscordUrl) { UseShellExecute=true }); }
        catch(Exception error) when(error is System.ComponentModel.Win32Exception or InvalidOperationException)
        { throw new BackendError("discordOpenFailed", ""); }
    }

    // This is a deliberate clipboard export. It never opens a URL containing
    // the room secret, posts a Discord message or places it on a command line.
    public static string InvitationMessage(string invitation, string language)
    {
        string code = InvitationCode(invitation);
        if(code.StartsWith("weplayx2.",StringComparison.Ordinal))
            return code+"\n\n"+(language=="de"
                ?"WePlay – private Crossplay-Einladung\nIm WePlay-Starter: Internet spielen → Crossplay → Ich habe eine Einladung → Einladung einfügen → Lobby beitreten.\nGold, Ubisoft History und Steam History spielen zusammen. Der Ersteller startet die Partie aus dem Warteraum.\nAlle benötigen dieselbe WePlay-Version. Teile diesen Code nur mit deinen Mitspielern."
                :"WePlay – private crossplay invitation\nIn the WePlay launcher: Internet play → Crossplay → I have an invitation → Paste invitation → Join lobby.\nGold, Ubisoft History and Steam History play together. The creator starts the match from the waiting room.\nEveryone needs the same WePlay version. Share this code only with your fellow players.");
        if(code.StartsWith("weplayx1.",StringComparison.Ordinal))
            return code+"\n\n"+(language=="de"
                ?"WePlay – private Gold/History-Einladung\nIm WePlay-Starter: Internet spielen → Gold + History → Einladung einfügen → Raum beitreten + S7 starten.\nGold erstellt die Partie; die eingeladene History-Ausgabe tritt bei. Folge anschließend der Anzeige im Spiel.\nAlle benötigen dieselbe WePlay-Version. Teile diesen Code nur mit deinem Mitspieler."
                :"WePlay – private Gold/History invitation\nIn the WePlay launcher: Internet play → Gold + History → Paste invitation → Join room + start S7.\nGold creates the match; the invited History edition joins. Then follow the instructions in the game.\nEveryone needs the same WePlay version. Share this code only with your fellow player.");
        if(language=="de")
            return code+"\n\nWePlay – private Raumeinladung\n"+
                "Im WePlay-Starter: Internet spielen → Ich habe eine Einladung → Einladung einfügen → Raum beitreten + S7 starten.\n"+
                "Danach in S7: Mehrspieler → Partie des Erstellers auswählen und beitreten.\n"+
                "Alle benötigen dieselbe WePlay-Version. Der Ersteller muss verbunden bleiben.\n"+
                "Teile diesen Code nur mit deinen Mitspielern.\nCommunity: "+DiscordUrl;
        return code+"\n\nWePlay – private room invitation\n"+
            "In the WePlay launcher: Internet play → I have an invitation → Paste invitation → Join room + start S7.\n"+
            "Then in S7: Multiplayer → select the creator's match and join it.\n"+
            "Everyone needs the same WePlay version. The creator must stay connected.\n"+
            "Share this code only with your players.\nCommunity: "+DiscordUrl;
    }

    internal static bool IsInvitationToken(string text)=>
        text.Length<=2048&&Regex.IsMatch(text,@"\Aweplay(?:1|x1|x2)\.[A-Za-z0-9_-]+\z");

    public static string InvitationCode(string text)
    {
        if(TryInvitationCode(text,out var code))return code;
        throw new BackendError("internet_invitation_invalid", "");
    }

    internal static bool TryInvitationCode(string text,out string code)
    {
        // Accept either a raw invitation or the exact share message generated
        // above. Do not scan arbitrary links/messages for embedded secrets.
        code="";
        if(text.Length==0||text.Length>4096)return false;
        string plain=text.Trim().Replace("\r\n","\n");
        if(plain.Length>=8&&plain.StartsWith("```\n",StringComparison.Ordinal)&&plain.EndsWith("\n```",StringComparison.Ordinal))
            plain=plain[4..^4];
        else if(plain.Length>=2&&plain[0]=='`'&&plain[^1]=='`')
            plain=plain[1..^1];
        string[] lines=plain.Split('\n');
        if(!IsInvitationToken(lines[0]) ||
            (lines.Length>1 && !(lines.Length>=3 && lines[1]=="" &&
                lines[2] is "WePlay – private Raumeinladung" or "WePlay – private room invitation" or
                    "WePlay – private Gold/History-Einladung" or "WePlay – private Gold/History invitation" or
                    "WePlay – private Crossplay-Einladung" or "WePlay – private crossplay invitation")))
            return false;
        code=lines[0];
        return true;
    }
}
