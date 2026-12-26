using System.Text.Json;

namespace S7Desktop;

internal sealed partial class MainForm
{
    private static JsonElement GameLanguageState(string selected,params string[] codes)=>JsonSerializer.SerializeToElement(new {selected,
        languages=codes.Select(code=>new {code,voices=code is "DE" or "EN" or "PL"})});
    /// <summary>The list, what is saved, a language that vanished, and a picture of every state.</summary>
    private void TestGameLanguageUi(string folder,string language)
    {
        string[] all=["DE","EN","PL","FR","IT","ES","NL","CZ"];
        void Picture(string name)
        {
            Application.DoEvents();
            using var image=new Bitmap(Width,Height);DrawToBitmap(image,new Rectangle(0,0,Width,Height));
            image.Save(Path.Combine(folder,language+"-game-language-"+name+".png"));
        }
        var before=testUiBackend;
        try
        {
            setup.Visible=false;tabs.Visible=true;ShowSettings(gameLanguagePage);Application.DoEvents();
            if(gameLanguage.Enabled||gameLanguage.Items.Count!=1||gameLanguageState.Text!=Lang.T("gameLanguageReading"))throw new Exception("Game language before the copy is read");
            ShowGameLanguages(GameLanguageState("",all));
            string[] names=gameLanguage.Items.Cast<Item>().Select(item=>item.Label).ToArray();
            if(names.Length!=9||names[0]!=Lang.T("gameLanguageDefault")||gameLanguage.SelectedIndex!=0||!gameLanguage.Enabled
                ||names[3]!="Polski  –  "+Lang.T("gameLanguageFull")||names[4]!="Français  –  "+Lang.T("gameLanguageText"))throw new Exception("Game language list: "+string.Join("|",names));
            Picture("before");
            var saved=new List<string>();string stored="";
            testUiBackend=(action,data)=>
            {
                stored=JsonSerializer.SerializeToElement(data).GetProperty("language").GetString()!;saved.Add(action+" "+stored);
                return Task.FromResult(GameLanguageState(stored,all));
            };
            gameLanguage.SelectedIndex=3;SaveGameLanguage().GetAwaiter().GetResult();
            if(string.Join(",",saved)!="game-language-save PL"||savedGameLanguage!="PL"||gameLanguage.SelectedIndex!=3||!status.Text.Contains("Polski"))throw new Exception("Game language save");
            Picture("polish");
            SaveGameLanguage().GetAwaiter().GetResult();if(saved.Count!=1)throw new Exception("The same game language was saved twice");
            gameLanguage.SelectedIndex=0;SaveGameLanguage().GetAwaiter().GetResult();
            if(savedGameLanguage!=""||saved.Count!=2)throw new Exception("Game language as before");
            ShowGameLanguages(GameLanguageState("CZ","DE","EN"));
            if(gameLanguage.SelectedIndex!=0||!gameLanguageState.Text.Contains("Čeština"))throw new Exception("A vanished game language is not explained");
            Picture("gone");
        }
        finally{testUiBackend=before;gameLanguages=null;savedGameLanguage="";FillGameLanguages();}
    }
}
