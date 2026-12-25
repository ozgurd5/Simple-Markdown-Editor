#pragma once
#include <windows.h>
#include <dwrite_3.h>
#include <wrl/client.h>

#include <string>
#include <thread>

// The font of everything: JetBrains Mono. The setup puts it into Windows, which keeps its drawn letters from one start to the next;
// where it is not, it is read from the folder "fonts" beside the program and stays private to it. When it is missing there too,
// Consolas takes its place.
namespace fonts {

struct Face {
    Microsoft::WRL::ComPtr<IDWriteFontCollection> collection;  // null: that of Windows
    std::wstring family;
    float up = 0, natural = 0;   // of a line, in em: above its foot, and in all
    float space = 0;             // the width of a blank, in em
    float fit = 1;               // how much smaller it has to be to look as large as Segoe UI
};

IDWriteFactory* factory();
void leaveWindowsOut();                  // for the tests: as if Windows did not have it
Face forDrawing();                       // with DirectWrite
std::wstring forWindow(bool allStyles);  // the name GDI knows it by, as the editor and the bar need it
// Windows keeps the drawn letters of its own fonts, but shapes those of a private one anew in every process.
// This does it for the letters of a text while the window is still being made. More threads bring nothing: they wait for each other.
std::jthread prepare(const std::wstring& letters, int height);

}
