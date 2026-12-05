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
 * @file IntelliLink.cpp
 * @brief Implements CIntelliLinkApp, the application object of IntelliLink (start-up, check for a previous copy
 * and shutdown), and the About dialog (CAboutDlg).
 */

#include "stdafx.h"
#include "IntelliLink.h"
#include "MainFrame.h"

#include "VersionInfo.h"    // CVersionInfo: reads the version resource of the program (About dialog)
#include "HLinkCtrl.h"      // CHLinkCtrl: static control that opens a hyperlink when it is clicked (About dialog)

#ifdef _DEBUG
// in the debug build every new records the file and the line, so that the memory leak report of MFC can say where
// the leaked object was allocated
#define new DEBUG_NEW
#endif

// CIntelliLinkApp

/**
 * Message map of the application object: only the About command is handled here, the other application commands
 * (such as ID_APP_EXIT) are handled by the base class
 */
BEGIN_MESSAGE_MAP(CIntelliLinkApp, CWinAppEx)
	// the About... item of the help drop-down of the ribbon and the About... item of the tray menu
	ON_COMMAND(ID_APP_ABOUT, &CIntelliLinkApp::OnAppAbout)
END_MESSAGE_MAP()

// CIntelliLinkApp construction

/**
 * Creates the application object
 *
 * The object is global (see theApp), so this runs before WinMain: it only sets up what needs no window and no
 * library, and the real initialization is done in InitInstance(). The instance checker is created with the name
 * "IntelliLink", which all the copies of the program share.
 */
CIntelliLinkApp::CIntelliLinkApp() : m_pInstanceChecker(_T("IntelliLink"))
{
	// use HTML Help, and not the old WinHelp, for the help of the program
	EnableHtmlHelp();

	// support Restart Manager
	m_dwRestartManagerSupportFlags = AFX_RESTART_MANAGER_SUPPORT_RESTART;
#ifdef _MANAGED
	// If the application is built using Common Language Runtime support (/clr):
	//     1) This additional setting is needed for Restart Manager support to work properly.
	//     2) In your project, you must add a reference to System.Windows.Forms in order to build.
	System::Windows::Forms::Application::SetUnhandledExceptionMode(System::Windows::Forms::UnhandledExceptionMode::ThrowException);
#endif

	// TODO: replace application ID string below with unique ID string; recommended
	// format for string is CompanyName.ProductName.SubProduct.VersionInformation
	// (the Windows shell uses this ID to group the windows of the program on the taskbar)
	SetAppID(_T("IntelliLink.AppID.NoVersion"));

	// TODO: add construction code here,
	// Place all significant initialization in InitInstance
}

// The one and only CIntelliLinkApp object

/**
 * The one and only application object. Its constructor runs before WinMain; the start-up code of MFC then calls
 * InitInstance(), runs the message loop and finally calls ExitInstance().
 */
CIntelliLinkApp theApp;

// CIntelliLinkApp initialization

/**
 * InitInstance - starts the program
 *
 * The steps, in this order:
 *  - initializes the common controls library (required for the visual styles);
 *  - initializes the Windows Sockets and the OLE libraries (if one of them fails, the user is told and the program
 *    ends);
 *  - if another copy of the program is already running, brings that copy to the front and ends this one;
 *  - sets the registry key of the settings and creates the context menu, keyboard and tooltip managers;
 *  - creates the main window (CMainFrame) but keeps it hidden: the program starts in the system tray.
 *
 * @return TRUE if the program must go on and run its message loop, FALSE if it must end at once (the framework then
 * calls ExitInstance())
 */
