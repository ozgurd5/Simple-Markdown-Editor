# Simple Markdown Editor

<img src="assets/icon.png" width="96" align="right" alt="">

A small, fast editor for Markdown files on Windows, as good for only reading them. The first time it opens a file in the preview;
`Ctrl+1` takes you to the text, `Ctrl+2` shows both side by side, and it remembers which one you used last.

![Both sides at once](docs/screenshot.png)

- **Opens at once.** The window appears with its first picture already in it, and is gone as soon as you close it.
- **Light.** A program of 1.6 MB and its font, with no browser inside. While it waits it does nothing but look at your file once a
  second.
- **Three ways to look at a file.** *Write* shows the text, *Preview* shows how it looks and changes nothing but the
  boxes of tasks you click, *Side by side* shows both; they scroll together and the preview follows what you type.
- **Made for people who write code.** Everything is in JetBrains Mono, which comes with it, and code has colors in about thirty
  languages.
- **Careful with your files.** It never writes a file by itself, tells you when another program changed it, and keeps its
  encoding and line ends.
- **Nothing to set up.** Light or dark, as Windows is, and it remembers how you left it.

## Installing

Download `SimpleMarkdownEditor-<version>-setup.exe` from the [latest release](../../releases/latest) and run it. It needs 64-bit
Windows 10 or 11 and installs into *Program Files*, for everyone on the computer, so Windows asks for an administrator's
consent. The setup is not signed, so Windows may warn about an unknown publisher; *More info > Run anyway* goes on.

- **To update**, run a newer setup. It finds the installed program and replaces it in place. It closes windows that are still
  open, but never one with changes that are not saved, or whose file is gone: then it asks you to save first, and changes nothing
  until you did.
- **To remove it**, use Windows' settings like for any other program. It asks whether what it remembered
  for you should go too; that of other people on the computer stays. Your Markdown files are never touched.
- **Its font** goes into Windows as well, so your other programs can use it, and leaves with the program. One that was there
  before stays as it is. A font still in use when you remove the program is deleted when Windows starts the next time; one that
  another program keeps open stays, and belongs to this one again once you install it.

You can do without installing as well: `SimpleMarkdownEditor.exe` runs from any folder. It takes its font from the folder `fonts`
beside it when Windows does not have it; without the folder it uses Consolas.

**To open Markdown files with a double click**: where no program is chosen for them yet, this one opens them once it is
installed. If another one is, only you can change that, as Windows allows no setup to do it: right-click such a file, choose
*Open with > Choose another app*, pick *Simple Markdown Editor* and tick *Always use this app*. The setup also offers to open
Windows' page of default apps at its end, where the same can be done.

## Keys

Every job has one key, and the keys are fixed.

| Key | What it does |
|---|---|
| `Ctrl+1` / `Ctrl+2` / `Ctrl+3` | Write / side by side / preview |
| `F5` | Read the file from disk again |
| `Ctrl+S` / `Ctrl+Shift+S` | Save / save as |
| `Ctrl+O` | Open a file. You can also drop one on the window, or click the preview while the window is empty |
| `Ctrl+Shift+E` | Show the open file in its folder |
| `Ctrl+F` | Find; in its field `Enter` goes to the next place, `Shift+Enter` to the previous one, and `Esc` closes it |
| `Ctrl+G` | Opens and closes the headings, at the right side of the window |
| `Ctrl+B` / `Ctrl+I` | Bold / italic, for what is selected or the word at the caret; again takes it away |
| `Ctrl+K` | Makes a link of it; the caret goes to the part that is missing |
| `Enter` | In a list: the next item gets its sign, number or box. In an empty item: the list ends. `Shift+Enter` is a plain new line |
| `Alt+←` / `Alt+→` | Back / forward through the files that links led to |
| `Ctrl++` / `Ctrl+-` / `Ctrl+0` | Larger / smaller / normal size; `Ctrl` and the wheel do it too |
| `F1` | Opens and closes the list of features |

Copying, cutting, pasting, selecting all, undoing and doing again have the keys they have everywhere: `Ctrl+C`, `Ctrl+X`, `Ctrl+V`,
`Ctrl+A`, `Ctrl+Z` and `Ctrl+Y`. When another program does not let go of the clipboard, copying says so, and what you wanted to cut
stays where it is.

Held down a key does its work once; only the size, finding and going back or forward go on. A key with `Ctrl` that has nothing to
do writes nothing into the text.

