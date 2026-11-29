/* Copyright (C) 2014-2026 Stefan-Mihai MOGA
This file is part of IntelliLink application developed by Stefan-Mihai MOGA.
IntelliLink is an alternative Windows version to Online Link Managers!

IntelliLink is free software: you can redistribute it and/or modify it
under the terms of the GNU General Public License as published by the Open
Source Initiative, either version 3 of the License, or any later version.

IntelliLink is distributed in the hope that it will be useful, but
WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License along with
IntelliLink. If not, see <http://www.opensource.org/licenses/gpl-3.0.html>*/

/**
 * @file IntelliLink.h
 * @brief Declares CIntelliLinkApp, the application object of IntelliLink, and the global theApp object.
 */

#pragma once

#ifndef __AFXWIN_H__
	#error "include 'stdafx.h' before including this file for PCH"
#endif

#include "resource.h"       // main symbols
#include "sinstance.h"

// CIntelliLinkApp

/**
 * CIntelliLinkApp - the application object of IntelliLink
 *
 * IntelliLink keeps a list of hyperlinks, checks them in the background and lives in the system tray. This class
 * starts the program (InitInstance), makes sure that only one copy of the program runs at a time, creates the main
 * window (CMainFrame) hidden, and ends the program (ExitInstance). The only command that it handles itself is
 * ID_APP_ABOUT; the other application commands, such as ID_APP_EXIT, are handled by the base class.
 *
 * The one and only object of the class is theApp. The implementation is in IntelliLink.cpp.
 */
class CIntelliLinkApp : public CWinAppEx
{
public:
	/**
	 * Creates the application object
	 *
	 * The object is global, so it is constructed before WinMain starts; only the settings that need no window and no
	 * library are made here. The real initialization is done in InitInstance().
	 */
	CIntelliLinkApp();

public:
	/**
	 * detects whether another copy of the program is already running and activates that copy; the first copy
	 * publishes its main window under the name "IntelliLink", where the later copies find it
	 */
	CInstanceChecker m_pInstanceChecker;

// Overrides
public:
	/**
	 * InitInstance - starts the program
	 *
	 * Initializes the libraries that the program needs and ends this copy if another copy is already running.
	 * Otherwise it creates the main window, which stays hidden: the program starts in the system tray.
	 *
	 * @return TRUE if the program goes on to run its message loop, FALSE to end it at once
	 */
	virtual BOOL InitInstance();

	/**
	 * ExitInstance - ends the program
	 *
	 * The framework calls it when the message loop has ended, and also when InitInstance() returned FALSE.
	 *
	 * @return the exit code of the program
	 */
	virtual int ExitInstance();

// Implementation

public:
	/**
	 * PreLoadState - registers the Edit context menu before the saved state of the window is loaded
	 */
	virtual void PreLoadState();

	/** LoadCustomState - hook that loads the state of the program itself; there is nothing to load at the moment */
	virtual void LoadCustomState();

	/** SaveCustomState - hook that saves the state of the program itself; there is nothing to save at the moment */
	virtual void SaveCustomState();

	/**
	 * OnAppAbout - shows the About dialog
	 *
	 * Handles ID_APP_ABOUT, which the help button of the ribbon and the tray menu send.
	 */
	afx_msg void OnAppAbout();
	DECLARE_MESSAGE_MAP()
};

/**
 * The one and only application object; it is created before WinMain runs. The other files use it, for example, to
 * read and write the application settings.
 */
extern CIntelliLinkApp theApp;
