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
 * @file MainFrame.cpp
 * @brief Implements CMainFrame, the main window of IntelliLink: it builds the ribbon bar, the status bar, the link
 * view and the tray icon, runs the periodic check of the links and handles the commands of the ribbon bar and of the
 * tray menu.
 */

#include "stdafx.h"
#include "IntelliLink.h"
#include "MainFrame.h"
#include "WebBrowserDlg.h"          // CWebBrowserDlg: dialog with a web browser, shows the user manual
#include "CheckForUpdatesDlg.h"     // CCheckForUpdatesDlg: dialog that checks for a new version of the program

#ifdef _DEBUG
// in the debug build every new records the file and the line, so that the memory leak report of MFC can say where
// the leaked object was allocated
#define new DEBUG_NEW
#endif

/**
 * WM_TRAYNOTIFY - the private message that the tray icon sends to the main window when the user uses the icon. The
 * message number is given to the tray icon in OnCreate(), and OnTrayNotification() handles the message.
 *
 * The macro has no parentheses around its value, so use it only as a plain value, as the message map and OnCreate()
 * do, and not inside a larger expression.
 */
#define WM_TRAYNOTIFY WM_USER + 100

// CMainFrame

/** Provides the run-time class information that the framework needs for the frame, such as IsKindOf() */
IMPLEMENT_DYNAMIC(CMainFrame, CFrameWndEx)

/**
 * The message map of the main frame: it connects the Windows messages and the commands of the ribbon bar and of the
 * tray menu with the functions that handle them, which are documented where they are defined below. A command that
 * is not handled here, such as ID_APP_ABOUT or ID_APP_EXIT, goes on to the application object (see OnCmdMsg()).
 */
BEGIN_MESSAGE_MAP(CMainFrame, CFrameWndEx)
	// the window is being created: build the ribbon bar, the status bar, the tray icon and the timer
	ON_WM_CREATE()
	// the window got the focus: pass it on to the link view
	ON_WM_SETFOCUS()
	// Global help commands
	// the help of the program (HTML Help): the base class does the work
	ON_COMMAND(ID_HELP_FINDER, &CFrameWndEx::OnHelpFinder)
	ON_COMMAND(ID_HELP, &CFrameWndEx::OnHelp)
	ON_COMMAND(ID_CONTEXT_HELP, &CFrameWndEx::OnContextHelp)
	ON_COMMAND(ID_DEFAULT_HELP, &CFrameWndEx::OnHelpFinder)
	// Default commands
	// the Home tab of the ribbon bar: the Refresh, Add, Modify and Delete buttons; the Modify and Delete buttons are
	// available only when a link is selected, which the two update handlers check
	ON_COMMAND(ID_REFRESH, &CMainFrame::OnLinkRefresh)
	ON_COMMAND(ID_INSERT, &CMainFrame::OnLinkInsert)
	ON_COMMAND(ID_MODIFY, &CMainFrame::OnLinkModify)
	ON_COMMAND(ID_REMOVE, &CMainFrame::OnLinkRemove)
	ON_UPDATE_COMMAND_UI(ID_MODIFY, &CMainFrame::OnUpdateModify)
	ON_UPDATE_COMMAND_UI(ID_REMOVE, &CMainFrame::OnUpdateRemove)
	// the tray menu: show and hide the main window
	ON_COMMAND(IDC_SHOW_APPLICATION, &CMainFrame::OnShowApplication)
	ON_COMMAND(IDC_HIDE_APPLICATION, &CMainFrame::OnHideApplication)
	// the tray icon was used (a click, a double click and so on)
	ON_MESSAGE(WM_TRAYNOTIFY, OnTrayNotification)
	// the DPI of the monitor of the window has changed (the window was dragged to another monitor, or the scale of the
	// display was changed): use the size that Windows suggests and load the tray icons again
	ON_MESSAGE(WM_DPICHANGED, &CMainFrame::OnDpiChanged)
	// the window is being destroyed: remove the tray icon
	ON_WM_DESTROY()
	// the timer of the periodic check has fired: check the links again
	ON_WM_TIMER()
	// the tray menu: add the program to the Startup Apps, or remove it
	ON_COMMAND(IDC_STARTUP_APPS, &CMainFrame::OnStartupApps)
	// the Website Review and Webmaster Tools buttons of the ribbon bar, and the same items of the tray menu
	ON_COMMAND(IDC_WEBSITE_REVIEW, &CMainFrame::OnWebsiteReview)
	ON_COMMAND(IDC_WEBMASTER_TOOLS, &CMainFrame::OnWebmasterTools)
	// the web pages of the author and of the project: the help drop-down of the ribbon bar and the tray menu
	ON_COMMAND(IDC_TWITTER, &CMainFrame::OnTwitter)
	ON_COMMAND(IDC_LINKEDIN, &CMainFrame::OnLinkedin)
	ON_COMMAND(IDC_FACEBOOK, &CMainFrame::OnFacebook)
	ON_COMMAND(IDC_INSTAGRAM, &CMainFrame::OnInstagram)
	ON_COMMAND(IDC_ISSUES, &CMainFrame::OnIssues)
	ON_COMMAND(IDC_DISCUSSIONS, &CMainFrame::OnDiscussions)
	ON_COMMAND(IDC_WIKI, &CMainFrame::OnWiki)
	// the help drop-down of the ribbon bar only: the user manual and the check for updates
	ON_COMMAND(IDC_USER_MANUAL, &CMainFrame::OnUserManual)
	ON_COMMAND(IDC_CHECK_FOR_UPDATES, &CMainFrame::OnCheckForUpdates)