BOOL CIntelliLinkApp::InitInstance()
{
	// InitCommonControlsEx() is required on Windows XP if an application
	// manifest specifies use of ComCtl32.dll version 6 or later to enable
	// visual styles.  Otherwise, any window creation will fail.
	INITCOMMONCONTROLSEX InitCtrls;
	InitCtrls.dwSize = sizeof(InitCtrls);
	// Set this to include all the common control classes you want to use
	// in your application.
	InitCtrls.dwICC = ICC_WIN95_CLASSES;
	InitCommonControlsEx(&InitCtrls);

	// base class: loads the language resource DLL, if any, and registers with the Restart Manager
	CWinAppEx::InitInstance();

	// Windows Sockets library: the program cannot run without it
	if (!AfxSocketInit())
	{
		AfxMessageBox(IDP_SOCKETS_INIT_FAILED);
		return FALSE;
	}

	// Initialize OLE libraries
	if (!AfxOleInit())
	{
		AfxMessageBox(IDP_OLE_INIT_FAILED);
		return FALSE;
	}

	// allow the windows and dialogs of the program to contain ActiveX (OLE) controls
	AfxEnableControlContainer();

	// turn off the interaction of MFC with the Windows 7 taskbar; it must be called before the main window is created
	EnableTaskbarInteraction(FALSE);

	// AfxInitRichEdit2() is required to use RichEdit control	
	// (this call comes from the wizard; the program does not use a RichEdit control at the moment)
	AfxInitRichEdit2();

	//Check for the previous instance as soon as possible
	if (m_pInstanceChecker.PreviousInstanceRunning())
	{
		// the file name of the command line, if any, is sent to the copy that is already running
		CCommandLineInfo cmdInfo;
		ParseCommandLine(cmdInfo);

		AfxMessageBox(_T("Previous version detected, will now restore it..."), MB_OK | MB_ICONINFORMATION);
		// bring the first copy to the front (it is restored if it is minimized) and send it the command line in a
		// WM_COPYDATA message; nothing in the program handles that message at the moment
		m_pInstanceChecker.ActivatePreviousInstance(cmdInfo.m_strFileName);
		// this copy has nothing more to do, so it ends here
		return FALSE;
	}

	// Standard initialization
	// If you are not using these features and wish to reduce the size
	// of your final executable, you should remove from the following
	// the specific initialization routines you do not need
	// Change the registry key under which our settings are stored
	// TODO: You should modify this string to be something appropriate
	// such as the name of your company or organization
	// (the settings of the program are stored under HKEY_CURRENT_USER\Software\Mihai Moga\IntelliLink)
	SetRegistryKey(_T("Mihai Moga"));

	// the managers have to exist before the main window is loaded, because loading its state (PreLoadState) already
	// uses the context menu manager
	InitContextMenuManager();

	InitKeyboardManager();

	// let the tooltips of all the MFC controls follow the theme of the visual manager
	InitTooltipManager();
	CMFCToolTipInfo ttParams;
	ttParams.m_bVislManagerTheme = TRUE;
	theApp.GetTooltipManager()->SetTooltipParams(AFX_TOOLTIP_TYPE_ALL,
		RUNTIME_CLASS(CMFCToolTipCtrl), &ttParams);

	// To create the main window, this code creates a new frame window
	// object and then sets it as the application's main window object
	// no delete is needed: a frame window deletes itself when its window is destroyed
	CMainFrame* pFrame = new CMainFrame;
	if (!pFrame)
		return FALSE;
	// the frame is the main window of the program
	m_pMainWnd = pFrame;
	// create and load the frame with its resources
	// (this creates the window, so CMainFrame::OnCreate runs inside this call; the icon and the accelerator table
	// have the ID IDR_MAINFRAME)
	pFrame->LoadFrame(IDR_MAINFRAME,
		WS_OVERLAPPEDWINDOW | FWS_ADDTOTITLE, nullptr,
		nullptr);

	// The one and only window has been initialized, so hide it: the program starts in the system tray and the window
	// is shown with the Show application command of the tray menu
	pFrame->ShowWindow(SW_HIDE);
	pFrame->UpdateWindow();
	// pFrame->MoveWindow(CRect(0, 0, 1214, 907));
	// pFrame->CenterWindow();

	// If this is the first instance of our App then track it so any other instances can find us
	// (the handle of the main window is published under the name that was given to m_pInstanceChecker)
	m_pInstanceChecker.TrackFirstInstanceRunning(m_pMainWnd->GetSafeHwnd());

	// go on and run the message loop
	return TRUE;
}

/**
 * ExitInstance - ends the program
 *
 * The framework calls it after the message loop has ended, and also when InitInstance() returned FALSE.
 *
 * @return the exit code of the program, as returned by the base class
 */
int CIntelliLinkApp::ExitInstance()
{
	//TODO: handle additional resources you may have added
	// counterpart of AfxOleInit(): flushes the clipboard and shuts the OLE libraries down
	AfxOleTerm(FALSE);

	// the base class returns the exit code that came with the WM_QUIT message
	return CWinAppEx::ExitInstance();
}

// CIntelliLinkApp message handlers

// CAboutDlg dialog used for App About

/**
 * CAboutDlg - the About dialog (the IDD_ABOUTBOX template)
 *
 * It shows the name and the version of the program, the license notice and three hyperlinks: the website and the
 * e-mail address of the author, and the page of the contributors of the project. Only CIntelliLinkApp::OnAppAbout()
 * uses it, so it is declared in this file.
 */
