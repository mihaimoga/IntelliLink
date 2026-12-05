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
 * @file MainFrame.h
 * @brief Declares CMainFrame, the main window of IntelliLink: the ribbon bar, the status bar, the link view and the
 * tray icon.
 */

#pragma once

#include "LinkView.h"
#include "NTray.h"

/** the time between two automatic checks of the links, in milliseconds */
#define TIMER_INTERVAL (10 * 60 * 1000) /* 10 minutes */

/**
 * CMainFrame - the main window of IntelliLink
 *
 * The client area of the frame is filled by the link view (CLinkView), which shows the links and checks them. The
 * ribbon bar with the commands of the program is above it and the status bar, which shows the progress of the check,
 * is below it. The frame also owns the icon of the program in the notification area of the taskbar (the system tray)
 * and a timer that starts a new check of all the links every TIMER_INTERVAL milliseconds.
 *
 * The frame does not work with the links itself: the commands of the ribbon and of the tray menu are passed to the
 * link view, or they open a dialog (the user manual, the check for updates) or a web page in the browser.
 *
 * The implementation is in MainFrame.cpp.
 */
class CMainFrame : public CFrameWndEx
{
	
public:
	/**
	 * Creates the frame object
	 *
	 * Initializes the members and loads the three icons of the tray icon. The window itself is created later, by
	 * LoadFrame() in CIntelliLinkApp::InitInstance().
	 */
	CMainFrame();
protected: 
	DECLARE_DYNAMIC(CMainFrame)

// Attributes
public:
	/**
	 * the icons of the tray icon: [0] is the icon of the program (the start state, and while the links are being
	 * checked), [1] is the happy icon (all the links are verified), [2] is the sad icon (at least one link failed)
	 */
	HICON m_hIcons[3];
	/** the icon of the program in the notification area of the taskbar (the system tray), with its popup menu */
	CTrayNotifyIcon m_pTrayIcon;

// Operations
public:
	/**
	 * OnRefreshCompleted - shows the result of a check of the links in the tray icon
	 *
	 * The link view calls it when all the links of a refresh have been checked. The tray icon becomes the happy icon
	 * if all the links are verified, and the sad icon if at least one of them failed.
	 */
	void OnRefreshCompleted();

// Overrides
public:
	/**
	 * PreCreateWindow - sets the window class and the style of the frame before its window is created
	 *
	 * @param cs - the creation parameters of the window
	 * @return TRUE to go on with the creation of the window
	 */
	virtual BOOL PreCreateWindow(CREATESTRUCT& cs);
	/**
	 * OnCmdMsg - routes the commands: the link view gets the first chance to handle a command, then the frame
	 *
	 * @param nID - the ID of the command
	 * @param nCode - the notification code
	 * @param pExtra - depends on nCode
	 * @param pHandlerInfo - if it is not null, it receives the handler of the command instead of the command being run
	 * @return TRUE if the command has been handled
	 */
	virtual BOOL OnCmdMsg(UINT nID, int nCode, void* pExtra, AFX_CMDHANDLERINFO* pHandlerInfo);
	/**
	 * SetStatusBarText - shows a text in the status bar
	 *
	 * The link view uses it to report the progress of a check of the links.
	 *
	 * @param strMessage - the text to show
	 * @return TRUE if the text was shown, FALSE if the status bar has not been created yet
	 */
	BOOL SetStatusBarText(CString strMessage);

// Implementation
public:
	/** Destroys the frame object */
	virtual ~CMainFrame();
#ifdef _DEBUG
	/** AssertValid - checks that the object is in a valid state (debug build only) */
	virtual void AssertValid() const;
	/** Dump - writes the state of the object to the dump context (debug build only) */
	virtual void Dump(CDumpContext& dc) const;
#endif

protected:  // control bar embedded members
	/** the ribbon bar with the commands of the program (it is loaded from the resource IDR_RIBBON) */
	CMFCRibbonBar     m_wndRibbonBar;
	/** the application button of the ribbon bar; it is kept hidden, and the ribbon bar owns it and deletes it */
	CMFCRibbonApplicationButton* m_MainButton;
	/** not used at the moment */
	CMFCToolBarImages m_PanelImages;
	/** the status bar, with one pane that shows the progress of the check of the links */
	CMFCRibbonStatusBar  m_wndStatusBar;
	// CChildView    m_wndView;
	/**
	 * the link view in the client area of the frame; null until OnCreateClient() creates it. A view deletes itself
	 * when its window is destroyed, so it must not be deleted through this pointer.
	 */
	CLinkView*	m_pLinkView;
	/** the ID of the timer that starts the periodic check of the links; it is 0 until OnCreate() creates the timer */
	UINT_PTR m_nTimerID;