END_MESSAGE_MAP()

// CMainFrame construction/destruction

/**
 * Creates the frame object
 *
 * Only the members are initialized here. The pointers are cleared (the application button of the ribbon bar and the
 * link view are created later, in OnCreate() and OnCreateClient()), the ID of the timer is 0 (the timer is started in
 * OnCreate()) and the three icons of the tray icon are loaded from the resources. The window itself is created by
 * LoadFrame(), which CIntelliLinkApp::InitInstance() calls.
 */
CMainFrame::CMainFrame()
{
	m_MainButton = nullptr;
	m_pLinkView = nullptr;
	m_nTimerID = 0;
	// the icon of the program, the happy icon (all the links are verified) and the sad icon (a link failed)
	LoadTrayIcons();
}

/**
 * Destroys the frame object
 *
 * There is nothing to release here: the ribbon bar deletes its application button, and the link view deletes itself
 * when its window is destroyed together with the window of the frame.
 */
CMainFrame::~CMainFrame()
{
}

/**
 * LoadTrayIcons - loads the three icons of the tray icon at the size that fits the DPI of the taskbar
 *
 * The icons are stored in m_hIcons: the icon of the program, the happy icon (all the links are verified) and the sad
 * icon (a link failed). They are shared icons, which Windows owns, so the old ones are not destroyed when new ones
 * are loaded. If the tray icon shows one of the old icons now, which is the case when OnDpiChanged() calls this
 * function, it shows the same icon again, loaded for the new DPI. In the constructor the tray icon does not exist
 * yet, so there is nothing to show again.
 */
void CMainFrame::LoadTrayIcons()
{
	// the icon that the tray icon shows now; it is null as long as the tray icon has not been created
	const HICON hShownIcon = m_pTrayIcon.GetIcon();
	int nShownIcon = -1;
	if (hShownIcon != nullptr)
	{
		for (int nIcon = 0; nIcon != _countof(m_hIcons); ++nIcon)
		{
			if (m_hIcons[nIcon] == hShownIcon)
				nShownIcon = nIcon;
		}
	}

	m_hIcons[0] = CTrayNotifyIcon::LoadIcon(IDR_MAINFRAME);
	m_hIcons[1] = CTrayNotifyIcon::LoadIcon(IDR_HAPPY);
	m_hIcons[2] = CTrayNotifyIcon::LoadIcon(IDR_SAD);

	// show the icon of before again, now with the size for the new DPI
	if (nShownIcon >= 0 && m_hIcons[nShownIcon] != nullptr)
		m_pTrayIcon.SetIcon(m_hIcons[nShownIcon]);
}