class CAboutDlg : public CDialogEx
{
public:
	/** Creates the dialog; it is shown with DoModal() */
	CAboutDlg();

// Dialog Data
	/** the ID of the dialog template */
	enum { IDD = IDD_ABOUTBOX };

protected:
	/** DoDataExchange - connects the controls of the template with the members of the class */
	virtual void DoDataExchange(CDataExchange* pDX);    // DDX/DDV support

// Implementation
public:
	/** OnInitDialog - fills in the version, the license notice and the hyperlinks */
	virtual BOOL OnInitDialog();
	/** OnDestroy - handles WM_DESTROY, which is sent when the dialog window is being destroyed */
	afx_msg void OnDestroy();

protected:
	/** the line with the name, the version and the platform (32-bit, 64-bit or ARM64) of the program */
	CStatic m_ctrlVersion;
	/** the read-only box with the license notice */
	CEdit m_ctrlWarning;
	/** reads the version resource of the executable file */
	CVersionInfo m_pVersionInfo;
	/** hyperlink to the website of the author */
	CHLinkCtrl m_ctrlWebsite;
	/** hyperlink to the e-mail address of the author (a mailto link) */
	CHLinkCtrl m_ctrlEmail;
	/** hyperlink to the page of the contributors of the project on GitHub */
	CHLinkCtrl m_ctrlContributors;

	DECLARE_MESSAGE_MAP()
};

/**
 * Creates the dialog from the IDD_ABOUTBOX template; the dialog is shown with DoModal()
 */
CAboutDlg::CAboutDlg() : CDialogEx(CAboutDlg::IDD)
{
}

/**
 * DoDataExchange - connects the controls of the template with the members of the class
 *
 * @param pDX - the data exchange object that MFC provides
 */
void CAboutDlg::DoDataExchange(CDataExchange* pDX)
{
	CDialog::DoDataExchange(pDX);
	DDX_Control(pDX, IDC_VERSION, m_ctrlVersion);
	DDX_Control(pDX, IDC_WARNING, m_ctrlWarning);
	// the three hyperlinks are static texts of the template that become hyperlink controls
	DDX_Control(pDX, IDC_WEBSITE, m_ctrlWebsite);
	DDX_Control(pDX, IDC_EMAIL, m_ctrlEmail);
	DDX_Control(pDX, IDC_CONTRIBUTORS, m_ctrlContributors);
}

/**
 * Message map of the dialog: only WM_DESTROY is handled
 */
BEGIN_MESSAGE_MAP(CAboutDlg, CDialog)
	ON_WM_DESTROY()
END_MESSAGE_MAP()

/**
 * GetModuleFileName - gets the full path of the executable file of the program
 *
 * The buffer starts with _MAX_PATH characters and is doubled while the path does not fit into it, so a long path is
 * never cut. The Windows API has a function with the same name (called below with the :: prefix); this one differs
 * from it by its parameters. LinkList.cpp declares this function again and uses it to look for ConfigLink.xml next
 * to the executable file when the profile folder of the user is not available.
 *
 * @param pdwLastError - optional; receives ERROR_SUCCESS if the path was obtained, otherwise the error code
 * @return the full path of the executable file, or an empty string on failure
 */
CString GetModuleFileName(_Inout_opt_ DWORD* pdwLastError = nullptr)
{
	CString strModuleFileName;
	DWORD dwSize{ _MAX_PATH };
	while (true)
	{
		TCHAR* pszModuleFileName{ strModuleFileName.GetBuffer(dwSize) };
		// a null module handle means the executable file of the current process
		const DWORD dwResult{ ::GetModuleFileName(nullptr, pszModuleFileName, dwSize) };
		if (dwResult == 0)
		{
			// the call failed: report the error and return an empty string
			if (pdwLastError != nullptr)
				*pdwLastError = GetLastError();
			strModuleFileName.ReleaseBuffer(0);
			return CString{};
		}
		else if (dwResult < dwSize)
		{
			// the whole path fits into the buffer: report success and return the path
			if (pdwLastError != nullptr)
				*pdwLastError = ERROR_SUCCESS;
			strModuleFileName.ReleaseBuffer(dwResult);
			return strModuleFileName;
		}
		else if (dwResult == dwSize)
		{
			// the path was cut because the buffer is too small: try again with a buffer twice as big
			strModuleFileName.ReleaseBuffer(0);
			dwSize *= 2;
		}
	}
}

/**
 * OnInitDialog - fills in the dialog before it is shown
 *
 * Reads the product name and the version from the version resource of the executable file and shows them, together
 * with the platform that the program was built for, on one line, for example "IntelliLink version 1.28 (64-bit)"
 * (the platform of the native ARM64 build is "ARM64").
 * It also puts the license notice into the read-only box and sets the targets of the three hyperlinks.
 *
 * @return TRUE to give the focus to the first control of the dialog; FALSE if the path of the executable file could
 * not be obtained (the version, the license notice and the hyperlinks are then not filled in)
 */