The *i* at the right end of the bar, or `F1`, opens the list of everything the program can do, with its keys. The menu behind `...`
has most of these commands too, and the last ten files; the last line of those clears them. Rest the mouse on a button to see its
name and its key.

![The features](docs/features.png)

## Headings

They stay beside the text until you close them, and the one you are at is marked: that of the caret, or that at the top of the
preview; side by side it is the one you moved last. A click goes to a heading. After `Ctrl+G` the keyboard is with them: the arrows,
`Page Up`, `Page Down`, `Home` and `End` choose one, `Enter` goes there and `Esc` goes back to the text. Rest the mouse on a heading
that is cut to see it whole.

## Save and Refresh

Both can only be pressed when they have something to do. While its window is in front the program looks at the file once a
second (not on a network drive), and always when the window comes to the front or you use one of the two.

- **Refresh** wakes up, in orange, when the content on disk is another one than you opened. With changes of your own that are not
  saved it asks first, and Undo brings them back. A file that was only touched, or is the same again, does not count. Its key
  reads the pictures again even when the text is the same.
- **Save** wakes up when you changed something, and when the file is gone from the disk: then your text is nowhere else, and closing
  the window or opening another file asks first, as it does with changes that are not saved.
- When the file gets another name, or another place on the same drive, the program goes on with it there: nothing is asked, and
  *Save* writes no second one. In the Recycle Bin it is gone.
- When both sides changed, *Save* asks: write over it (what changed on disk is lost), take the one on disk, or leave everything as
  it is.
- What there is to say stands beside *Refresh*. In a narrow window it gets a line of its own below the bar, or a small note there.
- When a file is not there or cannot be opened, the window says so, with its name: an empty one in the middle of the preview, any
  other one beside *Refresh*. The file that was open stays open.
- When saving goes wrong (no permission, a full disk, a file another program holds) it says so, and your text stays in the
  window, so that you can try another place with *Save as*.

## Tasks

A click on the box of a task ticks it, in the preview alone too. It writes the `x` into the text as if you had typed it: the
title shows that there is something to save, `Ctrl+S` saves it and `Ctrl+Z` takes it back.

## What the preview shows

Everything in CommonMark and what GitHub adds: tables, task lists, strikethrough, footnotes, notes and warnings, bare web
addresses. Settings between `---` lines at the top appear as they are.

- Of HTML it knows the tags people use in Markdown, such as `<br>`, `<img>`, `<kbd>` and `<details>`, which is always open.
  Tags it does not know stay visible as text.
- Pictures come from this computer only, and stand upright when the camera wrote down how it was held. One from the web appears
  as its description, and so do SVG pictures.
- Code has colors when its fence names the language, as in ` ```cpp `. They come from words, strings, numbers and comments, not
  from the grammar, and a block of more than a million letters stays plain. Known are C, C++, C#, Java, Kotlin, JavaScript,
  TypeScript, JSON, Python, Bash, PowerShell, batch files, Go, Rust, Swift, PHP, Ruby, Lua, SQL, R, CMake, YAML, TOML, INI,
  HTML, XML, CSS, diff and some of their relatives.
- Mermaid diagrams and mathematics appear as their source.
- Of a table with more than 128 columns it shows the first 128, and a picture of more than 100 megapixels appears as its
  description. The text itself is always whole.
- Files over 64 MB are not opened, nor are files that are not text; it says so.
- A click on a link opens web addresses in the browser and Markdown files here. Any other file is only shown in its folder: a
  document cannot start a program. A link within a file, such as `#installing`, leads to the heading of that name, also to one
  written in HTML, or to a place named with `id` or `<a name>`; `#` and `#top` lead to the beginning. When there is no such place or
  file, or the link is of a kind that is not opened here, the window says so.

## What it remembers

There is nothing to set. The program remembers by itself how you left it:

- the way to look at a file: write, side by side or preview;
- the line between the two sides, which you can drag;
- whether the headings are open;
- the size of the text, from 5 to 31 points;
- the size and place of the window, and whether it is maximized;
- the last ten files.

All of it is written within a third of a second, and the window's place when it closes. It is kept in
`%APPDATA%\Simple Markdown Editor\settings.ini`, a small text file of your own that updates leave alone. Delete it to start afresh.
When it cannot be read, is saved as UTF-16 or has more than 1 MB, the program starts as if it were new and leaves the file as it is.
When another program is using it, Simple Markdown Editor tries again for a third of a second.

## Not there