/**
 * OnCreate - handles WM_CREATE: builds the user interface of the main window
 *
 * The base class creates the link view first (it calls OnCreateClient()). Then, in this order, this function creates:
 *  - the ribbon bar, which is loaded from the resource IDR_RIBBON, with its application button hidden;
 *  - the status bar, with one pane for the progress of the check of the links;
 *  - the tray icon, with the popup menu IDR_TRAYPOPUP;
 *  - the timer that starts the periodic check of the links.
 *
 * @param lpCreateStruct - the creation parameters of the window
 * @return 0 to go on with the creation of the window, -1 to cancel it (the base class failed, or the status bar
 * or the tray icon could not be created)
 */
int CMainFrame::OnCreate(LPCREATESTRUCT lpCreateStruct)
{
	// the base class creates the client area first: the link view (see OnCreateClient())
	if (CFrameWndEx::OnCreate(lpCreateStruct) == -1)
		return -1;

	// the view of the wizard template is not used: the link view is created in OnCreateClient()
	/* create a view to occupy the client area of the frame
	if (!m_wndView.Create(nullptr, nullptr, AFX_WS_DEFAULT_VIEW, CRect(0, 0, 0, 0), this, AFX_IDW_PANE_FIRST, nullptr))
	{
		TRACE0("Failed to create view window\n");
		return -1;
	}*/

	// enable Visual Studio 2005 style docking window behavior
	CDockingManager::SetDockingMode(DT_SMART);
	// enable Visual Studio 2005 style docking window auto-hide behavior
	EnableAutoHidePanes(CBRS_ALIGN_ANY);

	// set the visual manager used to draw all user interface elements
	CMFCVisualManager::SetDefaultManager(RUNTIME_CLASS(CMFCVisualManagerWindows));

	// create the ribbon bar and load its tabs, panels and buttons from the resource
	m_wndRibbonBar.Create(this);
	m_wndRibbonBar.LoadFromResource(IDR_RIBBON);

	// the application button of the ribbon bar is hidden; the ribbon bar owns the button and deletes it
	m_MainButton = new CMFCRibbonApplicationButton;
	m_MainButton->SetVisible(FALSE);
	m_wndRibbonBar.SetApplicationButton(m_MainButton, CSize());

	// create the status bar; the frame cannot be created without it
	if (!m_wndStatusBar.Create(this))
	{
		TRACE0("Failed to create status bar\n");
		return -1;      // fail to create
	}

	// the status bar has one pane, which shows the progress of the check of the links (see SetStatusBarText()); the
	// title of the pane, which the user sees in the customization menu of the status bar, is a string resource
	BOOL bNameValid;
	CString strTitlePane;
	bNameValid = strTitlePane.LoadString(IDS_STATUS_PANE1);
	ASSERT(bNameValid);
	// a static pane that only shows a text; it is as wide as the sixty digits of the last parameter
	m_wndStatusBar.AddElement(new CMFCRibbonStatusBarPane(
		ID_STATUSBAR_PANE1, strTitlePane, TRUE, nullptr,
		_T("012345678901234567890123456789012345678901234567890123456789")), strTitlePane);

	// if (!m_pTrayIcon.Create(this, IDR_TRAYPOPUP, _T("Static Tray Icon"), _T("Demo Tray Application"), _T("Static Tray Icon"), 10, CTrayNotifyIcon::User, m_hIcons[0], WM_TRAYNOTIFY))
	// create the tray icon: IDR_TRAYPOPUP is the ID of the icon and also the menu resource that the right mouse
	// button shows, "IntelliLink" is the tooltip, and the icon of the program is shown first; the icon sends
	// WM_TRAYNOTIFY to this window when the user uses it (the frame cannot be created without the icon)
	if (!m_pTrayIcon.Create(this, IDR_TRAYPOPUP, _T("IntelliLink"), m_hIcons[0], WM_TRAYNOTIFY))
	{
		AfxMessageBox(_T("Failed to create tray icon"), MB_OK | MB_ICONSTOP);
		return -1;
	}
	// start the timer of the periodic check: OnTimer() runs every TIMER_INTERVAL milliseconds (there is no callback
	// function, the timer sends WM_TIMER to this window)
	m_nTimerID = SetTimer(1, TIMER_INTERVAL, nullptr);

	return 0;
}

