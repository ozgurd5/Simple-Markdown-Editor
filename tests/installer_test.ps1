# Installs, updates and removes the program, silently and by its windows, also while it is open and has changes that
# are not saved. It removes what it installed, and refuses to start when the program is installed already.
# Usage: installer_test.ps1 -Old <setup of an older version> -New <setup> [-OneUser]        (as administrator)
# An older setup for the test: ISCC.exe /DVersion=0.0.9 /O<folder> installer\setup.iss
# With -OneUser it needs no administrator, but both setups have to be made with /DPrivileges=lowest as well.
param([Parameter(Mandatory)]$Old, [Parameter(Mandatory)]$New, [switch]$OneUser)
$ErrorActionPreference = 'Stop'
$begun = Get-Date
$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole('Administrators')
if ($admin -eq [bool]$OneUser) { throw 'Run it as administrator, or with -OneUser without being one.' }
$Old, $New = (Resolve-Path $Old).Path, (Resolve-Path $New).Path
$hive, $programs, $menuFolder = if ($OneUser) { 'HKCU:', "$env:LOCALAPPDATA\Programs", 'Programs' } else { 'HKLM:', $env:ProgramFiles, 'CommonPrograms' }
$name, $exe = 'Simple Markdown Editor', 'SimpleMarkdownEditor.exe'
$usual = Join-Path $programs $name
$menu = Join-Path ([Environment]::GetFolderPath($menuFolder)) "$name.lnk"
$desktop = Join-Path ([Environment]::GetFolderPath($(if ($OneUser) { 'Desktop' } else { 'CommonDesktopDirectory' }))) "$name.lnk"
$settings = Join-Path $env:APPDATA $name
$newVersion = (Get-Item $New).VersionInfo.ProductVersion.Trim()
$oldVersion = (Get-Item $Old).VersionInfo.ProductVersion.Trim()