No settings: no other font, colors, keys or languages; it speaks English. No replacing, no full screen. No tabs: every file has a
window of its own. No stepping to the next file of a folder. No export to HTML or PDF, no spelling, no diagrams or mathematics
drawn, and nothing is ever fetched from the web.

## Building

You need Windows 10 or 11 (64-bit) and Visual Studio 2022 with *Desktop development with C++*.

```powershell
powershell -ExecutionPolicy Bypass -File scripts\get_libraries.ps1   # once: Scintilla, md4c and the font, about 3 MB
.\build.cmd
```

The program ends up in `dist\SimpleMarkdownEditor`, with its font and the licences.

`installer\build.cmd` builds the program and then the setup, `dist\SimpleMarkdownEditor-<version>-setup.exe`. It needs
[Inno Setup 7](https://jrsoftware.org/isdl.php). The version number is at the top of `src/app.rc`.

## How it works

- `src/preview.cpp` draws the preview. It uses DirectWrite for the letters and GDI for the rest, and never wakes the graphics
  card, which would make the start longer. Only the blocks in view are laid out; the heights of the others are found out
  afterwards, a little at a time.
- `src/markdown.cpp` turns what [md4c](https://github.com/mity/md4c) reads into blocks, each with its line in the source, by
  which the two sides scroll together.
- `src/editor.cpp` sets up [Scintilla](https://www.scintilla.org) for writing, and `src/highlight.cpp` colors the source. In
  the preview alone there is no editor at all; it is made when it is first needed.
- `src/fonts.cpp` finds the font. Windows keeps the drawn letters of the fonts it has, so the setup puts ours there; when Windows
  lacks it, or has it without its bold or slanted letters, it is read from the folder beside the program, and its letters are
  shaped while the window is being made. `src/code.cpp` colors the code of the preview, and `src/format.cpp` is what the keys for
  writing do to a text.
- `src/keys.cpp` has the one table of the keys. The tooltips, the menu, the empty window and the list of features all take them
  from there.
- `src/document.cpp` reads and writes files. A file is only accepted as text when writing it back would give the same bytes.
- `src/main.cpp` is the window and everything that asks questions. `src/settings.cpp` keeps what it remembers, `src/features.h`
  is the list of features and `src/features_window.cpp` its window, `src/headings_panel.cpp` the headings
  at the side, and `src/tip.cpp` the small notes below the buttons. While only the text is shown its headings are read on a thread
  of their own, a third of a second after the last change.
- `installer/setup.iss` is the setup and the removal. It asks open windows to close the way Windows does (`WM_QUERYENDSESSION`),
  and the program answers no while it has text that is not saved.

## Tests

They need Python on the `PATH`. The ones that open windows do it on a desktop of their own that is never on screen
(`tests/hidden.py`), so you can go on working. With `SME_SHOW=1` they stay on the screen. Only `a_document_starts_no_program`
needs that: it shows a folder in Explorer. A test that cannot run the one way or the other is named at the end as left out. The
real keyboard, mouse and clipboard are left alone either way: the test of copying and pasting runs where there is a clipboard of
its own.

```bash
build/core_test.exe some/empty/folder       # files, Markdown, finding, coloring, writing, keys, what it remembers
python tests/ui_test.py                     # the real window: saving, refreshing, modes, scrolling, links, keys
python tests/clipboard_test.py              # copying, cutting and pasting, and a clipboard that is busy
python tests/bench.py old/program.exe        # start and memory, compared with another build in turn
python tests/corpus.py some/folder          # takes every Markdown file in it apart, only reading them
python tests/corpus_ui.py some/folder       # goes through the largest ones in the real window
python tests/hidden.py powershell -ExecutionPolicy Bypass -File tests/installer_test.ps1  # install, update, remove; the file says how
```

`tests/app.json` tells scripts that check several such apps what to expect of this one.

## Licence

Simple Markdown Editor is free software: you can redistribute it and/or modify it under the terms of the
[GNU General Public License](LICENSE) as published by the Free Software Foundation, either version 3 of the License, or
(at your option) any later version. It comes without any warranty.

It contains [Scintilla](https://www.scintilla.org), under its own permissive licence, and
[md4c](https://github.com/mity/md4c), under the MIT licence. It comes with the font JetBrains Mono, which
stays under the SIL Open Font License 1.1: anyone may pass it on with a program of any licence, as long as it is not changed under
its name, not sold alone, and its licence goes with it. All these licences are in `third_party` once downloaded, and beside the
finished program; they must accompany it when you pass it on.