/**
 * OnCreateClient - creates the link view in the client area of the frame
 *
 * The base class calls it from OnCreate(), before the ribbon bar, the status bar, the tray icon and the timer exist.
 * The view is created with a creation context of its own (the frame has no document), shown, and initialized at
 * once: its OnInitialUpdate() loads the saved links and starts the first check of them. Only then does the view get
 * a pointer to this frame, which it uses to report the progress and the result of a check (SetStatusBarText() and
 * OnRefreshCompleted()), so the first check cannot report yet, but the results that arrive later do.
 *
 * If the view cannot be created, m_pLinkView stays null and the creation of the frame goes on.
 *
 * @param lpcs - the creation parameters of the window
 * @param pContext - the creation context that was given to LoadFrame(); it is null in this program, and it is passed
 * on to the base class
 * @return the result of the base class (TRUE, because LoadFrame() is called without a creation context)
 */
BOOL CMainFrame::OnCreateClient(LPCREATESTRUCT lpcs, CCreateContext* pContext)
{
	// the creation context of the link view: no document, no document template, and this frame owns the view
	CCreateContext pLinkContext;
	pLinkContext.m_pCurrentDoc = nullptr;
	pLinkContext.m_pCurrentFrame = this;
	pLinkContext.m_pLastView = nullptr;
	pLinkContext.m_pNewDocTemplate = nullptr;
	// the class of the view that CreateView() creates
	pLinkContext.m_pNewViewClass = RUNTIME_CLASS(CLinkView);

	// create the view as the first pane of the frame, that is, in its client area
	if ((m_pLinkView = (CLinkView*) CreateView(&pLinkContext, AFX_IDW_PANE_FIRST)) != nullptr)
	{
		m_pLinkView->ShowWindow(SW_SHOW);
		// set up the list control, load the links and start the first check of them
		m_pLinkView->OnInitialUpdate();

		// from now on the view can report to the frame
		m_pLinkView->m_pMainFrame = this;
	}

	// pContext is null in this program, so the base class has nothing to create and returns TRUE
	return CFrameWndEx::OnCreateClient(lpcs, pContext);
}

/**
 * OnDestroy - handles WM_DESTROY: removes the tray icon from the notification area, then goes on with the base class
 */
void CMainFrame::OnDestroy()
{
	// remove the icon from the notification area of the taskbar
	m_pTrayIcon.Hide();

	CFrameWndEx::OnDestroy();
}

/**
 * PreCreateWindow - sets the window class and the style of the frame before its window is created
 *
 * The base class gives the frame a client edge (a sunken border around its client area), which this function
 * removes. The frame also gets a window class of its own, registered without class style, icon, cursor and
 * background brush (AfxRegisterWndClass() with its default parameters), in place of the class that the base class
 * chose.
 *
 * @param cs - the creation parameters of the window; this function changes them
 * @return TRUE to go on with the creation of the window, FALSE if the base class refused it
 */
BOOL CMainFrame::PreCreateWindow(CREATESTRUCT& cs)
{
	if( !CFrameWndEx::PreCreateWindow(cs) )
		return FALSE;
	// TODO: Modify the Window class or styles here by modifying
	//  the CREATESTRUCT cs

	// no client edge (the sunken border that the base class adds)
	cs.dwExStyle &= ~WS_EX_CLIENTEDGE;
	// use a window class without class style, icon, cursor and background brush
	cs.lpszClass = AfxRegisterWndClass(0);
	return TRUE;
}

/**
 * SetStatusBarText - shows a text in the pane of the status bar
 *
 * The link view uses it to report the progress of a check of the links. The status bar is repainted at once.
 *
 * @param strMessage - the text to show
 * @return TRUE if the text was shown, FALSE if the status bar does not exist yet (the link view is created before the
 * status bar, see OnCreate())
 */
BOOL CMainFrame::SetStatusBarText(CString strMessage)
{
	// the status bar exists only after OnCreate() has created it
	if (m_wndStatusBar.GetSafeHwnd() != nullptr)
	{
		// the text goes to the first element of the status bar, which is the pane that OnCreate() added
		m_wndStatusBar.GetElement(0)->SetText(strMessage);
		// repaint the status bar at once
		m_wndStatusBar.Invalidate();
		m_wndStatusBar.UpdateWindow();
		return TRUE;
	}
	return FALSE;
}

