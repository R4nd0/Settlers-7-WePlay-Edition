using System.Text.Json;

namespace S7Desktop;

// The language of the game itself, apart from the language of this window (docs/GAME-LANGUAGE.md). The backend lists what
// the copy really contains; the choice is saved at once and used by the next start.
internal sealed partial class MainForm
{
    private readonly ComboBox gameLanguage=Combo();
    private readonly Label gameLanguageState=new() {AutoSize=true,Margin=new Padding(0,6,0,6),MaximumSize=new Size(900,0)};
    private TabPage gameLanguagePage=null!;
    private JsonElement? gameLanguages;
    private string savedGameLanguage="";
    private bool gameLanguageAsked,gameLanguageFailed;
    // Every language in its own words, like the choice of the launcher's language.
    private static readonly Dictionary<string,string> GameLanguageNames=new() {
        ["DE"]="Deutsch",["EN"]="English",["PL"]="Polski",["FR"]="Français",["IT"]="Italiano",["ES"]="Español",["NL"]="Nederlands",["CZ"]="Čeština"};

    private void BuildGameLanguagePage()
    {
        var page=Stack(ScrollPanel(gameLanguagePage));
        Add(page,Title(Label("gameLanguage")));
        Add(page,Label("gameLanguageIntro"));
        Add(page,Field("gameLanguage",gameLanguage));
        gameLanguage.Dock=DockStyle.None;gameLanguage.Anchor=AnchorStyles.Left;gameLanguage.Width=420;
        Add(page,gameLanguageState);
        Add(page,Label("gameLanguageVoices"));Add(page,Label("gameLanguageOnline"));
        gameLanguage.SelectionChangeCommitted+=async (_,_)=>await SaveGameLanguage();
        settingsTabs.SelectedIndexChanged+=(_,_)=>AskGameLanguages();tabs.SelectedIndexChanged+=(_,_)=>AskGameLanguages();
        FillGameLanguages();
    }
    /// <summary>Another copy may hold other languages: the next look at the page reads them again.</summary>
    private void ResetGameLanguages(){gameLanguageAsked=false;AskGameLanguages();}
    private void AskGameLanguages()
    {
        if(gameLanguageAsked||testing||tabs.SelectedTab!=settingsPage||settingsTabs.SelectedTab!=gameLanguagePage)return;
        gameLanguageAsked=true;_=LoadGameLanguages();
    }
    /// <summary>Reads beside everything else, as the archives are opened for it.</summary>
    private async Task LoadGameLanguages()
    {
        try
        {
            var state=await Backend.Run("game-language",new {},_=>{},trackOperation:false,cancellationToken:backgroundLifetime.Token);
            if(!IsDisposed)ShowGameLanguages(state);
        }
        catch(Exception error)when(error is BackendError or IOException or OperationCanceledException or ObjectDisposedException)
        {
            // Asked again at the next look at the page.
            gameLanguageAsked=false;
            if(!IsDisposed&&error is BackendError){gameLanguageFailed=true;FillGameLanguages();}
        }
    }
    private void ShowGameLanguages(JsonElement state)
    {
        gameLanguages=state.Clone();gameLanguageFailed=false;savedGameLanguage=state.GetProperty("selected").GetString()??"";
        FillGameLanguages();
    }
    private void FillGameLanguages()
    {
        gameLanguage.Items.Clear();gameLanguage.Items.Add(new Item("",Lang.T("gameLanguageDefault")));
        if(gameLanguages is JsonElement state)
            foreach(var row in state.GetProperty("languages").EnumerateArray())
            {
                string code=row.GetProperty("code").GetString()!;
                gameLanguage.Items.Add(new Item(code,GameLanguageNames.GetValueOrDefault(code,code)+"  –  "+Lang.T(row.GetProperty("voices").GetBoolean()?"gameLanguageFull":"gameLanguageText")));
            }
        int selected=0;
        for(int i=1;i<gameLanguage.Items.Count;i++)if(gameLanguage.Items[i] is Item item&&item.Key==savedGameLanguage)selected=i;
        gameLanguage.SelectedIndex=selected;
        // A saved language that this copy no longer has: the game starts as before, and the page says why.
        gameLanguageState.Text=gameLanguageFailed?Lang.T("gameLanguageUnread"):gameLanguages==null?Lang.T("gameLanguageReading")
            :savedGameLanguage!=""&&selected==0?string.Format(Lang.T("gameLanguageGone"),GameLanguageNames.GetValueOrDefault(savedGameLanguage,savedGameLanguage))
            :Lang.T("gameLanguageNext");
        UpdateGameLanguage();
    }
    private void UpdateGameLanguage()=>gameLanguage.Enabled=gameLanguages!=null&&Editable;
    private async Task SaveGameLanguage()
    {
        if(gameLanguage.SelectedItem is not Item chosen||chosen.Key==savedGameLanguage)return;
        gameLanguage.Enabled=false;
        try
        {
            ShowGameLanguages(testing&&testUiBackend!=null?await testUiBackend("game-language-save",new {language=chosen.Key})
                :await Backend.Run("game-language-save",new {language=chosen.Key},_=>{},trackOperation:false));
            if(!gameRunning)status.Text=string.Format(Lang.T("gameLanguageSaved"),chosen.Label);
        }
        catch(Exception error)when(error is BackendError or IOException){FillGameLanguages();ShowError(error);}
    }
}
