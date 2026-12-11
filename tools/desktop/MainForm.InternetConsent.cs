namespace S7Desktop;

internal sealed partial class MainForm
{
    private Func<bool,bool>? testInternetConsent;
    private Func<string?>? testLobbyKind;
    private Func<int?>? testHumans;
    /// <summary>Seat count (2 to 4) of a new LAN lobby. A LAN lobby needs no Internet consent, but the number is asked
    /// exactly as for a public lobby; null when the player cancels. The answer lands in <see cref="selectedHumans"/>.</summary>
    private int? ChooseHumans()
    {
        if(testing&&testHumans!=null){int? chosen=testHumans();if(chosen.HasValue)selectedHumans=Math.Clamp(chosen.Value,2,4);return chosen;}
        using var dialog=new Form {Text=Lang.T("lobbyHumansTitle"),StartPosition=FormStartPosition.CenterParent,FormBorderStyle=FormBorderStyle.FixedDialog,
            MaximizeBox=false,MinimizeBox=false,ClientSize=new Size(420,150)};
        var humans=new ComboBox {DropDownStyle=ComboBoxStyle.DropDownList,Width=80,Left=20,Top=60,AccessibleName=Lang.T("crossplayHumans")};
        humans.Items.AddRange(new object[]{"2","3","4"});humans.SelectedIndex=Math.Clamp(selectedHumans,2,4)-2;
        var ok=new Button {Text=Lang.T("lobbyHumansOk"),DialogResult=DialogResult.OK,Left=190,Top=100,Width=100,Height=34};
        var cancel=new Button {Text=Lang.T("cancel"),DialogResult=DialogResult.Cancel,Left=300,Top=100,Width=100,Height=34};
        dialog.Controls.AddRange([new Label {Text=Lang.T("crossplayHumans"),Left=20,Top=20,Width=380,Height=30},humans,ok,cancel]);
        dialog.AcceptButton=ok;dialog.CancelButton=cancel;
        if(dialog.ShowDialog(this)!=DialogResult.OK)return null;
        selectedHumans=humans.SelectedIndex+2;return selectedHumans;
    }
    /// <summary>"lan" or "public" for a new lobby (the shared lobby list holds both); null when the player cancels.</summary>
    private string? ChooseLobbyKind()
    {
        if(testing&&testLobbyKind!=null)return testLobbyKind();
        var answer=MessageBox.Show(this,Lang.T("lobbyKindQuestion"),Lang.T("lobbyKindTitle"),MessageBoxButtons.YesNoCancel,MessageBoxIcon.Question);
        return answer==DialogResult.Yes?"lan":answer==DialogResult.No?"public":null;
    }
    /// <summary>Asks for the player's consent. When the player creates a lobby (<paramref name="create"/>),
    /// the dialog also asks how many humans (2 to 4) take part; the answer lands in <see cref="selectedHumans"/>.</summary>
    private bool ConfirmInternetConnection(bool publicLobby,bool create=false)
    {
        if(testing&&testInternetConsent!=null)return testInternetConsent(publicLobby);
        var consent=BuildInternetConsent(publicLobby,create);
        using var dialog=consent.Dialog;
        bool accepted=dialog.ShowDialog(this)==DialogResult.OK&&consent.Choice.Checked;
        if(accepted&&dialog.Tag is ComboBox humans)selectedHumans=Math.Clamp(humans.SelectedIndex,0,2)+2;
        return accepted;
    }

    private static (Form Dialog,CheckBox Choice,Button Connect) BuildInternetConsent(bool publicLobby,bool create=false)
    {
        var dialog=new Form {
            Text=Lang.T("internetConsentTitle"),StartPosition=FormStartPosition.CenterParent,
            ClientSize=new Size(720,590),MinimumSize=new Size(620,480),MaximizeBox=false,MinimizeBox=false
        };
        var layout=new TableLayoutPanel {Dock=DockStyle.Fill,ColumnCount=1,RowCount=3,Padding=new Padding(20)};
        layout.RowStyles.Add(new RowStyle(SizeType.Percent,100));
        layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));layout.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        var body=new Panel {Dock=DockStyle.Fill,AutoScroll=true};
        var explanation=new Label {AutoSize=true,Dock=DockStyle.Top,MaximumSize=new Size(650,0),
            Text=Lang.T(publicLobby?"internetConsentPublic":"internetConsentPrivate")+"\n\n"+Lang.T("internetConsentDetails")};
        body.Controls.Add(explanation);
        var choice=new CheckBox {AutoSize=true,Checked=false,MaximumSize=new Size(650,0),Margin=new Padding(0,16,0,12),
            Text=Lang.T("internetConsentCheck"),AccessibleName=Lang.T("internetConsentCheck")};
        var connect=new Button {AutoSize=true,MinimumSize=new Size(220,40),Enabled=false,Text=Lang.T("internetConsentConnect"),DialogResult=DialogResult.OK};
        var cancel=new Button {AutoSize=true,MinimumSize=new Size(130,40),Text=Lang.T("cancel"),DialogResult=DialogResult.Cancel};
        var buttons=new FlowLayoutPanel {AutoSize=true,Dock=DockStyle.Fill,FlowDirection=FlowDirection.RightToLeft};
        buttons.Controls.Add(connect);buttons.Controls.Add(cancel);
        choice.CheckedChanged+=(_,_)=>connect.Enabled=choice.Checked;
        if(create)
        {
            var humans=new ComboBox {DropDownStyle=ComboBoxStyle.DropDownList,Width=80,AccessibleName=Lang.T("crossplayHumans")};
            humans.Items.AddRange(new object[]{"2","3","4"});humans.SelectedIndex=0;dialog.Tag=humans;
            var row=new FlowLayoutPanel {AutoSize=true,Dock=DockStyle.Fill,Margin=new Padding(0,8,0,0)};
            row.Controls.Add(new Label {AutoSize=true,Text=Lang.T("crossplayHumans"),Margin=new Padding(0,6,10,0)});row.Controls.Add(humans);
            body.Controls.Add(row);row.Dock=DockStyle.Bottom;
        }
        layout.Controls.Add(body,0,0);layout.Controls.Add(choice,0,1);layout.Controls.Add(buttons,0,2);
        dialog.Controls.Add(layout);dialog.CancelButton=cancel;dialog.AcceptButton=connect;
        dialog.Shown+=(_,_)=>cancel.Focus();
        return (dialog,choice,connect);
    }
}