// CMainFrame diagnostics

#ifdef _DEBUG
/** AssertValid - checks that the frame is in a valid state (debug build only); it only calls the base class */
void CMainFrame::AssertValid() const
{
	CFrameWndEx::AssertValid();
}

/**
 * Dump - writes the state of the frame to the dump context (debug build only); it only calls the base class
 *
 * @param dc - the dump context that receives the text
 */
void CMainFrame::Dump(CDumpContext& dc) const
{
	CFrameWndEx::Dump(dc);
}
#endif //_DEBUG

// CMainFrame message handlers

/**
 * OnSetFocus - handles WM_SETFOCUS: gives the focus to the link view
 *
 * @param pOldWnd - the window that lost the focus; it is not used
 */
void CMainFrame::OnSetFocus(CWnd* /*pOldWnd*/)
{
	// forward focus to the view window
	m_pLinkView->SetFocus();
}

/**
 * OnCmdMsg - routes the commands of the menus, the ribbon bar and the accelerators
 *
 * The link view gets the first chance to handle a command. If it does not, the default routing of the frame goes on
 * (CFrameWnd::OnCmdMsg(): the frame with its message map, and then the application object).
 *
 * @param nID - the ID of the command
 * @param nCode - the notification code
 * @param pExtra - depends on nCode
 * @param pHandlerInfo - if it is not null, it receives the handler of the command instead of the command being run
 * @return TRUE if the command has been handled
 */
BOOL CMainFrame::OnCmdMsg(UINT nID, int nCode, void* pExtra, AFX_CMDHANDLERINFO* pHandlerInfo)
{
	// let the view have first crack at the command
	if (m_pLinkView->OnCmdMsg(nID, nCode, pExtra, pHandlerInfo))
		return TRUE;

	// otherwise, do default handling
	return CFrameWnd::OnCmdMsg(nID, nCode, pExtra, pHandlerInfo);
}

/**
 * OnTrayNotification - handles WM_TRAYNOTIFY, the message that the tray icon sends when the user uses it
 *
 * The tray icon object does all the work: the right mouse button shows the tray menu, and a double click runs the
 * default item of the menu, which is Show application (see OnShowApplication()).
 *
 * @param wParam - the ID of the tray icon
 * @param lParam - the mouse message that happened over the icon
 * @return always 0
 */
LRESULT CMainFrame::OnTrayNotification(WPARAM wParam, LPARAM lParam)
{
	//Delegate all the work back to the default implementation in CTrayNotifyIcon.
	m_pTrayIcon.OnTrayNotification(wParam, lParam);
	return 0L;
}

/**
 * OnDpiChanged - handles WM_DPICHANGED: the DPI of the monitor of the window has changed
 *
 * The program is Per-Monitor V2 DPI aware (see res\PerMonitorV2.manifest), so Windows does not scale the window like a
 * bitmap any more, but tells the program that the DPI changed: when the user drags the window to a monitor with another
 * DPI, and when the user changes the display scale of the monitor. The window is moved and resized to the rectangle
 * that Windows suggests, which is the same part of the screen at the new scale, and that lays out the ribbon bar, the
 * link view and the status bar again (the link view sizes its columns in OnSize()). The tray icons are loaded again,
 * because the notification area, which draws them, can have a DPI that is not the one of the window.
 *
 * The ribbon bar and the status bar of MFC take their sizes and fonts from the system DPI, as all the MFC control bars
 * do, so they do not follow the DPI of the monitor.
 *
 * @param wParam - the new DPI of the window: the low word is the horizontal DPI and the high word is the vertical DPI
 * (the two are equal); it is not used, because the DPI is read from the window when it is needed
 * @param lParam - a pointer to the RECT with the position and the size that Windows suggests for the window
 * @return always 0, which tells Windows that the message has been handled
 */
LRESULT CMainFrame::OnDpiChanged(WPARAM /*wParam*/, LPARAM lParam)
{
	const RECT* pSuggestedRect = reinterpret_cast<const RECT*>(lParam);
	if (pSuggestedRect != nullptr)
	{
		// the new size does not change the order of the windows, and the window does not take the focus
		SetWindowPos(nullptr, pSuggestedRect->left, pSuggestedRect->top, pSuggestedRect->right - pSuggestedRect->left,
			pSuggestedRect->bottom - pSuggestedRect->top, SWP_NOZORDER | SWP_NOACTIVATE);
	}
	LoadTrayIcons();
	return 0L;
}

