; Installs the program into Program Files, for everyone on the computer. Run over an existing installation it updates that
; one in place. Built by installer\build.cmd from dist\SimpleMarkdownEditor.

#define Name "Simple Markdown Editor"
#define Exe "SimpleMarkdownEditor.exe"
#define Source "..\dist\SimpleMarkdownEditor"
#ifndef Version
  #define Version GetStringFileInfo(Source + "\" + Exe, "ProductVersion")
#endif
; Only for the tests: "lowest" installs for one user alone, which needs no administrator.
#ifndef Privileges
  #define Privileges "admin"
#endif
#define ProgId "SimpleMarkdownEditor.Markdown"
#define Capabilities "Software\SimpleMarkdownEditor\Capabilities"
; Windows 11 opens the page of this one program by it; Windows 10 leaves it out and opens the page of all default apps.
#define DefaultApps "ms-settings:defaultapps?registeredApp" + (Privileges == "admin" ? "Machine" : "User") + "=Simple%20Markdown%20Editor"
#define StillOpen Name + " is still open. Save your changes, close its windows and try again."

[Setup]
; Never change AppId: it is how an update finds the installed program.
AppId={{445C2E10-AA4A-41B8-B39C-2DF20D203453}
AppName={#Name}
AppVersion={#Version}
AppVerName={#Name} {#Version}
VersionInfoVersion={#Version}
DefaultDirName={autopf}\{#Name}
PrivilegesRequired={#Privileges}
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
DisableProgramGroupPage=yes
DisableDirPage=auto
; Setup closes open windows itself, in PrepareToInstall: Inno Setup's own way can leave out the ones that refuse.
CloseApplications=no
RestartApplications=no
ChangesAssociations=yes
; The only thing of the user's own that is touched is the settings folder, and only when removing the program.
UsedUserAreasWarning=no
SetupIconFile=..\assets\icon.ico
WizardSmallImageFile=..\assets\icon.png
WizardImageFile=..\assets\setup.png
UninstallDisplayIcon={app}\{#Exe}
UninstallDisplayName={#Name}
WizardStyle=modern
Compression=lzma2/max
SolidCompression=yes
OutputDir=..\dist
OutputBaseFilename=SimpleMarkdownEditor-{#Version}-setup

[Tasks]
Name: desktop; Description: "{cm:CreateDesktopIcon}"; Flags: unchecked

[Files]
Source: "{#Source}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs
; The font goes into Windows as well, which then keeps its drawn letters from one start to the next. A style that is
; there already stays as it is, also when the program is removed. The names are the ones Windows itself would give them.
#dim Fonts[8] { \
  "JetBrainsMonoNL-Regular", "JetBrains Mono NL Regular", "JetBrainsMonoNL-Bold", "JetBrains Mono NL Bold", \
  "JetBrainsMonoNL-Italic", "JetBrains Mono NL Italic", "JetBrainsMonoNL-BoldItalic", "JetBrains Mono NL Bold Italic" }
#define F
#sub InstallFont
Source: "{#Source}\fonts\{#Fonts[F]}.ttf"; DestDir: "{autofonts}"; FontInstall: "{#Fonts[F + 1]}"; Flags: onlyifdoesntexist; Check: IsNewFont('{#Fonts[F + 1]}'); AfterInstall: NoteFont('{#Fonts[F + 1]}')
#endsub
#for {F = 0; F < DimOf(Fonts); F += 2} InstallFont

[Icons]
Name: "{autoprograms}\{#Name}"; Filename: "{app}\{#Exe}"
Name: "{autodesktop}\{#Name}"; Filename: "{app}\{#Exe}"; Tasks: desktop

[Registry]
; Offers the program for Markdown files in "Open with" and in Windows' list of default apps, and opens them where nobody has
; chosen a program yet. A choice that somebody made stays: Windows lets only the user change it.
Root: HKA; Subkey: "Software\Classes\{#ProgId}"; ValueType: string; ValueData: "Markdown"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\{#ProgId}\DefaultIcon"; ValueType: string; ValueData: "{app}\{#Exe},0"
Root: HKA; Subkey: "Software\Classes\{#ProgId}\shell\open\command"; ValueType: string; ValueData: """{app}\{#Exe}"" ""%1"""
Root: HKA; Subkey: "Software\SimpleMarkdownEditor"; Flags: uninsdeletekey
Root: HKA; Subkey: "{#Capabilities}"; ValueType: string; ValueName: "ApplicationName"; ValueData: "{#Name}"
Root: HKA; Subkey: "{#Capabilities}"; ValueType: string; ValueName: "ApplicationDescription"; ValueData: "A small, fast window for reading and writing Markdown files"
Root: HKA; Subkey: "Software\RegisteredApplications"; ValueType: string; ValueName: "{#Name}"; ValueData: "{#Capabilities}"; Flags: uninsdeletevalue
#dim Extensions[2] {"md", "markdown"}
#define I
#sub RegisterExtension
Root: HKA; Subkey: "Software\Classes\.{#Extensions[I]}"; Flags: uninsdeletekeyifempty
Root: HKA; Subkey: "Software\Classes\.{#Extensions[I]}\OpenWithProgids"; ValueType: string; ValueName: "{#ProgId}"; ValueData: ""; Flags: uninsdeletevalue uninsdeletekeyifempty
Root: HKA; Subkey: "{#Capabilities}\FileAssociations"; ValueType: string; ValueName: ".{#Extensions[I]}"; ValueData: "{#ProgId}"
Root: HKA; Subkey: "Software\Classes\.{#Extensions[I]}"; ValueType: string; ValueData: "{#ProgId}"; Check: IsFree('.{#Extensions[I]}')
#endsub
#for {I = 0; I < DimOf(Extensions); I++} RegisterExtension

[Run]
Filename: "{app}\{#Exe}"; Description: "{cm:LaunchProgram,{#Name}}"; Flags: nowait postinstall skipifsilent unchecked
Filename: "{#DefaultApps}"; Description: "Choose the default program for Markdown files in Windows' settings"; Flags: shellexec nowait postinstall skipifsilent; Check: IsFirstInstall

[Code]
var
  Installed: String;  // the version found on this computer, empty when there is none

// No font of this name is registered yet, neither by an older version of this program nor by somebody else.
function IsNewFont(const Font: String): Boolean;
begin
  Result := not RegValueExists(HKA, 'Software\Microsoft\Windows NT\CurrentVersion\Fonts', Font + ' (TrueType)');
end;

// Remembers which ones are ours, for removing them.
procedure NoteFont(const Font: String);
begin
  if not IsNewFont(Font) then RegWriteStringValue(HKA, 'Software\SimpleMarkdownEditor\Fonts', Font, ExpandConstant(CurrentFilename));
end;

function AddFontResource(Path: String): Integer;
  external 'AddFontResourceW@gdi32.dll stdcall setuponly';

// A font that was held open while the program was removed is still in its place, but Windows does not know it any more. Setup
// does not copy over it and so would not register it either: the family would be there without some of its styles.
procedure TakeBackFont(const Name, Font: String);
var
  Path, Value: String;
begin
  Path := ExpandConstant('{autofonts}\') + Name + '.ttf';
  if not IsNewFont(Font) or not FileExists(Path) then Exit;
  try
    if GetSHA256OfFile(Path) <> GetSHA256OfFile(ExpandConstant('{app}\fonts\') + Name + '.ttf') then Exit;  // somebody else's
  except
    Exit;
  end;
  if IsAdminInstallMode then Value := Name + '.ttf' else Value := Path;
  if not RegWriteStringValue(HKA, 'Software\Microsoft\Windows NT\CurrentVersion\Fonts', Font + ' (TrueType)', Value) then Exit;
  RegWriteStringValue(HKA, 'Software\SimpleMarkdownEditor\Fonts', Font, Path);
  AddFontResource(Path);
  PostBroadcastMessage($1D, 0, 0);  // WM_FONTCHANGE
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep <> ssPostInstall then Exit;
#sub TakeBack
  TakeBackFont('{#Fonts[F]}', '{#Fonts[F + 1]}');
#endsub
#for {F = 0; F < DimOf(Fonts); F += 2} TakeBack
end;

function InitializeSetup: Boolean;
begin
  if not RegQueryStringValue(HKA, 'Software\Microsoft\Windows\CurrentVersion\Uninstall\' +
      ExpandConstant('{#emit SetupSetting("AppId")}_is1'), 'DisplayVersion', Installed) then
    Installed := '';
  Result := True;
end;

function IsFirstInstall: Boolean;
begin
  Result := Installed = '';
end;

// True when no program is registered to open these files, or this one is already.
function IsFree(Extension: String): Boolean;
var
  Opener: String;
begin
  Result := not RegQueryStringValue(HKA, 'Software\Classes\' + Extension, '', Opener) or (Opener = '') or (Opener = '{#ProgId}');
end;

// An update keeps the answers of the first installation.
function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := (PageID = wpSelectTasks) and not IsFirstInstall;
end;

// True while a window runs from the installed file: Windows lets nobody write to it then.
function StillOpen: Boolean;
var
  Exe: TFileStream;
begin
  Result := False;
  if not FileExists(ExpandConstant('{app}\{#Exe}')) then Exit;
  try
    Exe := TFileStream.Create(ExpandConstant('{app}\{#Exe}'), fmOpenReadWrite or fmShareDenyNone);
    Exe.Free;
  except
    Result := True;
  end;
end;

function FindWindowEx(Parent, After: HWND; ClassName: String; Title: NativeInt): HWND;
  external 'FindWindowExW@user32.dll stdcall setuponly';
function GetWindowThreadProcessId(Window: HWND; var Process: DWORD): DWORD;
  external 'GetWindowThreadProcessId@user32.dll stdcall setuponly';
function SendMessageTimeout(Window: HWND; Msg: UINT; W: WPARAM; L: LPARAM; Flags, Timeout: UINT; var Answer: UINT_PTR): LRESULT;
  external 'SendMessageTimeoutW@user32.dll stdcall setuponly';
function OpenProcess(Access: DWORD; Inherit: BOOL; Process: DWORD): THandle;
  external 'OpenProcess@kernel32.dll stdcall setuponly';
function CloseHandle(Handle: THandle): BOOL;
  external 'CloseHandle@kernel32.dll stdcall setuponly';
function QueryFullProcessImageName(Process: THandle; Flags: DWORD; Name: String; var Size: DWORD): BOOL;
  external 'QueryFullProcessImageNameW@kernel32.dll stdcall setuponly';

function IsInstalledProgram(Window: HWND): Boolean;
var
  Id, Size: DWORD;
  Process: THandle;
  Path: String;
begin
  Result := False;
  GetWindowThreadProcessId(Window, Id);
  Process := OpenProcess($1000, False, Id);  // PROCESS_QUERY_LIMITED_INFORMATION
  if Process = 0 then Exit;
  Size := 1000;
  SetLength(Path, Size);
  if QueryFullProcessImageName(Process, 0, Path, Size) then
    Result := CompareText(Copy(Path, 1, Size), ExpandConstant('{app}\{#Exe}')) = 0;
  CloseHandle(Process);
end;

// Asks the program's windows to close, the way Windows does when a program is to be replaced. One that has text that is
// not saved says no. True when none is left.
function CloseWindows: Boolean;
var
  Window, Next: HWND;
  Answer: UINT_PTR;
  I: Integer;
begin
  Next := FindWindowEx(0, 0, 'SimpleMarkdownEditor', 0);
  while Next <> 0 do
  begin
    Window := Next;
    Next := FindWindowEx(0, Window, 'SimpleMarkdownEditor', 0);
    if IsInstalledProgram(Window) then
    begin
      Answer := 0;
      SendMessageTimeout(Window, $11, 0, 1, 2, 3000, Answer);  // WM_QUERYENDSESSION, ENDSESSION_CLOSEAPP
      if Answer <> 0 then SendMessageTimeout(Window, $16, 1, 1, 2, 3000, Answer);  // WM_ENDSESSION
    end;
  end;
  for I := 1 to 20 do
    if StillOpen then Sleep(50);
  Result := not StillOpen;
end;

// Before anything is changed. When a window stays open Setup ends here and the installed version stays whole.
function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  if not StillOpen then Exit;
  while not CloseWindows do
    if SuppressibleMsgBox('{#StillOpen}', mbError, MB_RETRYCANCEL, IDCANCEL) <> IDRETRY then
    begin
      Result := '{#StillOpen}';
      Exit;
    end;
end;

// ----------------------------------------------------------------------------------------------------------- removing it

function SettingsFolder: String;
begin
  Result := ExpandConstant('{userappdata}\{#Name}');
end;

// Removing goes on only when no window is open: one that is would keep its file, and write its settings again.
function InitializeUninstall: Boolean;
begin
  Result := True;
  while Result and StillOpen do
    Result := not UninstallSilent and (TaskDialogMsgBox('{#Name} is still open.', 'Close its windows and try again.',
      mbError, MB_RETRYCANCEL, ['&Try again'], 0) = IDRETRY);
end;

// Not if another program has taken its place since.
procedure GiveUp(Extension: String);
var
  Opener: String;
begin
  if RegQueryStringValue(HKA, 'Software\Classes\' + Extension, '', Opener) and (Opener = '{#ProgId}') then
    RegDeleteValue(HKA, 'Software\Classes\' + Extension, '');
end;

var
  FontNames: TArrayOfString;   // the ones this program put into Windows
  FontFiles: array of String;

function RemoveFontResource(Path: String): BOOL;
  external 'RemoveFontResourceW@gdi32.dll stdcall uninstallonly';

procedure FindFonts;
var
  I: Integer;
begin
  if not RegGetValueNames(HKA, 'Software\SimpleMarkdownEditor\Fonts', FontNames) then Exit;
  SetArrayLength(FontFiles, GetArrayLength(FontNames));
  for I := 0 to GetArrayLength(FontNames) - 1 do
    if not RegQueryStringValue(HKA, 'Software\SimpleMarkdownEditor\Fonts', FontNames[I], FontFiles[I]) then FontFiles[I] := '';
end;

// Inno Setup takes the fonts it registered out of Windows itself, but not the ones that TakeBackFont did.
procedure ForgetFont(const Font, Path: String);
var
  Value: String;
begin
  if not RegQueryStringValue(HKA, 'Software\Microsoft\Windows NT\CurrentVersion\Fonts', Font + ' (TrueType)', Value) then Exit;
  if (CompareText(Value, Path) <> 0) and (CompareText(Value, ExtractFileName(Path)) <> 0) then Exit;  // somebody else's by now
  RegDeleteValue(HKA, 'Software\Microsoft\Windows NT\CurrentVersion\Fonts', Font + ' (TrueType)');
  RemoveFontResource(Path);
  PostBroadcastMessage($1D, 0, 0);  // WM_FONTCHANGE
end;

// Windows' font service keeps a font open for a while after it was used, and then it cannot be deleted, only moved. So its
// name is free again at once, and Windows deletes the file itself when it starts the next time.
procedure ClearFonts;
var
  I: Integer;
  Aside: String;
begin
  for I := 0 to GetArrayLength(FontFiles) - 1 do
  begin
    if FontFiles[I] <> '' then ForgetFont(FontNames[I], FontFiles[I]);
    if (FontFiles[I] <> '') and FileExists(FontFiles[I]) and not DeleteFile(FontFiles[I]) then
    begin
      Aside := GenerateUniqueName(GetTempDir, '.sme-font');
      if RenameFile(FontFiles[I], Aside) then
        try
          RestartReplace(Aside, '');
        except
          Log('It stays: ' + Aside);
        end;
    end;
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then
  begin
    if not UninstallSilent and DirExists(SettingsFolder) then  // silently they are kept
      if TaskDialogMsgBox('Delete your settings as well?', 'If you keep them, they are there when you install the program again.',
          mbConfirmation, MB_YESNO, ['&Keep', '&Delete'], 0) = IDNO then
        DelTree(SettingsFolder, True, True, True);
    GiveUp('.md');
    GiveUp('.markdown');
    FindFonts;
  end;
  if CurUninstallStep = usPostUninstall then ClearFonts;
end;

procedure CurPageChanged(CurPageID: Integer);
begin
  if (CurPageID = wpReady) and (Installed <> '') then
  begin
    WizardForm.PageNameLabel.Caption := 'Ready to update';
    if Installed = '{#Version}' then
      WizardForm.PageDescriptionLabel.Caption := 'Version {#Version} is already here and will be installed again.'
    else
      WizardForm.PageDescriptionLabel.Caption := 'From version ' + Installed + ' to {#Version}.';
    WizardForm.ReadyLabel.Caption := 'Click Update to go on. Windows that are still open will be closed, but not while they have text that is not saved.';
    WizardForm.NextButton.Caption := '&Update';
  end;
end;
