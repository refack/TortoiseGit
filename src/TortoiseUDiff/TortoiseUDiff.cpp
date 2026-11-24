// TortoiseGit - a Windows shell extension for easy version control

// Copyright (C) 2011-2023, 2025 - TortoiseGit
// Copyright (C) 2003-2008, 2010-2012, 2014-2015 - TortoiseSVN

// This program is free software; you can redistribute it and/or
// modify it under the terms of the GNU General Public License
// as published by the Free Software Foundation; either version 2
// of the License, or (at your option) any later version.

// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.

// You should have received a copy of the GNU General Public License
// along with this program; if not, write to the Free Software Foundation,
// 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
//
#include "stdafx.h"
#include "TortoiseUDiff.h"
#include "MainWindow.h"
#include <GdiPlus.h>	// textual includes before the imports: TaskbarUUID's GMF also includes GdiPlus.h
#include <commctrl.h>
#pragma comment(lib, "comctl32.lib")
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

import tgit;
import TaskbarUUID;
import SysInfo;


constexpr auto THE_CONTROLS_USED = INITCOMMONCONTROLSEX{
    .dwSize = sizeof(INITCOMMONCONTROLSEX),
    .dwICC = ICC_STANDARD_CLASSES | ICC_BAR_CLASSES,
};

CLangDll langDLL;


//NOLINTNEXTLINE(*-non-const-parameter)
int APIENTRY wWinMain(HINSTANCE hInstance, HINSTANCE /*hPrevInstance*/, LPWSTR lpCmdLine, int /*nCmdShow*/) {
    SetDllDirectory(L"");
    SetTaskIDPerUUID();

    std::ignore = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    SCOPE_EXIT { CoUninitialize(); };


    hResource = langDLL.Init(L"TortoiseGitUDiff");
    if (!hResource)
        hResource = hInstance;

    const CCmdLineParser parser(lpCmdLine);

    if (parser.HasKey(L"?") || parser.HasKey(L"help")) {
        const ResString rHelp(hResource, IDS_COMMANDLINEHELP);
        MessageBox(nullptr, rHelp, L"TortoiseGitUDiff", MB_ICONINFORMATION);
        return 0;
    }

    InitCommonControlsEx(&THE_CONTROLS_USED);

    const Gdiplus::GdiplusStartupInput gdiplusStartupInput;
    ULONG_PTR gdiplusToken{};
    Gdiplus::GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, nullptr);

    SCOPE_EXIT { Gdiplus::GdiplusShutdown(gdiplusToken); };

    CMainWindow mainWindow(hResource);
    mainWindow.SetRegistryPath(L"Software\\TortoiseGit\\UDiffViewerWindowPos_" + SysInfo::GetMonitorSetupHash());
    if (parser.HasVal(L"title")) { mainWindow.SetTitle(parser.GetValPtr(L"title")); } else if (parser.HasVal(L"patchfile")) {
        mainWindow.SetTitle(parser.GetValPtr(L"patchfile"));
    } else if (lpCmdLine[0] && !parser.HasKey(L"p")) {
        // remove double quotes
        std::wstring path = lpCmdLine;
        path.erase(std::remove(path.begin(), path.end(), L'"'), path.end());
        mainWindow.SetTitle(path.c_str());
    } else {
        const ResString rPipeTitle(hResource, IDS_PIPETITLE);
        mainWindow.SetTitle(rPipeTitle);
    }

    if (!mainWindow.RegisterAndCreateWindow())
        return -1;

    bool bLoadedSuccessfully = false;
    if ((lpCmdLine[0] == L'\0') || (parser.HasKey(L"p"))) {
        // input from console pipe
        // set console to raw mode
        DWORD oldMode;
        GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &oldMode);
        SetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), oldMode & ~(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT));

        bLoadedSuccessfully = mainWindow.LoadFile(GetStdHandle(STD_INPUT_HANDLE), parser.HasKey(L"p"));
    } else if (parser.HasVal(L"patchfile")) {
        bLoadedSuccessfully = mainWindow.LoadFile(parser.GetValPtr(L"patchfile"));
    } else if (lpCmdLine[0] != L'\0') {
        // remove double quotes
        std::wstring path = lpCmdLine;
        path.erase(std::remove(path.begin(), path.end(), '"'), path.end());
        bLoadedSuccessfully = mainWindow.LoadFile(path.c_str());
    }

    if (!bLoadedSuccessfully)
        return 1;

    ::ShowWindow(mainWindow.GetHWNDEdit(), SW_SHOW);
    ::SetFocus(mainWindow.GetHWNDEdit());

    auto* const hAccelTable = LoadAccelerators(hResource, MAKEINTRESOURCE(IDC_TORTOISEUDIFF));

    // Main message loop:
    while (GetMessage(&msg, nullptr, 0, 0)) {
        if (!TranslateAccelerator(mainWindow, hAccelTable, &msg)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
    }
    return static_cast<int>(msg.wParam);
}