/**
 * OnTimer - handles WM_TIMER: starts a new check of the links every TIMER_INTERVAL milliseconds
 *
 * A new check is started only if the previous one has finished, because RefreshList() cancels a check that is still
 * running. The timer is stopped while the tick is handled and it is started again at the end, so the next tick comes
 * TIMER_INTERVAL milliseconds after this one has been handled.
 *
 * @param nIDEvent - the ID of the timer that fired
 */
void CMainFrame::OnTimer(UINT_PTR nIDEvent)
{
	// TODO: Add your message handler code here and/or call default
	if (nIDEvent == m_nTimerID)
	{
		// stop the timer while the tick is handled, and start it again at the end
		VERIFY(KillTimer(m_nTimerID));
		// start a new check only if the previous one has finished
		if (!m_pLinkView->IsRefreshing())
			OnLinkRefresh();
		m_nTimerID = SetTimer(1, TIMER_INTERVAL, nullptr);
	}

	CFrameWndEx::OnTimer(nIDEvent);
}

/**
 * OnLinkRefresh - handles ID_REFRESH (the Refresh button of the ribbon bar), and OnTimer() calls it too: starts a
 * check of all the links
 *
 * The tray icon goes back to the icon of the program, which means that a check is under way. The check runs in the
 * background, because RefreshList() does not wait for it; the link view calls OnRefreshCompleted() when it is over.
 */
void CMainFrame::OnLinkRefresh()
{
	// the icon of the program shows that a check is under way
	m_pTrayIcon.SetIcon(m_hIcons[0]);
	ASSERT_VALID(m_pLinkView);
	// start the check; it goes on in the background
	VERIFY(m_pLinkView->RefreshList());
}

/**
 * OnRefreshCompleted - shows the result of a check of the links in the tray icon
 *
 * The link view calls it when all the links of a refresh have been checked. The tray icon becomes the happy icon if
 * no link has failed, and the sad icon if at least one of them failed.
 */
void CMainFrame::OnRefreshCompleted()
{
	ASSERT_VALID(m_pLinkView);
	// the happy icon if no link has failed its check, the sad icon otherwise
	m_pTrayIcon.SetIcon(m_pLinkView->IsVerified() ? m_hIcons[1] : m_hIcons[2]);
}

/**
 * OnLinkInsert - handles ID_INSERT (the Add button of the ribbon bar): lets the user add a link
 *
 * The link view shows its dialog for the new link, which is not checked until the next refresh. The list of links is
 * saved afterwards, because the view does not save it by itself.
 */
void CMainFrame::OnLinkInsert()
{
	ASSERT_VALID(m_pLinkView);
	VERIFY(m_pLinkView->InsertLink());
	// the view does not write the change to the configuration file, so save the list of links here
	VERIFY(m_pLinkView->SaveConfig());
}

/**
 * OnLinkModify - handles ID_MODIFY (the Modify button of the ribbon bar): lets the user edit the selected link
 *
 * The button is available only when a link is selected (see OnUpdateModify()), because ModifyLink() fails when nothing
 * is selected. The list of links is saved afterwards.
 */
void CMainFrame::OnLinkModify()
{
	ASSERT_VALID(m_pLinkView);
	VERIFY(m_pLinkView->ModifyLink());
	// save the list of links, with the changes of the user
	VERIFY(m_pLinkView->SaveConfig());
}

/**
 * OnUpdateModify - enables the Modify button (ID_MODIFY) of the ribbon bar only when a link is selected
 *
 * @param pCmdUI - the user interface item to update
 */
void CMainFrame::OnUpdateModify(CCmdUI* pCmdUI)
{
	ASSERT_VALID(m_pLinkView);
	pCmdUI->Enable(m_pLinkView->IsSelected());
}