BOOL CAboutDlg::OnInitDialog()
{
	CDialog::OnInitDialog();

	// the version resource is read from the executable file of the program
	CString strFullPath{ GetModuleFileName() };
	if (strFullPath.IsEmpty())
#pragma warning(suppress: 26487)
		return FALSE;

	if (m_pVersionInfo.Load(strFullPath.GetString()))
	{
		CString strName = m_pVersionInfo.GetProductName().c_str();
		CString strVersion = m_pVersionInfo.GetProductVersionAsString().c_str();
		// the version may be written as "1, 28, 0, 0" or as "1.28.0.0": remove the spaces and use dots
		strVersion.Replace(_T(" "), _T(""));
		strVersion.Replace(_T(","), _T("."));
		// keep only the major and the minor number: cut the string at the second dot
		const int nFirst = strVersion.Find(_T('.'));
		const int nSecond = strVersion.Find(_T('.'), nFirst + 1);
		strVersion.Truncate(nSecond);
		// a minor number with one digit gets a leading zero (1.2 becomes 1.02)
		if (nSecond == (nFirst + 2))
			strVersion.Insert(nFirst + 1, _T("0"));
		// the last part tells which platform the program was built for
#if _WIN32 || _WIN64
#if defined(_M_ARM64)
		m_ctrlVersion.SetWindowText(strName + _T(" version ") + strVersion + _T(" (ARM64)"));
#elif _WIN64
		m_ctrlVersion.SetWindowText(strName + _T(" version ") + strVersion + _T(" (64-bit)"));
#else
		m_ctrlVersion.SetWindowText(strName + _T(" version ") + strVersion + _T(" (32-bit)"));
#endif
#endif
	}

	// the license notice (GNU General Public License, version 3 or later) goes into the read-only box
	m_ctrlWarning.SetWindowText(_T("This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later version. This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with this program. If not, see <https://www.gnu.org/licenses/>."));

	// a click on a hyperlink control opens its target with the program that Windows associates with it: the web
	// browser for the web pages and the e-mail program for the mailto link
	m_ctrlWebsite.SetHyperLink(_T("https://www.moga.doctor/"));
	m_ctrlEmail.SetHyperLink(_T("mailto:stefan-mihai@moga.doctor"));
	m_ctrlContributors.SetHyperLink(_T("https://github.com/mihaimoga/IntelliLink/graphs/contributors"));

	return TRUE;  // return TRUE unless you set the focus to a control
	// EXCEPTION: OCX Property Pages should return FALSE
}

/**
 * OnDestroy - handles WM_DESTROY, which Windows sends when the dialog window is being destroyed
 *
 * There is nothing to release here (the members clean up after themselves), so it only calls the base class.
 */
void CAboutDlg::OnDestroy()
{
	CDialog::OnDestroy();
}

// App command to run the dialog
/**
 * OnAppAbout - shows the About dialog
 *
 * Handles ID_APP_ABOUT. The dialog is modal: the function returns when the user closes it.
 */
void CIntelliLinkApp::OnAppAbout()
{
	CAboutDlg aboutDlg;
	aboutDlg.DoModal();
}

// CIntelliLinkApp customization load/save methods

/**
 * PreLoadState - registers the context menu of the Edit commands
 *
 * The framework calls it before the saved state of the main window is loaded. The menu IDR_POPUP_EDIT (Cut, Copy
 * and Paste) is added to the context menu manager under the name that is kept in the string IDS_EDIT_MENU.
 */
void CIntelliLinkApp::PreLoadState()
{
	BOOL bNameValid;
	CString strName;
	// the name of the menu comes from the string table
	bNameValid = strName.LoadString(IDS_EDIT_MENU);
	ASSERT(bNameValid);
	// make the menu known to the context menu manager
	GetContextMenuManager()->AddMenu(strName, IDR_POPUP_EDIT);
}

/**
 * LoadCustomState - hook for loading the state of the program itself
 *
 * There is nothing to load at the moment: the hyperlinks are read from the ConfigLink.xml file by the link view.
 */
void CIntelliLinkApp::LoadCustomState()
{
}

/**
 * SaveCustomState - hook for saving the state of the program itself
 *
 * There is nothing to save at the moment: the hyperlinks are written to the ConfigLink.xml file by
 * CLinkView::SaveConfig().
 */
void CIntelliLinkApp::SaveCustomState()
{
}

// CIntelliLinkApp message handlers
