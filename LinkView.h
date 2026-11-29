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
 * @file LinkView.h
 * @brief Declares CLinkView, the view that lists the links and keeps them checked in the background.
 */

#pragma once

#include "MFCListView.h"
#include "LinkList.h"

/** The main frame window; it owns the status bar and the tray icon that report on the links. */
class CMainFrame;

/**
 * The worker threads that check the links of one refresh.
 *
 * Only declared here: the class is private to LinkView.cpp, which is why CLinkView defines its
 * constructor and destructor there.
 */
class CLinkVerifier;

// CLinkView view

/**
 * CLinkView - the view that lists the links and keeps them checked in the background
 *
 * The list has five columns: Source URL, Target URL, URL Name, Page Rank and Status. The status is
 * "Checking..." while a link waits for its check, then "Verified" (the source page contains the
 * link) or "Error" (it does not, or the page could not be read). "Unknown" is shown for a link that
 * was added or edited after the check started, and for every link when no check could be started.
 * Each list item carries the ID of its link as item data, which is how it is matched with the
 * CLinkSnapshot.
 *
 * Threading: RefreshList() never blocks the UI thread. It starts worker threads that check private
 * copies of the links and post MSG_LINK_VERIFIED to this window; OnLinkVerified() applies the
 * results on the UI thread. The list control and the snapshot are therefore only ever touched by
 * the UI thread.
 */
class CLinkView : public CMFCListView
{
	DECLARE_DYNCREATE(CLinkView)

public:
	/**
	 * Creates the view and gives the list control the link snapshot it needs to sort by status.
	 *
	 * Defined in LinkView.cpp (like the destructor), where CLinkVerifier is a complete type; the
	 * std::unique_ptr member that holds it needs the complete type to be created and destroyed.
	 */
	CLinkView();

	/**
	 * Destroys the view. The background checks have already been stopped by OnDestroy().
	 */
	virtual ~CLinkView();

public:
#ifdef _DEBUG
	/** Debug builds only: validates the view with the MFC diagnostics. */
	virtual void AssertValid() const;
#ifndef _WIN32_WCE
	/** Debug builds only: writes the state of the view to the dump context. */
	virtual void Dump(CDumpContext& dc) const;
#endif
#endif

public:
	/**
	 * OnInitialUpdate - one time setup of the list control
	 *
	 * Turns on double buffering, full row selection and grid lines, creates the five columns with the
	 * widths saved by the previous session, loads the links from the configuration file and starts a
	 * refresh. The setup runs only once, even if the framework calls this again.
	 */
	virtual void OnInitialUpdate();

	/**
	 * OnDestroy - stops the background checks before the window goes away
	 *
	 * The worker threads post their results to this window, so they are cancelled and joined first.
	 */
	afx_msg void OnDestroy();

	/**
	 * OnSize - keeps the columns proportional to the new width of the view (see ResizeListCtrl)
	 *
	 * @param nType - the kind of resizing (SIZE_MAXIMIZED, SIZE_MINIMIZED, SIZE_RESTORED, ...)
	 * @param cx - the new width of the client area
	 * @param cy - the new height of the client area
	 */
	afx_msg void OnSize(UINT nType, int cx, int cy);

	/**
	 * OnDblClickEntry - NM_DBLCLK handler of the list control; edits the link that was double-clicked
	 *
	 * @param pNMHDR - the notification, in fact an NMITEMACTIVATE whose iItem is the clicked item (-1 if none)
	 * @param pResult - set to 0
	 */
	afx_msg void OnDblClickEntry(NMHDR *pNMHDR, LRESULT *pResult);

	/**
	 * OnLinkVerified - MSG_LINK_VERIFIED handler; shows the results that the worker threads reported
	 *
	 * One message can stand for many results: the threads post a new message only after this handler
	 * has collected the previous ones.
	 *
	 * @param wParam - not used
	 * @param lParam - not used
	 * @return always 0
	 */
	afx_msg LRESULT OnLinkVerified(WPARAM wParam, LPARAM lParam);

	/**
	 * PreTranslateMessage - lets the base class see the message before it is dispatched
	 *
	 * @param pMsg - the message
	 * @return nonzero if the message was handled and must not be dispatched
	 */
	virtual BOOL PreTranslateMessage(MSG* pMsg);

public:
	/**
	 * ResizeListCtrl - lays the columns out proportionally to the width of the list
	 *
	 * Source URL, Target URL and URL Name get a quarter of the usable width each (the client width
	 * without the vertical scroll bar), Page Rank gets half of what is left and Status the rest. Every
	 * width is also saved in the application settings, where OnInitialUpdate reads it at the next start.
	 */
	void ResizeListCtrl();