/**
 * OnLinkRemove - handles ID_REMOVE (the Delete button of the ribbon bar): deletes the selected link
 *
 * The button is available only when a link is selected (see OnUpdateRemove()), because DeleteLink() fails when nothing
 * is selected. The list of links is saved afterwards.
 */
void CMainFrame::OnLinkRemove()
{
	ASSERT_VALID(m_pLinkView);
	VERIFY(m_pLinkView->DeleteLink());
	// save the list of links, without the deleted link
	VERIFY(m_pLinkView->SaveConfig());
}

/**
 * OnUpdateRemove - enables the Delete button (ID_REMOVE) of the ribbon bar only when a link is selected
 *
 * @param pCmdUI - the user interface item to update
 */
void CMainFrame::OnUpdateRemove(CCmdUI* pCmdUI)
{
	ASSERT_VALID(m_pLinkView);
	pCmdUI->Enable(m_pLinkView->IsSelected());
}

/**
 * OnShowApplication - handles IDC_SHOW_APPLICATION (tray menu): shows the main window
 *
 * A double click on the tray icon runs this command too, because it is the default item of the tray menu.
 */
void CMainFrame::OnShowApplication()
{
	// The one and only window has been initialized, so show and update it
	ShowWindow(SW_SHOW);
	UpdateWindow();
}

/**
 * OnHideApplication - handles IDC_HIDE_APPLICATION (tray menu): hides the main window
 *
 * The program keeps running in the tray, and the periodic check of the links goes on.
 */
void CMainFrame::OnHideApplication()
{
	// The one and only window has been initialized, so hide and update it
	ShowWindow(SW_HIDE);
	UpdateWindow();
}

/**
 * OnStartupApps - handles IDC_STARTUP_APPS (tray menu): adds the program to the Startup Apps of the current user,
 * or removes it if it is already there
 *
 * The program is listed as the value "IntelliLink" in the Run key of the current user, which makes Windows start
 * it when the user signs in. The path of the program is stored in quotes, so that a path with spaces works.
 * A message box tells the user what has been done; a failure is silent.
 */
void CMainFrame::OnStartupApps()
{
	HKEY regValue;
	TCHAR lpszApplicationBuffer[MAX_PATH + 1] = { 0, };
	// get the full path of the executable of this program
	if (GetModuleFileName(nullptr, lpszApplicationBuffer, MAX_PATH) > 0)
	{
		// const DWORD nApplicationLength = _tcslen(lpszApplicationBuffer) * sizeof(TCHAR);
		// the Run key of the current user lists the programs that Windows starts when the user signs in
		if (RegOpenKeyEx(HKEY_CURRENT_USER, _T("Software\\Microsoft\\Windows\\CurrentVersion\\Run"), 0, KEY_ALL_ACCESS, &regValue) == ERROR_SUCCESS)
		{
			// the value can be deleted only if the program is already listed: remove it and tell the user
			if (RegDeleteValue(regValue, _T("IntelliLink")) == ERROR_SUCCESS)
			{
				MessageBox(_T("This application has been removed successfully from Startup Apps!"), nullptr, MB_OK | MB_ICONINFORMATION);
			}
			else
			{
				// nothing was deleted, so the program was not listed: add it, with its path in quotes
				// so that a path with spaces works
				std::wstring quoted(_T("\""));
				quoted += lpszApplicationBuffer;
				quoted += _T("\"");
				// the size of the text in bytes, without the end of string character
				const size_t length = quoted.length() * sizeof(TCHAR);
				if (RegSetValueEx(regValue, _T("IntelliLink"), 0, REG_SZ, (LPBYTE)quoted.c_str(), (DWORD)length) == ERROR_SUCCESS)
				{
					MessageBox(_T("This application has been added successfully to Startup Apps!"), nullptr, MB_OK | MB_ICONINFORMATION);
				}
			}
			// close the key, whether or not the value has been changed
			RegCloseKey(regValue);
		}
	}
}

/**
 * OnWebsiteReview - handles IDC_WEBSITE_REVIEW (ribbon bar and tray menu): opens the Website Review web site in the
 * default browser
 *
 * The "open" verb of ShellExecute() runs the default action for a web address, which is to show it in the default
 * browser. The result of the call is not checked, so nothing happens if the address cannot be opened. The commands
 * below that open a web page work the same way.
 */