$script:failures = 0
function Test-That($what, $ok) {
    if ($ok) { "  ok   $what" } else { "  FAIL $what"; $script:failures++ }
}
function Wait-Until([scriptblock]$test, $seconds = 10) {
    for ($end = (Get-Date).AddSeconds($seconds); (Get-Date) -lt $end; Start-Sleep -Milliseconds 50) { if (& $test) { return $true } }
    [bool](& $test)
}
function Get-Entries { @(Get-ChildItem "$hive\Software\Microsoft\Windows\CurrentVersion\Uninstall" | Where-Object { $_.PSChildName -eq '{445C2E10-AA4A-41B8-B39C-2DF20D203453}_is1' }) }
function Get-Version { (Get-Entries | Select-Object -First 1).GetValue('DisplayVersion') }
function Invoke-Setup($file, $more) {
    $p = Start-Process $file -ArgumentList (@('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART') + @($more | Where-Object { $_ })) -PassThru -Wait
    $p.ExitCode
}
function Get-Files { "$(Get-ChildItem $usual -Recurse -File | Sort-Object FullName | ForEach-Object { "$($_.FullName) $($_.Length) $($_.LastWriteTimeUtc.Ticks)" })" }
function Get-Remover { (Get-Entries)[0].GetValue('UninstallString').Trim('"') }
function Get-Choices {  # what Windows opens these files with: nothing here may change that
    foreach ($e in '.md', '.markdown') { (Get-ItemProperty "HKCU:\Software\Microsoft\Windows\CurrentVersion\Explorer\FileExts\$e\UserChoice" -ErrorAction SilentlyContinue).ProgId }
}
function Get-Opener($extension) { $k = Get-Item "$hive\Software\Classes\$extension" -ErrorAction SilentlyContinue; if ($k) { $k.GetValue('') } }
$fontsKey = "$hive\Software\Microsoft\Windows NT\CurrentVersion\Fonts"
$fontsFolder = if ($OneUser) { "$env:LOCALAPPDATA\Microsoft\Windows\Fonts" } else { "$env:SystemRoot\Fonts" }
$fontFiles = @(Get-ChildItem (Join-Path $PSScriptRoot '..\third_party\fonts\*.ttf') | ForEach-Object Name)
if ($fontFiles.Count -ne 4) { throw 'The font is not in third_party.' }
function Get-Fonts {  # ours that Windows has, by file and by name
    $fontFiles | Where-Object { Test-Path "$fontsFolder\$_" }
    $k = Get-Item $fontsKey -ErrorAction SilentlyContinue
    if ($k) { $k.GetValueNames() | Where-Object { (Split-Path $k.GetValue($_) -Leaf) -in $fontFiles } }
}
function Get-Traces {  # everything that removing it has to take away again
    foreach ($k in 'Software\SimpleMarkdownEditor', 'Software\Classes\SimpleMarkdownEditor.Markdown') { if (Test-Path "$hive\$k") { $k } }
    foreach ($e in '.md', '.markdown') {
        $k = Get-Item "$hive\Software\Classes\$e\OpenWithProgids" -ErrorAction SilentlyContinue
        if ($k -and $k.GetValueNames() -contains 'SimpleMarkdownEditor.Markdown') { $k.Name }
        if ((Get-Opener $e) -eq 'SimpleMarkdownEditor.Markdown') { "$e opens with it" }
        if (-not $OneUser -and $script:hadNoMd -and (Test-Path "$hive\Software\Classes\$e")) { "$hive\Software\Classes\$e" }
    }
    $k = Get-Item "$hive\Software\RegisteredApplications" -ErrorAction SilentlyContinue
    if ($k -and $k.GetValueNames() -contains $name) { $k.Name }
    foreach ($f in $usual, $menu, $desktop) { if (Test-Path $f) { $f } }
    Get-Fonts
}
$script:hadNoMd = -not (Test-Path "$hive\Software\Classes\.md") -and -not (Test-Path "$hive\Software\Classes\.markdown")
if (Get-Entries) { throw "$name is installed here already: this test would remove it." }
if (Get-Traces) { throw "Something of $name is here already: $(Get-Traces)" }
if (Test-Path $settings) { throw "$settings exists already: this test would remove it." }
$choices = "$(Get-Choices)"
$openers = "$(Get-Opener '.md')$(Get-Opener '.markdown')"  # of other programs: they stay

Add-Type @'
using System; using System.Collections.Generic; using System.Runtime.InteropServices; using System.Text;
public static class Windows {
    delegate bool Each(IntPtr w, IntPtr p);
    [DllImport("user32")] static extern bool EnumWindows(Each e, IntPtr p);
    [DllImport("user32")] static extern bool EnumChildWindows(IntPtr w, Each e, IntPtr p);
    [DllImport("user32")] static extern bool IsWindowVisible(IntPtr w);
    [DllImport("user32", CharSet = CharSet.Unicode)] static extern int GetClassName(IntPtr w, StringBuilder s, int n);
    [DllImport("user32", CharSet = CharSet.Unicode)] static extern IntPtr SendMessageTimeout(IntPtr w, uint m, IntPtr a, StringBuilder s, uint f, uint t, out IntPtr r);
    [DllImport("user32")] public static extern bool PostMessage(IntPtr w, uint m, IntPtr a, IntPtr b);
    public static string Text(IntPtr w) { var s = new StringBuilder(1000); IntPtr r; SendMessageTimeout(w, 0x0D, (IntPtr)1000, s, 2, 500, out r); return s.ToString(); }
    static string Class(IntPtr w) { var s = new StringBuilder(100); GetClassName(w, s, 100); return s.ToString(); }
    public static List<IntPtr> Children(IntPtr w) { var l = new List<IntPtr>(); if (w == IntPtr.Zero) return l; /* or it would be every window there is */ EnumChildWindows(w, (c, p) => { if (IsWindowVisible(c)) l.Add(c); return true; }, IntPtr.Zero); return l; }
    public static string All(IntPtr w) { var l = new List<string>(); foreach (var c in Children(w)) { var t = Text(c); if (t != "") l.Add(t); } return string.Join(" | ", l.ToArray()); }
    public static IntPtr Child(IntPtr w, string type) { foreach (var c in Children(w)) if (Class(c) == type) return c; return IntPtr.Zero; }
    public static List<IntPtr> Of(string type, string title) { var l = new List<IntPtr>(); EnumWindows((w, p) => { if (IsWindowVisible(w) && Class(w) == type && Text(w).Contains(title)) l.Add(w); return true; }, IntPtr.Zero); return l; }
}
'@
function Wait-Window($type, $pattern, $seconds = 20, $title = 'Simple Markdown Editor') {
    for ($end = (Get-Date).AddSeconds($seconds); (Get-Date) -lt $end; Start-Sleep -Milliseconds 100) {
        foreach ($w in [Windows]::Of($type, $title)) { if ([Windows]::All($w) -match $pattern) { return $w } }
    }
    [IntPtr]::Zero
}
function Push-Button($window, $pattern) {
    foreach ($c in [Windows]::Children($window)) { if ([Windows]::Text($c) -match $pattern) { [void][Windows]::PostMessage($c, 0xF5, 0, 0); return } }
}