	/**
	 * DoubleClickEntry - edits a link in the properties dialog
	 *
	 * When the user confirms the dialog, the link in the snapshot and its list item are updated, the
	 * list is sorted again and the configuration file is written (see SaveConfig()).
	 *
	 * @param nListItem - index of the list item that shows the link
	 * @throws std::runtime_error if a string cannot be converted to UTF-8 while the file is written
	 */
	void DoubleClickEntry(int nListItem);

	/**
	 * RefreshList - reloads the list from the snapshot and starts checking every link in the background
	 *
	 * Never waits for a web page. The list is filled at once with the status "Checking..." and a few
	 * worker threads check the links; OnLinkVerified() shows each result as soon as it arrives, the
	 * status bar shows the progress and, once the last result is in, the main frame updates the tray
	 * icon (CMainFrame::OnRefreshCompleted). A refresh that is still running is cancelled and replaced.
	 *
	 * The selected link stays selected (it is matched by its source URL) and the list is sorted by
	 * the source URL.
	 *
	 * @return always true
	 */
	bool RefreshList();

	/** @return true while the links of the last RefreshList() are still being checked */
	bool IsRefreshing() const { return m_pVerifier != nullptr; }

	/**
	 * InsertLink - asks the user for a new link and adds it to the snapshot and to the list
	 *
	 * The new link has the status "Unknown" and is not checked before the next refresh. The change is
	 * not written to the configuration file here.
	 *
	 * @return always true, also when the user cancels the dialog
	 */
	bool InsertLink();

	/**
	 * ModifyLink - edits the selected link (see DoubleClickEntry)
	 *
	 * @return true if a link was selected, false if nothing is selected
	 */
	bool ModifyLink();

	/**
	 * DeleteLink - deletes the selected link from the snapshot and from the list
	 *
	 * A check of that link that is still running is not cancelled; its result is ignored when it
	 * arrives. The change is not written to the configuration file here.
	 *
	 * @return true if a link was deleted, false if nothing is selected
	 */
	bool DeleteLink();

	/** @return true if a link is selected in the list */
	bool IsSelected();

	/**
	 * IsVerified - tells whether every link of the last refresh was found on its source page
	 *
	 * It turns false as soon as one check fails, so the answer is final only when IsRefreshing() is false.
	 *
	 * @return true if no link has failed its check
	 */
	bool IsVerified();

	/**
	 * LoadConfig - loads the links of the snapshot from the configuration file
	 *
	 * The list is not updated; call RefreshList() for that.
	 *
	 * @return the result of CLinkSnapshot::LoadConfig()
	 */
	bool LoadConfig();

	/**
	 * SaveConfig - writes the links of the snapshot to the configuration file
	 *
	 * @return the result of CLinkSnapshot::SaveConfig()
	 */
	bool SaveConfig();

public:
	/** true once OnInitialUpdate has set up the list control */
	bool m_bInitialized;
	/** false as soon as a link of the current refresh fails its check; see IsVerified() */
	bool m_bIsVerified;
	/**
	 * the main frame that shows the progress and the outcome; CMainFrame sets it right after the view
	 * has been created, so it is still null during the first OnInitialUpdate
	 */
	CMainFrame* m_pMainFrame;
	/** the links shown in the list; a member object, not a pointer */
	CLinkSnapshot m_pLinkSnapshot;

protected:
	/**
	 * FindListItem - finds the list item that shows a link, wherever the sorting has put it
	 *
	 * @param dwLinkID - identifier of the link
	 * @return the index of the list item, or -1 if the link is not in the list
	 */
	int FindListItem(DWORD dwLinkID);

	/**
	 * ReportProgress - shows in the status bar how far the check of the links has come
	 *
	 * Does nothing as long as the main frame has not been attached to the view.
	 */
	void ReportProgress();

	/**
	 * StopVerification - cancels the checks that are still running and waits for the threads to end
	 */
	void StopVerification();

	/**
	 * FinishRefresh - ends a refresh: stops the verifier, shows the outcome in the status bar and
	 * tells the main frame, which then updates the tray icon
	 */
	void FinishRefresh();

	/** the worker threads of the refresh in progress; not null while the links of the last refresh are still being checked */
	std::unique_ptr<CLinkVerifier> m_pVerifier;
	/** how many links the last refresh has to check */
	size_t m_nTotal;
	/** how many of them have been reported back, including those that were edited or deleted meanwhile */
	size_t m_nChecked;
	/** how many of the reported ones were found on their source page */
	size_t m_nVerified;

	DECLARE_MESSAGE_MAP()
};