void CMainFrame::OnWebsiteReview()
{
	::ShellExecute(GetSafeHwnd(), _T("open"), _T("https://www.website-review.ro/"), nullptr, nullptr, SW_SHOW);
}

/**
 * OnWebmasterTools - handles IDC_WEBMASTER_TOOLS (ribbon bar and tray menu): opens the Webmaster Tools web site in
 * the default browser
 */
void CMainFrame::OnWebmasterTools()
{
	::ShellExecute(GetSafeHwnd(), _T("open"), _T("https://www.webmaster-tools.ro/"), nullptr, nullptr, SW_SHOW);
}

/**
 * OnTwitter - handles IDC_TWITTER: opens the X (Twitter) profile of the author in the default browser
 */
void CMainFrame::OnTwitter()
{
	::ShellExecute(GetSafeHwnd(), _T("open"), _T("https://x.com/stefanmihaimoga"), nullptr, nullptr, SW_SHOW);
}

/**
 * OnLinkedin - handles IDC_LINKEDIN: opens the LinkedIn profile of the author in the default browser
 */
void CMainFrame::OnLinkedin()
{
	::ShellExecute(GetSafeHwnd(), _T("open"), _T("https://www.linkedin.com/in/stefanmihaimoga/"), nullptr, nullptr, SW_SHOW);
}

/**
 * OnFacebook - handles IDC_FACEBOOK: opens the Facebook profile of the author in the default browser
 */
void CMainFrame::OnFacebook()
{
	::ShellExecute(GetSafeHwnd(), _T("open"), _T("https://www.facebook.com/stefanmihaimoga"), nullptr, nullptr, SW_SHOW);
}

/**
 * OnInstagram - handles IDC_INSTAGRAM: opens the Instagram profile of the author in the default browser
 */
void CMainFrame::OnInstagram()
{
	::ShellExecute(GetSafeHwnd(), _T("open"), _T("https://www.instagram.com/stefanmihaimoga/"), nullptr, nullptr, SW_SHOW);
}

/**
 * OnIssues - handles IDC_ISSUES: opens the issues of the project on GitHub in the default browser
 */
void CMainFrame::OnIssues()
{
	::ShellExecute(GetSafeHwnd(), _T("open"), _T("https://github.com/mihaimoga/IntelliLink/issues"), nullptr, nullptr, SW_SHOW);
}

/**
 * OnDiscussions - handles IDC_DISCUSSIONS: opens the discussions of the project on GitHub in the default browser
 */
void CMainFrame::OnDiscussions()
{
	::ShellExecute(GetSafeHwnd(), _T("open"), _T("https://github.com/mihaimoga/IntelliLink/discussions"), nullptr, nullptr, SW_SHOW);
}

/**
 * OnWiki - handles IDC_WIKI: opens the wiki of the project on GitHub in the default browser
 */
void CMainFrame::OnWiki()
{
	::ShellExecute(GetSafeHwnd(), _T("open"), _T("https://github.com/mihaimoga/IntelliLink/wiki"), nullptr, nullptr, SW_SHOW);
}

/**
 * OnUserManual - handles IDC_USER_MANUAL (help drop-down of the ribbon bar): shows the user manual
 *
 * A modal dialog shows the manual, the page at USER_MANUAL_URL, in an embedded Microsoft Edge WebView2 browser.
 * The main window does not accept input until the dialog is closed.
 */
void CMainFrame::OnUserManual()
{
	CWebBrowserDlg dlgWebBrowser(this);
	// DoModal() returns when the user closes the dialog
	dlgWebBrowser.DoModal();
}

/**
 * OnCheckForUpdates - handles IDC_CHECK_FOR_UPDATES (help drop-down of the ribbon bar): checks for a new version
 *
 * A modal dialog does the check (see CCheckForUpdatesDlg), and the main window does not accept input until the
 * dialog is closed. If a new version is found and its installer is launched, the dialog closes and the program
 * quits, so that the installer can replace the files of the program.
 */
void CMainFrame::OnCheckForUpdates()
{
	CCheckForUpdatesDlg dlgCheckForUpdates(this);
	// DoModal() returns when the dialog is closed
	dlgCheckForUpdates.DoModal();
}