function Switch-Box($window, $index) {  # ticks a box in a list of them, or takes the tick away
    $list = [Windows]::Child($window, 'TNewCheckListBox')
    foreach ($m in @(0x186, $index, 0), @(0x100, 0x20, 0), @(0x101, 0x20, 0)) { [void][Windows]::PostMessage($list, $m[0], $m[1], $m[2]) }
    Start-Sleep -Milliseconds 300
}

$started = @()
$work = Join-Path $env:TEMP ('sme test ' + [guid]::NewGuid().ToString('N').Substring(0, 6))
[void](New-Item -ItemType Directory $work)
$document = "$work\a file.md"
[IO.File]::WriteAllText($document, "# One`n")
function Start-Remover {
    # Of the windows with buttons of our own only the buttons can be read, not what they ask.
    $p = Start-Process (Get-Remover) -PassThru
    $script:started += $p
    Wait-Window '#32770' 'Try again|completely remove' 20 'Uninstall'
}
function Open-Document($folder) {
    # Through the shell, so that the program runs without administrator rights, as it does for people.
    $shortcut = (New-Object -ComObject WScript.Shell).CreateShortcut("$work\open.lnk")
    $shortcut.TargetPath = "$folder\$exe"
    $shortcut.Arguments = "`"$document`""
    $shortcut.Save()
    explorer.exe $shortcut.FullName
    if (-not (Wait-Until { [Windows]::Of('SimpleMarkdownEditor', 'a file.md').Count })) { throw 'The program did not open.' }
    $script:window = [Windows]::Of('SimpleMarkdownEditor', 'a file.md')[0]
    $p = Get-Process SimpleMarkdownEditor | Where-Object { $_.Path -like "$folder\*" -and $_.MainWindowTitle -like '*a file.md*' }
    $script:started += $p
    $p
}
function Send-Command($command) { [void][Windows]::PostMessage($window, 0x111, $command, 0) }
function Test-Changed { [Windows]::Text($window)[0] -eq [char]0x25CF }
function Write-Letter {
    Send-Command 104  # Write
    [void](Wait-Until { [Windows]::Child($window, 'Scintilla') -ne [IntPtr]::Zero })
    [void][Windows]::PostMessage([Windows]::Child($window, 'Scintilla'), 0x102, [int][char]'X', 0)
    [void](Wait-Until { Test-Changed })
}

try {
    # --- Silently
    $folder = Join-Path $work 'the program'
    Test-That 'the new version installs' ((Invoke-Setup $New) -eq 0)
    Test-That "it is in $programs" ((Test-Path "$usual\$exe") -and (Test-Path "$usual\LICENSE") -and (Test-Path "$usual\LICENSE-Scintilla.txt") -and (Test-Path "$usual\fonts\JetBrainsMonoNL-Regular.ttf") -and (Test-Path "$usual\LICENSE-md4c.txt"))
    Test-That 'its fonts are in Windows' (@(Get-Fonts).Count -eq 8)
    Test-That 'removing it works' ((Invoke-Setup (Get-Remover)) -eq 0)
    Test-That 'removing it leaves nothing' (Wait-Until { -not (Get-Entries) -and -not (Get-Traces) })

    # Fonts that somebody holds open while the program is removed stay in their place: the next setup takes them back.
    [void](Invoke-Setup $New)
    $held = 'Regular', 'Bold' | ForEach-Object { [IO.File]::Open("$fontsFolder\JetBrainsMonoNL-$_.ttf", 'Open', 'Read', 'Read') }
    [void](Invoke-Setup (Get-Remover))
    $left = @(Get-Fonts).Count
    $held | ForEach-Object { $_.Close() }
    [void](Invoke-Setup $New)
    Test-That 'fonts that could not be removed belong to it again' ($left -eq 2 -and @(Get-Fonts).Count -eq 8)
    [void](Invoke-Setup (Get-Remover))
    Test-That 'and go with it the next time' (Wait-Until { -not (Get-Entries) -and -not (Get-Traces) })

    # A font of the user's own with the name of ours: it stays what it was.
    New-Item -ItemType Directory -Force $fontsFolder | Out-Null
    if (-not (Test-Path $fontsKey)) { New-Item $fontsKey | Out-Null }
    Set-ItemProperty $fontsKey 'JetBrains Mono NL Bold (TrueType)' "$fontsFolder\my own.ttf"
    [void](Invoke-Setup $New)
    $kept = @(Get-Fonts).Count -eq 6 -and (Get-Item $fontsKey).GetValue('JetBrains Mono NL Bold (TrueType)') -like '*my own.ttf'
    [void](Invoke-Setup (Get-Remover))
    Test-That "a font of the user's own stays, also when the program goes" ($kept -and (Get-Item $fontsKey).GetValue('JetBrains Mono NL Bold (TrueType)') -like '*my own.ttf' -and (Wait-Until { -not (Get-Entries) -and -not (Get-Traces) }))
    Remove-ItemProperty $fontsKey 'JetBrains Mono NL Bold (TrueType)'

    Test-That 'the old version installs into another folder' ((Invoke-Setup $Old "/DIR=`"$folder`"") -eq 0 -and (Get-Version) -eq $oldVersion)
    Test-That 'it is in the start menu' (Test-Path $menu)
    $program = Open-Document $folder
    Write-Letter
    Test-That 'the program is open, with a change that is not saved' (Test-Changed)

    $code = Invoke-Setup $New
    Test-That "the update gives way to the change (exit code $code)" ($code -ne 0 -and -not $program.HasExited -and (Test-Changed))
    Test-That 'the old version stays whole' ((Get-Version) -eq $oldVersion -and (Get-Entries).Count -eq 1 -and (Test-Path "$folder\$exe") -and (Test-Path "$folder\LICENSE-md4c.txt") -and (Test-Path $menu))
    $code = Invoke-Setup (Get-Remover)
    Test-That "so does removing it (exit code $code)" ($code -ne 0 -and -not $program.HasExited -and (Get-Entries).Count -eq 1 -and (Test-Path "$folder\LICENSE-md4c.txt") -and (Test-Path $menu))

    Send-Command 101  # Save
    [void](Wait-Until { -not (Test-Changed) })
    Test-That 'once it is saved, the update installs over the open program' ((Invoke-Setup $New) -eq 0)
    Test-That 'the open program was closed and has kept text and settings' ($program.WaitForExit(5000) -and [IO.File]::ReadAllText($document) -eq "X# One`n" -and (Select-String 'mode = write' "$settings\settings.ini" -Quiet))
    Test-That 'there is one installation, in its folder, of the new version' ((Get-Entries).Count -eq 1 -and (Get-Version) -eq $newVersion -and (Get-Entries)[0].GetValue('InstallLocation').TrimEnd('\') -eq $folder)

    if (-not $openers) { Test-That 'it opens the files nobody has chosen a program for' ((Get-Opener '.md') -eq 'SimpleMarkdownEditor.Markdown' -and (Get-Opener '.markdown') -eq 'SimpleMarkdownEditor.Markdown') }
    # Open a file the way Windows does: by the registered command.
    $id = (Get-ItemProperty "$hive\Software\SimpleMarkdownEditor\Capabilities\FileAssociations").'.markdown'
    Test-That 'Windows knows it for Markdown files' ((Get-Item "$hive\Software\Classes\.md\OpenWithProgids").GetValueNames() -contains $id -and (Get-Item "$hive\Software\Classes\.markdown\OpenWithProgids").GetValueNames() -contains $id)
    Test-That 'it is in the list of default apps' ((Get-Item "$hive\Software\RegisteredApplications").GetValue($name) -eq 'Software\SimpleMarkdownEditor\Capabilities')
    $command = (Get-Item "$hive\Software\Classes\$id\shell\open\command").GetValue('').Replace('%1', $document)
    $file, $rest = $command -split '(?<=\.exe") ', 2
    $program = Start-Process $file.Trim('"') -ArgumentList $rest -PassThru; $started += $program
    Test-That 'the registered command opens the file' (Wait-Until { [Windows]::Of('SimpleMarkdownEditor', 'a file.md').Count })
    # The file is gone and its text is only in the window: that is no change, and lost all the same.
    Remove-Item $document
    $code = Invoke-Setup $New
    Test-That "the update leaves a window alone whose file is gone (exit code $code)" ($code -ne 0 -and -not $program.HasExited)
    [IO.File]::WriteAllText($document, "X# One`n")
    [void]$program.CloseMainWindow(); [void]$program.WaitForExit(3000)
    Test-That 'removing it works silently and keeps the settings' ((Invoke-Setup (Get-Remover)) -eq 0 -and (Wait-Until { -not (Get-Entries) -and -not (Get-Traces) -and -not (Test-Path $folder) }) -and (Test-Path "$settings\settings.ini"))
    Remove-Item -Recurse $settings

    if (-not (Get-Opener '.markdown')) {
        $key = "$hive\Software\Classes\.markdown"; $wasThere = Test-Path $key
        if (-not $wasThere) { [void](New-Item $key) }
        Set-Item $key 'Another.Program'
        [void](Invoke-Setup $New)
        $during = Get-Opener '.markdown'
        [void](Invoke-Setup (Get-Remover))
        Test-That "it leaves another program's files to that program" ($during -eq 'Another.Program' -and (Get-Opener '.markdown') -eq 'Another.Program')
        if ($wasThere) { $k = [Microsoft.Win32.Registry]::$(if ($OneUser) { 'CurrentUser' } else { 'LocalMachine' }).OpenSubKey('Software\Classes\.markdown', $true); $k.DeleteValue('', $false); $k.Close() }
        else { Remove-Item $key -Recurse }
    }

    # --- By its windows, answered as a person would
    $setup = Start-Process $New -PassThru; $started += $setup
    $wizard = Wait-Window 'TWizardForm' '&Next|&Install'
    Test-That 'setup asks for no language' ($wizard -ne [IntPtr]::Zero)
    Push-Button $wizard '^Cancel$'
    $question = Wait-Window '#32770' '&Yes' 20 'Exit Setup'
    Push-Button $question '^&Yes$'
    Test-That 'Cancel ends it' ($setup.WaitForExit(10000) -and -not (Get-Entries))

    # The first time, page by page, with an icon on the desktop, and the program opened from the last page.
    $setup = Start-Process $New -PassThru; $started += $setup
    for ($pages = 0; $pages -lt 6; ++$pages) {
        $wizard = Wait-Window 'TWizardForm' '&Next|&Install'
        $here = [Windows]::All($wizard)
        "       $here"
        if ($here -match 'Additional Tasks') { Switch-Box $wizard 0 }
        Push-Button $wizard '^&(Next|Install)$'
        if ($here -match '&Install') { break }
        [void](Wait-Until { [Windows]::All($wizard) -ne $here })
    }
    $done = Wait-Window 'TWizardForm' '&Finish' 60
    "       $([Windows]::All($done))"
    Test-That 'the icon on the desktop is there when it is asked for' (Test-Path $desktop)
    Switch-Box $done 0  # open the program
    Switch-Box $done 1  # not Windows' list of default apps
    Push-Button $done '^&Finish$'
    Test-That 'the last page opens the program' (Wait-Until { [Windows]::Of('SimpleMarkdownEditor', 'Untitled').Count })
    $program = Get-Process SimpleMarkdownEditor | Where-Object { $_.Path -like "$usual\*" }; $started += $program
    [void]$setup.WaitForExit(5000)
    foreach ($w in [Windows]::Of('SimpleMarkdownEditor', 'Untitled')) { [void][Windows]::PostMessage($w, 0x10, 0, 0) }
    [void](Wait-Until { -not (Get-Process SimpleMarkdownEditor -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$usual\*" }) })
    Test-That 'the icon goes with the program' ((Invoke-Setup (Get-Remover)) -eq 0 -and (Wait-Until { -not (Get-Entries) -and -not (Get-Traces) }))
    if (Test-Path $settings) { Remove-Item -Recurse $settings }

    # An update while two windows are open, one of them with a change that is not saved.
    [void](Invoke-Setup $Old)
    $before = Get-Files
    $clean = Start-Process "$usual\$exe" -PassThru; $started += $clean
    [void](Wait-Until { [Windows]::Of('SimpleMarkdownEditor', 'Untitled').Count })
    $program = Open-Document $usual
    Write-Letter
    $setup = Start-Process $New -PassThru; $started += $setup
    $wizard = Wait-Window 'TWizardForm' 'Ready to update'
    Push-Button $wizard '^&Update$'
    $question = Wait-Window '#32770' 'still open' 20 'Setup'
    "       $([Windows]::All($question))"
    Test-That 'the update closes what it can and asks about the rest' ($question -ne [IntPtr]::Zero -and $clean.WaitForExit(3000) -and -not $program.HasExited -and (Test-Changed))
    Push-Button $question '^&?Retry$'
    [void](Wait-Until { [Windows]::All($question) -eq '' })
    $question = Wait-Window '#32770' 'still open' 20 'Setup'
    Test-That 'Retry asks again while the change is there' ($question -ne [IntPtr]::Zero -and (Test-Changed))
    Push-Button $question '^&?Cancel$'
    $page = Wait-Window 'TWizardForm' 'still open'
    "       $([Windows]::All($page))"
    Test-That 'Cancel leaves everything as it was' ($page -ne [IntPtr]::Zero -and (Get-Version) -eq $oldVersion -and $before -and (Get-Files) -eq $before -and (Test-Path $menu) -and (Test-Changed) -and -not $program.HasExited)
    Push-Button $page '^Cancel$'
    [void](Wait-Until { $setup.HasExited -or [Windows]::Of('#32770', 'Exit Setup').Count })
    if (-not $setup.HasExited) { Push-Button ([Windows]::Of('#32770', 'Exit Setup')[0]) '^&?Yes$' }
    Test-That 'and Setup ends quietly' ($setup.WaitForExit(5000))
    $program.Kill(); [void]$program.WaitForExit(3000)
    Test-That 'it can still be removed' ((Invoke-Setup (Get-Remover)) -eq 0 -and (Wait-Until { -not (Get-Entries) -and -not (Get-Traces) }))
    if (Test-Path $settings) { Remove-Item -Recurse $settings }

    # Updated, then removed while it is open: once the settings are kept, once they go too.
    foreach ($case in @{ answer = '^&Keep$'; keeps = $true }, @{ answer = '^&Delete$'; keeps = $false }) {
        $l = if ($case.keeps) { 'keeping' } else { 'deleting' }
        [void](Invoke-Setup $Old)
        $setup = Start-Process $New -PassThru; $started += $setup
        $wizard = Wait-Window 'TWizardForm' "From version $([regex]::Escape($oldVersion))"
        "       $([Windows]::All($wizard))"
        Test-That "${l}: the update says what it does" ($wizard -ne [IntPtr]::Zero)
        Push-Button $wizard '^&Update$'
        $done = Wait-Window 'TWizardForm' '&Finish' 60
        "       $([Windows]::All($done))"
        Test-That "${l}: it finishes" ($done -ne [IntPtr]::Zero)
        Push-Button $done '^&Finish$'
        Test-That "${l}: it is the new version" ($setup.WaitForExit(10000) -and (Get-Version) -eq $newVersion -and (Test-Path "$usual\fonts\JetBrainsMonoNL-Regular.ttf"))

        $program = Open-Document $usual
        $open = Start-Remover
        "       $([Windows]::All($open))"
        Test-That "${l}: removing it says that the program is open" ([Windows]::All($open) -match 'Try again')
        [void][Windows]::PostMessage($window, 0x10, 0, 0); [void]$program.WaitForExit(3000)
        Push-Button $open '^&Try again$'
        $sure = Wait-Window '#32770' 'completely remove' 20 'Uninstall'
        "       $([Windows]::All($sure))"
        Push-Button $sure '^&?No$'
        Test-That "${l}: No keeps the program" ($started[-1].WaitForExit(5000) -and (Get-Entries).Count -eq 1 -and (Test-Path "$usual\$exe"))

        $sure = Start-Remover
        Push-Button $sure '^&?Yes$'
        $ask = Wait-Window '#32770' 'Keep.*Delete' 20 'Uninstall'
        "       $([Windows]::All($ask))"
        Test-That "${l}: it asks about the settings" ($ask -ne [IntPtr]::Zero)
        Push-Button $ask $case.answer
        $end = Wait-Window '#32770' 'successfully removed' 30 'Uninstall'
        "       $([Windows]::All($end))"
        Test-That "${l}: it says when it is done" ($end -ne [IntPtr]::Zero)
        Push-Button $end '^OK$'
        Test-That "${l}: the program is gone" (Wait-Until { -not (Get-Entries) -and -not (Get-Traces) })
        Test-That "${l}: the settings are $(if ($case.keeps) { 'kept' } else { 'deleted' })" ((Test-Path "$settings\settings.ini") -eq $case.keeps -and (Test-Path $settings) -eq $case.keeps)
        if (Test-Path $settings) { Remove-Item -Recurse $settings }
    }
    Test-That 'what Windows opens Markdown files with is as it was' ("$(Get-Choices)" -eq $choices -and "$(Get-Opener '.md')$(Get-Opener '.markdown')" -eq $openers)
} catch {
    "  FAIL $_ (line $($_.InvocationInfo.ScriptLineNumber))"; $script:failures++
} finally {
    foreach ($p in $started) { if ($p -and -not $p.HasExited) { "still open: $($p.ProcessName)"; taskkill /T /F /PID $p.Id } }
    foreach ($entry in Get-Entries) { [void](Invoke-Setup $entry.GetValue('UninstallString').Trim('"')) }
    [void](Wait-Until { -not (Test-Path "$work\the program") } 5)
    foreach ($f in $settings, $work) { if (Test-Path $f) { Remove-Item -Recurse -Force $f } }
    # Fonts that were still in use when they were removed; without an administrator Windows does not delete them by itself.
    Get-ChildItem "$([IO.Path]::GetTempPath())*.sme-font" | Where-Object { $_ -and $_.CreationTime -gt $begun } | Remove-Item -ErrorAction SilentlyContinue
}
"$script:failures failure(s)"
exit $script:failures