	/**
	 * LoadTrayIcons - loads the three icons of the tray icon (m_hIcons) at the size that fits the DPI of the taskbar
	 *
	 * The constructor calls it, and OnDpiChanged() calls it again when the DPI changes. If the tray icon shows one of the
	 * icons, it shows the same icon again, loaded for the new DPI.
	 */
	void LoadTrayIcons();

// Generated message map functions
protected:
	/**
	 * OnCreate - handles WM_CREATE: builds the user interface of the frame
	 *
	 * The base class creates the link view first (it calls OnCreateClient()); then the ribbon bar, the status bar, the
	 * tray icon and the timer are created.
	 *
	 * @param lpCreateStruct - the creation parameters of the window
	 * @return 0 to go on with the creation of the window, -1 to cancel it
	 */
	afx_msg int OnCreate(LPCREATESTRUCT lpCreateStruct);
	/**
	 * OnCreateClient - creates the link view in the client area of the frame
	 *
	 * @param lpcs - the creation parameters of the window
	 * @param pContext - the creation context that the framework gives; the view is created with a context of its own
	 * @return TRUE to go on with the creation of the window (the result of the base class)
	 */
	virtual BOOL OnCreateClient(LPCREATESTRUCT lpcs, CCreateContext* pContext);
	/** OnDestroy - handles WM_DESTROY: removes the tray icon before the window is destroyed */
	afx_msg void OnDestroy();
	/**
	 * OnSetFocus - handles WM_SETFOCUS: gives the focus to the link view
	 *
	 * @param pOldWnd - the window that lost the focus; not used
	 */
	afx_msg void OnSetFocus(CWnd *pOldWnd);
	/**
	 * OnTrayNotification - handles WM_TRAYNOTIFY, the message that the tray icon sends when the user uses it
	 *
	 * @param wParam - the ID of the tray icon
	 * @param lParam - the mouse message that happened over the icon
	 * @return always 0
	 */
	afx_msg LRESULT OnTrayNotification(WPARAM wParam, LPARAM lParam);
	/**
	 * OnDpiChanged - handles WM_DPICHANGED: the DPI of the monitor of the window has changed
	 *
	 * The window is moved and resized to the rectangle that Windows suggests for the new DPI, and the tray icons are
	 * loaded again for the DPI of the taskbar.
	 *
	 * @param wParam - the new DPI of the window: the low word is the horizontal DPI, the high word is the vertical DPI
	 * @param lParam - a pointer to the RECT with the position and the size that Windows suggests for the window
	 * @return always 0, which tells Windows that the message has been handled
	 */
	afx_msg LRESULT OnDpiChanged(WPARAM wParam, LPARAM lParam);
	/**
	 * OnTimer - handles WM_TIMER: every TIMER_INTERVAL milliseconds the links are checked again
	 *
	 * If the previous check is still running, that tick of the timer is skipped. The timer is restarted afterwards.
	 *
	 * @param nIDEvent - the ID of the timer that fired
	 */
	afx_msg void OnTimer(UINT_PTR nIDEvent);

	/** OnLinkRefresh - handles ID_REFRESH (and the timer): starts a new check of all the links */
	afx_msg void OnLinkRefresh();
	/** OnLinkInsert - handles ID_INSERT: lets the user add a link, then saves the list of links */
	afx_msg void OnLinkInsert();
	/** OnLinkModify - handles ID_MODIFY: lets the user edit the selected link, then saves the list of links */
	afx_msg void OnLinkModify();
	/**
	 * OnUpdateModify - enables ID_MODIFY only when a link is selected
	 *
	 * @param pCmdUI - the user interface item to update
	 */
	afx_msg void OnUpdateModify(CCmdUI* pCmdUI);
	/** OnLinkRemove - handles ID_REMOVE: deletes the selected link, then saves the list of links */
	afx_msg void OnLinkRemove();
	/**
	 * OnUpdateRemove - enables ID_REMOVE only when a link is selected
	 *
	 * @param pCmdUI - the user interface item to update
	 */
	afx_msg void OnUpdateRemove(CCmdUI* pCmdUI);
	/**
	 * OnShowApplication - handles IDC_SHOW_APPLICATION (tray menu): shows the main window
	 *
	 * A double click on the tray icon runs this command too, because it is the default item of the tray menu.
	 */
	afx_msg void OnShowApplication();
	/**
	 * OnHideApplication - handles IDC_HIDE_APPLICATION (tray menu): hides the main window
	 *
	 * The program keeps running in the tray.
	 */
	afx_msg void OnHideApplication();
	/**
	 * OnStartupApps - handles IDC_STARTUP_APPS (tray menu): adds the program to the Startup Apps of the current user,
	 * or removes it if it is already there
	 */
	afx_msg void OnStartupApps();
	/** OnWebsiteReview - handles IDC_WEBSITE_REVIEW: opens the Website Review web page in the browser */
	afx_msg void OnWebsiteReview();
	/** OnWebmasterTools - handles IDC_WEBMASTER_TOOLS: opens the Webmaster Tools web page in the browser */
	afx_msg void OnWebmasterTools();
	/** OnTwitter - handles IDC_TWITTER: opens the page of the author on X (Twitter) in the browser */
	afx_msg void OnTwitter();
	/** OnLinkedin - handles IDC_LINKEDIN: opens the page of the author on LinkedIn in the browser */
	afx_msg void OnLinkedin();
	/** OnFacebook - handles IDC_FACEBOOK: opens the page of the author on Facebook in the browser */
	afx_msg void OnFacebook();
	/** OnInstagram - handles IDC_INSTAGRAM: opens the page of the author on Instagram in the browser */
	afx_msg void OnInstagram();
	/** OnIssues - handles IDC_ISSUES: opens the Issues page of the project on GitHub in the browser */
	afx_msg void OnIssues();
	/** OnDiscussions - handles IDC_DISCUSSIONS: opens the Discussions page of the project on GitHub in the browser */
	afx_msg void OnDiscussions();
	/** OnWiki - handles IDC_WIKI: opens the Wiki page of the project on GitHub in the browser */
	afx_msg void OnWiki();
	/** OnUserManual - handles IDC_USER_MANUAL: shows the user manual in a dialog with an embedded web browser */
	afx_msg void OnUserManual();
	/** OnCheckForUpdates - handles IDC_CHECK_FOR_UPDATES: shows the dialog that checks for a newer version */
	afx_msg void OnCheckForUpdates();

	DECLARE_MESSAGE_MAP()
};
