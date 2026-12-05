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
 * @file LinkView.cpp
 * @brief Implementation of CLinkView, the list view of the hyperlinks, and of CLinkVerifier, the worker
 *        threads that check the links in the background.
 */

#include "stdafx.h"
#include "IntelliLink.h"
#include "LinkView.h"
#include "MainFrame.h"
#include "LinkPropertiesDlg.h"
#include "Messages.h"
#include "DpiHelper.h"

/** the index of the Status column; the others are 0 Source URL, 1 Target URL, 2 URL Name and 3 Page Rank */
static constexpr int STATUS_COLUMN = 4;

// CLinkVerifier

/**
 * CLinkVerifier - checks the links of one refresh on a few background threads
 *
 * The class exists only in this file; CLinkView holds it behind a std::unique_ptr.
 *
 *   - RefreshList() hands over one job for every link: the ID of the link and a private copy of it. The
 *     threads only work on these copies, never on the snapshot, which belongs to the UI thread.
 *   - Up to MAX_THREADS threads (std::jthread) claim the jobs one after the other from a shared counter and
 *     run CLinkData::IsValidLink on the copy.
 *   - Every finished check is stored as a result, and the view is told with the posted message
 *     MSG_LINK_VERIFIED. Only one message is on its way at a time: the view collects all the results that
 *     have come in (TakeResults) and the next result posts a new message. The message queue of the UI
 *     thread therefore stays short, however many links there are.
 *   - Stop(), which the destructor calls as well, cancels the downloads in progress and waits until all the
 *     threads have ended. After that nothing is posted to the window any more.
 *
 * Start(), Stop(), TakeResults(), GetJobCount() and GetJob() are meant for the thread that owns the
 * verifier, the UI thread; Work() and Post() run on the worker threads.
 */
class CLinkVerifier
{
public:
	/** One link to check */
	struct SJob
	{
		/** the ID of the link in the snapshot; it ties the result to the link and to its list item */
		DWORD dwLinkID;
		/** the private copy of the link that is checked; the view compares it with the link in the snapshot to see whether the link was edited meanwhile */
		std::unique_ptr<CLinkData> pLinkData;
	};

	/** The outcome of one check */
	struct SResult
	{
		/** the index of the job that was checked */
		size_t nJob;
		/** true if the link was found on its source page */
		bool bValid;
	};

	/** Takes over the jobs; the threads are started by Start() */
	CLinkVerifier(HWND hWnd, std::vector<SJob> arrJobs);
	/** Cancels the checks that are still running and waits for the threads to end */
	~CLinkVerifier();
	// The threads, the mutex and the jobs belong to one verifier, so it cannot be copied
	CLinkVerifier(const CLinkVerifier&) = delete;
	CLinkVerifier& operator=(const CLinkVerifier&) = delete;

	/** Starts the worker threads */
	bool Start();
	/** Cancels the downloads in progress and waits until every thread has ended */
	void Stop();
	/** Hands over the results that came in since the last call */
	std::vector<SResult> TakeResults();
	/** @return the number of jobs the verifier was given */
	size_t GetJobCount() const { return m_arrJobs.size(); }
	/**
	 * @param nJob - the index of the job, as reported in an SResult
	 * @return the job; once its result has been reported the worker thread is done with it, so the view may read it
	 */
	const SJob& GetJob(size_t nJob) const { return m_arrJobs[nJob]; }

private:
	/** The body of every worker thread: claims the jobs one by one and checks them */
	void Work(std::stop_token stopToken);
	/** Stores the result of a check and tells the view that results are waiting */
	void Post(size_t nJob, bool bValid);

	/** the most worker threads that run at the same time; it matches the number of connections to one server that WinINet is allowed to open */
	static constexpr size_t MAX_THREADS = CLinkData::MAX_PARALLEL_CHECKS;

	/** the window that gets MSG_LINK_VERIFIED */
	const HWND m_hWnd;
	/** the links to check; the list itself never changes after construction, so it can be read without a lock */
	std::vector<SJob> m_arrJobs;
	/** the index of the next job that no thread has taken yet */
	std::atomic<size_t> m_nNextJob;
	/** guards m_arrResults and m_bNotified */
	std::mutex m_mutex;
	/** the results that were reported but not collected yet; guarded by m_mutex */
	std::vector<SResult> m_arrResults;
	/** true while a MSG_LINK_VERIFIED is on its way to the view, so that no second one is posted; guarded by m_mutex */
	bool m_bNotified;
	/** the worker threads; declared last, so that they end before anything they use goes away */
	std::vector<std::jthread> m_arrThreads;
};

/**
 * CLinkVerifier - takes over the jobs; the threads are started by Start()
 *
 * @param hWnd - the window that gets MSG_LINK_VERIFIED; the view stops the verifier before the window is destroyed
 * @param arrJobs - the links to check, moved into the verifier
 */
CLinkVerifier::CLinkVerifier(HWND hWnd, std::vector<SJob> arrJobs)
	: m_hWnd(hWnd), m_arrJobs(std::move(arrJobs)), m_nNextJob(0), m_bNotified(false)
{
	// Room for every result up front: each job is reported at most once, so Post() never has to allocate and cannot fail
	m_arrResults.reserve(m_arrJobs.size());
}

/**
 * ~CLinkVerifier - cancels the checks that are still running and waits for the threads to end
 */
CLinkVerifier::~CLinkVerifier()
{
	Stop();
}

/**
 * Start - starts the worker threads
 *
 * As many threads as there are jobs, but no more than MAX_THREADS. If the system cannot provide all of them,
 * the ones that did start do the whole work, only more slowly.
 *
 * @return false if not even one thread could be started
 */
bool CLinkVerifier::Start()
{
	// A thread without a job would only start and end at once
	const size_t nThreads = (m_arrJobs.size() < MAX_THREADS) ? m_arrJobs.size() : MAX_THREADS;
	try
	{
		m_arrThreads.reserve(nThreads);
		for (size_t nThread = 0; nThread < nThreads; ++nThread)
		{
			// A std::jthread passes its own stop token to a callable that takes one; this is how Stop() reaches Work()
			m_arrThreads.emplace_back([this](std::stop_token stopToken) { Work(stopToken); });
		}
	}
	catch (const std::exception&)
	{
		// The system could not create another thread (std::system_error) or ran out of memory: carry on with the threads that did start
	}
	return !m_arrThreads.empty();
}

/**
 * Stop - cancels the downloads in progress and waits until every thread has ended
 *
 * The stop request reaches CLinkData::IsValidLink through the stop token, which closes the connection of the
 * download in progress, so the threads do not wait for slow servers. Results that were reported but not
 * collected yet stay available to TakeResults(). Calling Stop() again does nothing.
 */
void CLinkVerifier::Stop()
{
	// Ask all of them first, so that the downloads are cancelled at the same time and not one after another
	for (std::jthread& thread : m_arrThreads)
	{
		thread.request_stop();
	}
	// Destroying a std::jthread joins it, so this waits until every thread has ended
	m_arrThreads.clear();
}

/**
 * TakeResults - hands over the results that came in since the last call
 *
 * Collecting the results also allows the next finished check to post a new MSG_LINK_VERIFIED.
 *
 * @return the results in the order in which the checks finished; empty if there are none
 */
std::vector<CLinkVerifier::SResult> CLinkVerifier::TakeResults()
{
	const std::lock_guard<std::mutex> lock(m_mutex);
	// A copy, not a move: clearing the original keeps the room that the constructor reserved, which Post() relies on
	std::vector<SResult> arrResults(m_arrResults);
	m_arrResults.clear();
	// The results have been collected, so the next one posts a new message
	m_bNotified = false;
	return arrResults;
}

/**
 * Work - the body of every worker thread
 *
 * Claims the next job that no other thread has taken, checks the link and reports the result, until the jobs
 * run out or a stop is requested.
 *
 * @param stopToken - the stop token of the thread; Stop() requests the stop, and IsValidLink uses the token to
 *                    cancel the download in progress
 */
void CLinkVerifier::Work(std::stop_token stopToken)
{
	while (!stopToken.stop_requested())
	{
		// Claim a job; the counter is shared, so no two threads get the same one
		const size_t nJob = m_nNextJob.fetch_add(1);
		if (nJob >= m_arrJobs.size())
			break;

		bool bValid = false;
		try
		{
			// The slow part, which waits for the web server; it works on the private copy of the link
			bValid = m_arrJobs[nJob].pLinkData->IsValidLink(stopToken);
		}
		catch (...)
		{
			// A check that fails in an unexpected way counts as a link that could not be verified
		}

		// A check that was cut short says nothing about the link, so its result is discarded
		if (stopToken.stop_requested())
			break;
		Post(nJob, bValid);
	}
}

/**
 * Post - stores the result of a check and tells the view that results are waiting
 *
 * Called by the worker threads. Only one MSG_LINK_VERIFIED is on its way at any time: while the view has not
 * collected the results yet (TakeResults), further results are only stored. If PostMessage fails, the flag
 * stays clear, so that the next result tries again.
 *
 * @param nJob - the index of the job that was checked
 * @param bValid - true if the link was found on its source page
 */
void CLinkVerifier::Post(size_t nJob, bool bValid)
{
	const std::lock_guard<std::mutex> lock(m_mutex);
	// The room was reserved in the constructor, so this cannot throw
	m_arrResults.push_back({ nJob, bValid });

	// One message is enough for any number of results; the next one is posted once the view has collected them
	if (!m_bNotified)
		m_bNotified = (PostMessage(m_hWnd, MSG_LINK_VERIFIED, 0, 0) != FALSE);
}

// CLinkView

/** Provides the run-time class information and the dynamic creation that the framework needs to create the view */
IMPLEMENT_DYNCREATE(CLinkView, CMFCListView)

/**
 * CLinkView - sets the state to its starting values and connects the snapshot to the list control
 *
 * The constructor is defined here and not in the header because the std::unique_ptr<CLinkVerifier> member
 * needs the complete class, which only this file has. The view starts without a main frame: CMainFrame sets
 * m_pMainFrame right after the first OnInitialUpdate().
 */
CLinkView::CLinkView()
{
	m_bInitialized = false;
	m_bIsVerified = false;
	m_pMainFrame = nullptr;
	m_nTotal = 0;
	m_nChecked = 0;
	m_nVerified = 0;

	// Associate the link snapshot with the list control, which looks up the status of the links in it when it sorts the rows
	GetListCtrl().m_pLinkSnapshot = &m_pLinkSnapshot;
}

/**
 * ~CLinkView - nothing to release by hand
 *
 * The worker threads were stopped in OnDestroy(); the verifier and the snapshot clean up after themselves.
 * Like the constructor it is defined here, because destroying the std::unique_ptr<CLinkVerifier> needs the
 * complete class.
 */
CLinkView::~CLinkView()
{
}

/**
 * The message map of the view; the handlers are documented where they are defined below
 */
BEGIN_MESSAGE_MAP(CLinkView, CMFCListView)
	// The window was resized: keep the columns in proportion
	ON_WM_SIZE()
	// A row of the list control was double-clicked: edit the link
	ON_NOTIFY(NM_DBLCLK, ID_MFCLISTCTRL, OnDblClickEntry)
	// The worker threads have results waiting: show them
	ON_MESSAGE(MSG_LINK_VERIFIED, &CLinkView::OnLinkVerified)
	// The window is about to go away: stop the worker threads first
	ON_WM_DESTROY()
END_MESSAGE_MAP()

// CLinkView diagnostics

#ifdef _DEBUG
/**
 * AssertValid - checks the state of the object (Debug configuration only)
 *
 * There is nothing of its own to check; the base class does the work.
 */
void CLinkView::AssertValid() const
{
	CMFCListView::AssertValid();
}

#ifndef _WIN32_WCE
/**
 * Dump - writes the state of the object for debugging (Debug configuration only)
 *
 * There is nothing of its own to write; the base class does the work.
 *
 * @param dc - the dump context that receives the output
 */
void CLinkView::Dump(CDumpContext& dc) const
{
	CMFCListView::Dump(dc);
}
#endif
#endif //_DEBUG

// CLinkView message handlers

/**
 * OnInitialUpdate - sets up the list control and loads the saved links
 *
 * CMainFrame::OnCreateClient calls this once, after it has created and shown the view. The set-up runs only
 * once, even if the function were called again. It
 *   - gives the list control grid lines, full-row selection and double buffering,
 *   - creates the five columns with the widths that ResizeListCtrl() saved the last time (the default
 *     widths the first time the program runs), and
 *   - loads ConfigLink.xml and, if that worked, fills the list and starts checking the links (RefreshList()).
 *
 * CMainFrame sets m_pMainFrame only after this function has returned, so the first refresh cannot report to
 * the status bar and the tray icon yet; the results that arrive later do.
 */
void CLinkView::OnInitialUpdate()
{
	// The base class sets up the form view and its scrolling
	CMFCListView::OnInitialUpdate();

	// Ensure initialization only happens once
	if (!m_bInitialized)
	{
		m_bInitialized = true;

		// Configure list control extended styles for better appearance and functionality:
		// a grid, selection of whole rows, and double buffering, which avoids flicker while the rows are rebuilt
		GetListCtrl().SetExtendedStyle(GetListCtrl().GetExtendedStyle()
			| LVS_EX_DOUBLEBUFFER | LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);

		CRect rectClient;
		GetListCtrl().GetClientRect(&rectClient);

		// Retrieve saved column widths from application settings: the ones that ResizeListCtrl() stored;
		// the first time the program runs there are none, so the default lengths are used
		const int nSourceURL = theApp.GetInt(_T("SourceURL"), SOURCE_URL_LENGTH);
		const int nTargetURL = theApp.GetInt(_T("TargetURL"), TARGET_URL_LENGTH);
		const int nURLName = theApp.GetInt(_T("URLName"), URL_NAME_LENGTH);
		const int nPageRank = theApp.GetInt(_T("PageRank"), PAGE_RANK_LENGTH);
		const int nStatus = theApp.GetInt(_T("Status"), STATUS_LENGTH);

		// Create columns with saved or default widths: the three text columns are left-aligned,
		// the page rank and the status are centered. The index of the status column is STATUS_COLUMN
		GetListCtrl().InsertColumn(0, _T("Source URL"), LVCFMT_LEFT, nSourceURL);
		GetListCtrl().InsertColumn(1, _T("Target URL"), LVCFMT_LEFT, nTargetURL);
		GetListCtrl().InsertColumn(2, _T("URL Name"), LVCFMT_LEFT, nURLName);
		GetListCtrl().InsertColumn(3, _T("Page Rank"), LVCFMT_CENTER, nPageRank);
		GetListCtrl().InsertColumn(4, _T("Status"), LVCFMT_CENTER, nStatus);

		// Load link data from configuration and populate the list. If the file was read, the links are
		// shown at once and the checks go on in the background, because RefreshList() does not wait for them
		if (m_pLinkSnapshot.LoadConfig())
			RefreshList();
	}
}

/**
 * OnDestroy - stops the verification before the window is destroyed
 *
 * The worker threads post their messages to this window, so they have to be gone before it is. Stopping the
 * verifier cancels the downloads in progress and waits until the threads have ended.
 */
void CLinkView::OnDestroy()
{
	// The threads post to this window, so they must be gone before it is
	StopVerification();

	// Only now may the base class destroy the window
	CMFCListView::OnDestroy();
}

/**
 * OnSize - keeps the columns in proportion to the size of the window
 *
 * Handles WM_SIZE.
 *
 * @param nType - the kind of resizing (SIZE_RESTORED, SIZE_MINIMIZED, SIZE_MAXIMIZED, ...)
 * @param cx - the new width of the client area, in pixels
 * @param cy - the new height of the client area, in pixels
 */
void CLinkView::OnSize(UINT nType, int cx, int cy)
{
	// The base class makes the list control fill the whole view
	CMFCListView::OnSize(nType, cx, cy);
	// Then the new width is shared out among the columns
	ResizeListCtrl();
}

/**
 * OnDblClickEntry - opens the properties of the link that was double-clicked
 *
 * Handles the NM_DBLCLK notification of the list control. Double-clicking the empty area below the last row
 * does nothing.
 *
 * @param pNMHDR - the notification data; for this notification it is an NMITEMACTIVATE, whose iItem is the row
 *                 that was clicked, or -1 if the click was not on a row
 * @param pResult - receives the result of the notification, which is set to 0; the list control does not use it for NM_DBLCLK
 */
void CLinkView::OnDblClickEntry(NMHDR* pNMHDR, LRESULT* pResult)
{
	LPNMITEMACTIVATE pItemActivate = reinterpret_cast<LPNMITEMACTIVATE>(pNMHDR);
	if (pResult != nullptr) *pResult = 0;

	// Open properties dialog for the clicked item; -1 means that the click was on the empty area
	if (pItemActivate->iItem != -1)
	{
		DoubleClickEntry(pItemActivate->iItem);
	}
}

/**
 * PreTranslateMessage - gives the view the first look at a message before it is dispatched
 *
 * The view does not handle any message here; everything goes to the base class unchanged.
 *
 * @param pMsg - the message that is about to be dispatched
 * @return nonzero if the message was handled and must not be dispatched any further, zero otherwise
 */
BOOL CLinkView::PreTranslateMessage(MSG* pMsg)
{
	return CMFCListView::PreTranslateMessage(pMsg);
}

/**
 * ResizeListCtrl - lays the columns out in proportion to the width of the list
 *
 * The usable width is the client width of the list control without the width of a vertical scroll bar, so the
 * columns still fit when the scroll bar is shown. The width of the scroll bar is the one for the DPI of the monitor
 * that shows the list, which is not always the system DPI (the program is Per-Monitor V2 DPI aware). Source URL,
 * Target URL and URL Name get a quarter of the usable width each, Page Rank gets half of what is left (about an
 * eighth of the width) and Status gets the rest.
 *
 * Every width is also saved in the application settings, where OnInitialUpdate() reads it the next time the
 * program starts. The columns are set one after the other, and the first one that cannot be set ends the work;
 * the list is redrawn only if all five were set.
 *
 * Does nothing as long as the list control has no window.
 */
void CLinkView::ResizeListCtrl()
{
	// The header item that carries the new width of one column at a time
	HDITEM hdItem = { 0 };
	if (GetListCtrl().GetSafeHwnd() != nullptr)
	{
		CRect rectClient;
		GetListCtrl().GetClientRect(&rectClient);
		// The width of a vertical scroll bar at the DPI of the monitor that shows the list (GetSystemMetrics() would give the system DPI)
		const int nScrollBarWidth = DpiHelper::getSystemMetricsForDpi(SM_CXVSCROLL, DpiHelper::getDpiForWindow(GetListCtrl().GetSafeHwnd()));

		CMFCHeaderCtrl& pHeaderCtrl = GetListCtrl().GetHeaderCtrl();

		// Calculate Source URL column width (1/4 of available space); the width of a vertical scroll bar is left free
		const int nSourceURL = (rectClient.Width() - nScrollBarWidth) / 4;
		// Save the width, so that OnInitialUpdate() can use it the next time the program starts
		theApp.WriteInt(_T("SourceURL"), nSourceURL);
		hdItem.cxy = nSourceURL;
		hdItem.mask = HDI_WIDTH;
		// Apply the width to the column; each of the next columns is only set if the one before could be set
		if (pHeaderCtrl.SetItem(0, &hdItem))
		{
			// Target URL column gets same width as Source URL
			const int nTargetURL = nSourceURL;
			theApp.WriteInt(_T("TargetURL"), nTargetURL);
			hdItem.cxy = nTargetURL;
			hdItem.mask = HDI_WIDTH;
			if (pHeaderCtrl.SetItem(1, &hdItem))
			{
				// URL Name column gets same width as Source URL
				const int nURLName = nSourceURL;
				theApp.WriteInt(_T("URLName"), nURLName);
				hdItem.cxy = nURLName;
				hdItem.mask = HDI_WIDTH;
				if (pHeaderCtrl.SetItem(2, &hdItem))
				{
					// Page Rank column gets half of remaining space
					const int nPageRank = ((rectClient.Width() - nScrollBarWidth) - (nSourceURL + nTargetURL + nURLName)) / 2;
					theApp.WriteInt(_T("PageRank"), nPageRank);
					hdItem.cxy = nPageRank;
					hdItem.mask = HDI_WIDTH;
					if (pHeaderCtrl.SetItem(3, &hdItem))
					{
						// Status column gets the rest of available space
						const int nStatus = (rectClient.Width() - nScrollBarWidth) - (nSourceURL + nTargetURL + nURLName + nPageRank);
						theApp.WriteInt(_T("Status"), nStatus);
						hdItem.cxy = nStatus;
						hdItem.mask = HDI_WIDTH;
						if (pHeaderCtrl.SetItem(4, &hdItem))
						{
							// Refresh the list control display: all five columns have their new width, so redraw the whole control
							GetListCtrl().Invalidate();
							GetListCtrl().UpdateWindow();
						}
					}
				}
			}
		}
	}
}

/**
 * DoubleClickEntry - lets the user edit the link that a row of the list shows
 *
 * Shows the properties dialog, filled with the link behind the row (the item data of the row is the ID of the
 * link). If the user confirms it, the link in the snapshot and the first three cells of the row are updated and
 * the list is sorted again.
 *
 * The dialog is modal, but the message loop keeps running: OnLinkVerified() can show results and re-sort the
 * list while the dialog is open, and the timer of the main frame may even start a new refresh. That is why the
 * row is looked up again by the ID of the link once the dialog is closed. The Status cell is not touched: the
 * result of a check that is still running is shown as "Unknown", because the edited link no longer matches the
 * copy that was checked, and a link that was already checked keeps its status until the next refresh.
 *
 * Once the user has confirmed the dialog, the configuration file is written (SaveConfig()), so a change made by a
 * double-click (OnDblClickEntry) does not wait for the next insert, modify or remove command. Nothing is written
 * if the user cancels the dialog. The result of SaveConfig() is not checked, so a failure to write the file is not
 * reported here.
 *
 * @param nListItem - the index of the row that shows the link
 * @throws std::runtime_error if a string cannot be converted to UTF-8 while the file is written
 *         (see CLinkSnapshot::SaveConfig)
 */
void CLinkView::DoubleClickEntry(int nListItem)
{
	ASSERT(GetListCtrl().m_hWnd != nullptr);

	// Get link ID from list item data; it ties the row to its link, wherever the sorting has put the row
	DWORD dwLinkID = (DWORD)GetListCtrl().GetItemData(nListItem);
	CLinkData* pLinkData = m_pLinkSnapshot.SelectLink(dwLinkID);

	if (pLinkData != nullptr)
	{
		// Populate dialog with current link data
		CLinkPropertiesDlg dlgLinkProperties(this);
		dlgLinkProperties.m_strSourceURL = pLinkData->GetSourceURL();
		dlgLinkProperties.m_strTargetURL = pLinkData->GetTargetURL();
		dlgLinkProperties.m_strURLName = pLinkData->GetURLName();

		// If user clicks OK, update the link data and list display
		if (dlgLinkProperties.DoModal() == IDOK)
		{
			pLinkData->SetSourceURL(dlgLinkProperties.m_strSourceURL);
			pLinkData->SetTargetURL(dlgLinkProperties.m_strTargetURL);
			pLinkData->SetURLName(dlgLinkProperties.m_strURLName);

			// Update list item text to reflect changes; results of the background checks arrive while the
			// dialog is open and may have moved the item, so find it again
			nListItem = FindListItem(dwLinkID);
			if (nListItem != -1)
			{
				GetListCtrl().SetItemText(nListItem, 0, dlgLinkProperties.m_strSourceURL);
				GetListCtrl().SetItemText(nListItem, 1, dlgLinkProperties.m_strTargetURL);
				GetListCtrl().SetItemText(nListItem, 2, dlgLinkProperties.m_strURLName);
				// The new Source URL may belong at another place in the order
				GetListCtrl().Sort(0, TRUE, FALSE);
			}

			SaveConfig();
		}
	}
}

/**
 * RefreshList - fills the list with the links of the snapshot and starts checking them in the background
 *
 * The list is filled at once, every link with the status "Checking...", so this function does not wait for any
 * web page. The links are checked on worker threads (CLinkVerifier); OnLinkVerified() shows each result as soon
 * as it arrives, and the status bar and the tray icon follow the progress.
 *
 * The steps:
 *   1. A refresh that is still running is cancelled, and the counters start again from zero.
 *   2. The selected row is remembered, the list is cleared and a row is inserted for every link of the
 *      snapshot. For every link a job is prepared as well; it holds a private copy of the link for the threads.
 *   3. The list is sorted by Source URL and the selection is restored.
 *   4. The verifier is created and started. If there is nothing to check, or no thread can be started, the
 *      refresh ends at once; in the second case the links are shown as "Unknown" and IsVerified() is false.
 *
 * The selected link stays selected: it is found again by its Source URL. The first row is selected if nothing
 * was selected before or if the link is gone.
 *
 * @return always true; a failure to start the checks shows in the status of the links, not in the return value
 */
bool CLinkView::RefreshList()
{
	// The text of the Page Rank cell of a link, and the Source URL of the row that was selected
	CString strPageRank;
	CString strListItem;

	// A refresh that is still running is replaced by this one: its downloads are cancelled and its threads
	// have ended when this call returns
	StopVerification();
	// No check has failed yet; the first link that is not found on its page sets this to false
	m_bIsVerified = true;
	m_nTotal = 0;
	m_nChecked = 0;
	m_nVerified = 0;

	// Disable redrawing during update for better performance; the list would flicker while the rows are
	// replaced and sorted
	GetListCtrl().SetRedraw(FALSE);

	// Remember the currently selected item's text: the index of the row does not survive clearing and sorting,
	// the Source URL does
	int nListItem = GetListCtrl().GetNextItem(-1, LVIS_SELECTED | LVIS_FOCUSED);
	if (nListItem != -1)
	{
		strListItem = GetListCtrl().GetItemText(nListItem, 0);
	}

	// Clear all existing items
	VERIFY(GetListCtrl().DeleteAllItems());

	// Populate list with all links from the snapshot, and prepare a job for each of them
	std::vector<CLinkVerifier::SJob> arrJobs;
	const int nSize = m_pLinkSnapshot.GetSize();
	arrJobs.reserve(static_cast<size_t>(nSize));
	for (int nIndex = 0; nIndex < nSize; nIndex++)
	{
		CLinkData* pLinkData = m_pLinkSnapshot.GetAt(nIndex);
		ASSERT(pLinkData != nullptr);

		// Format page rank as string
		strPageRank.Format(_T("%d"), pLinkData->GetPageRank());

		// Insert new list item with all link data; its status is filled in once the link has been checked
		nListItem = GetListCtrl().InsertItem(GetListCtrl().GetItemCount(), pLinkData->GetSourceURL());
		GetListCtrl().SetItemText(nListItem, 1, pLinkData->GetTargetURL());
		GetListCtrl().SetItemText(nListItem, 2, pLinkData->GetURLName());
		GetListCtrl().SetItemText(nListItem, 3, strPageRank);
		GetListCtrl().SetItemText(nListItem, STATUS_COLUMN, _T("Checking..."));
		// The ID of the link is the item data: it ties the row to the link and to its job, wherever the sorting puts the row
		GetListCtrl().SetItemData(nListItem, pLinkData->GetLinkID());
		// Until the check has run, the link does not count as verified
		pLinkData->SetStatus(false);

		// The threads get a private copy of the link, because the snapshot belongs to this thread
		arrJobs.push_back(CLinkVerifier::SJob{ pLinkData->GetLinkID(), std::make_unique<CLinkData>(pLinkData->GetLinkID(),
			pLinkData->GetSourceURL(), pLinkData->GetTargetURL(), pLinkData->GetURLName(), pLinkData->GetPageRank(), false) });
	}
	// Remember how many results to wait for
	m_nTotal = arrJobs.size();

	// Sort by first column (Source URL), ascending
	GetListCtrl().Sort(0, TRUE, FALSE);

	// Restore selection to previously selected item, or default to first item;
	// the match is the first row with the same Source URL, ignoring the case
	nListItem = 0;
	if (!strListItem.IsEmpty())
	{
		for (int nIndex = 0; nIndex < GetListCtrl().GetItemCount(); nIndex++)
		{
			if (strListItem.CompareNoCase(GetListCtrl().GetItemText(nIndex, 0)) == 0)
			{
				nListItem = nIndex;
				break;
			}
		}
	}

	// Set selection and focus
	GetListCtrl().SetItemState(nListItem, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);

	// Re-enable redrawing and update display
	GetListCtrl().SetRedraw(TRUE);
	GetListCtrl().UpdateWindow();
	// Fit the columns to the list again; the client area may be narrower now if the rows need a scroll bar
	ResizeListCtrl();

	// No links, so there is nothing to wait for
	if (arrJobs.empty())
	{
		FinishRefresh();
		return true;
	}

	// Hand the jobs over to a new verifier and start its threads; from here on the results arrive as
	// MSG_LINK_VERIFIED messages
	m_pVerifier = std::make_unique<CLinkVerifier>(GetSafeHwnd(), std::move(arrJobs));
	if (m_pVerifier->Start())
	{
		// Show "Checking links... 0 of n" in the status bar
		ReportProgress();
	}
	else
	{
		// Without a thread nothing can be checked, so do not present the links as fine
		for (int nIndex = 0; nIndex < GetListCtrl().GetItemCount(); nIndex++)
		{
			GetListCtrl().SetItemText(nIndex, STATUS_COLUMN, _T("Unknown"));
		}
		m_bIsVerified = false;
		FinishRefresh();
	}
	// The links are in the list in any case; a failure to start the checks shows in their status, not in the result
	return true;
}

/**
 * OnLinkVerified - shows the results that the worker threads have reported
 *
 * Handles MSG_LINK_VERIFIED. The verifier posts it when results are waiting, and one message can stand for many
 * results; the next one is posted only after this function has collected the results.
 *
 * Every result is matched with its row by the ID of the link:
 *   - a link that was deleted meanwhile has no row any more, so its result is dropped;
 *   - a link that was edited meanwhile is no longer the link that was checked, so its row shows "Unknown";
 *   - otherwise the status of the link is set and the row shows "Verified" or "Error".
 * When the last result is in, the refresh is finished; until then the progress is reported.
 *
 * @param wParam - not used
 * @param lParam - not used
 * @return always 0
 */
LRESULT CLinkView::OnLinkVerified(WPARAM /*wParam*/, LPARAM /*lParam*/)
{
	// A message that outlived the refresh it was posted for
	if (m_pVerifier == nullptr)
		return 0;

	// Collect everything that has come in so far; this also allows the verifier to post the next message
	const std::vector<CLinkVerifier::SResult> arrResults = m_pVerifier->TakeResults();
	// Nothing new, for example a message that was posted for the previous refresh
	if (arrResults.empty())
		return 0;

	for (const CLinkVerifier::SResult& result : arrResults)
	{
		// The worker has finished with this job, so reading it here is safe
		const CLinkVerifier::SJob& job = m_pVerifier->GetJob(result.nJob);

		// The link may have been removed while its page was being checked
		CLinkData* pLinkData = m_pLinkSnapshot.SelectLink(job.dwLinkID);
		const int nListItem = FindListItem(job.dwLinkID);
		if (pLinkData == nullptr || nListItem == -1)
			continue;

		// ...or edited, in which case the result is about a link that no longer exists
		if (pLinkData->GetSourceURL() != job.pLinkData->GetSourceURL()
			|| pLinkData->GetTargetURL() != job.pLinkData->GetTargetURL()
			|| pLinkData->GetURLName() != job.pLinkData->GetURLName())
		{
			GetListCtrl().SetItemText(nListItem, STATUS_COLUMN, _T("Unknown"));
			continue;
		}

		// Record the status in the snapshot, which the list consults when it is sorted by status, and show it in the row
		pLinkData->SetStatus(result.bValid);
		GetListCtrl().SetItemText(nListItem, STATUS_COLUMN, result.bValid ? _T("Verified") : _T("Error"));
		// Count the links that were found; the first one that was not found turns the overall outcome to false
		if (result.bValid)
			++m_nVerified;
		else
			m_bIsVerified = false;
	}
	// Every result counts as checked, also the ones that could not be shown, or the refresh would never end
	m_nChecked += arrResults.size();

	// The order by status changes with every result, so a list that is sorted by that column has to be sorted again
	CMFCHeaderCtrl& pHeaderCtrl = GetListCtrl().GetHeaderCtrl();
	if (pHeaderCtrl.GetSortColumn() == STATUS_COLUMN)
		GetListCtrl().Sort(STATUS_COLUMN, pHeaderCtrl.IsAscending(), FALSE);

	// The last result is in: finish the refresh; otherwise show how far the check has come
	if (m_nChecked >= m_nTotal)
		FinishRefresh();
	else
		ReportProgress();
	return 0;
}

/**
 * FindListItem - finds the row that shows a link, wherever the sorting has put it
 *
 * @param dwLinkID - the ID of the link, which every row carries as its item data
 * @return the index of the row, or -1 if no row shows the link (for example because it was deleted)
 */
int CLinkView::FindListItem(DWORD dwLinkID)
{
	// LVFI_PARAM searches for the item data, not for a text
	LVFINDINFO findInfo = { 0 };
	findInfo.flags = LVFI_PARAM;
	findInfo.lParam = static_cast<LPARAM>(dwLinkID);
	return GetListCtrl().FindItem(&findInfo);
}

/**
 * ReportProgress - shows in the status bar how far the check of the links has come
 *
 * The text depends on the state of the refresh:
 *   - while the verifier is running: "Checking links... k of n", with the number of results that are in so far;
 *   - when there were no links to check: "No links to check";
 *   - when the check has ended: "k of n links verified", with the number of links that were found on their page.
 *
 * Does nothing as long as the view does not know the main frame (m_pMainFrame), which is the case during the
 * first refresh after the program has started.
 */
void CLinkView::ReportProgress()
{
	// No main frame yet, so there is no status bar to write to
	if (m_pMainFrame == nullptr)
		return;

	CString strProgress;
	// As long as the verifier exists the check is running; afterwards the text sums up the outcome
	if (m_pVerifier != nullptr)
		strProgress.Format(_T("Checking links... %d of %d"), static_cast<int>(m_nChecked), static_cast<int>(m_nTotal));
	else if (m_nTotal == 0)
		strProgress = _T("No links to check");
	else
		strProgress.Format(_T("%d of %d links verified"), static_cast<int>(m_nVerified), static_cast<int>(m_nTotal));
	m_pMainFrame->SetStatusBarText(strProgress);
}

/**
 * StopVerification - cancels the checks that are still running and waits for the threads to end
 *
 * Releasing the verifier does it: its destructor cancels the downloads in progress and joins the threads.
 * Afterwards IsRefreshing() is false, and a MSG_LINK_VERIFIED that is still on its way is ignored by
 * OnLinkVerified(). Does nothing if no check is running.
 */
void CLinkView::StopVerification()
{
	m_pVerifier.reset();
}

/**
 * FinishRefresh - ends a refresh and shows its outcome
 *
 * Called when all the links have been checked, when there was nothing to check and when the check could not be
 * started. The verifier is released (the threads have nothing left to do), the status bar shows the final text
 * and the main frame is told, so that it updates the tray icon.
 */
void CLinkView::FinishRefresh()
{
	// Releases the verifier, so the refresh no longer counts as running (IsRefreshing())
	StopVerification();
	// The verifier is gone now, so the text sums up the outcome
	ReportProgress();
	// The tray icon shows whether all links are fine; there is no main frame during the first refresh, see m_pMainFrame
	if (m_pMainFrame != nullptr)
		m_pMainFrame->OnRefreshCompleted();
}

/**
 * InsertLink - asks the user for a new link and adds it to the snapshot and to the list
 *
 * Shows the properties dialog. If the user confirms it, the link is added to the snapshot (page rank 0, not
 * verified) and to the list, and the list is sorted again. The new row shows the status "Unknown" and an empty
 * Page Rank, because the link is not checked before the next refresh. The configuration file is not written
 * here; CMainFrame::OnLinkInsert does it.
 *
 * @return always true, also when the user cancels the dialog
 */
bool CLinkView::InsertLink()
{
	CLinkPropertiesDlg dlgLinkProperties(this);

	// If user enters link data and clicks OK, add it to the snapshot and list
	if (dlgLinkProperties.DoModal() == IDOK)
	{
		// Add link to snapshot with unknown status (not yet verified); the page rank starts at 0
		const DWORD dwLinkID = m_pLinkSnapshot.InsertLink(dlgLinkProperties.m_strSourceURL, dlgLinkProperties.m_strTargetURL, dlgLinkProperties.m_strURLName, 0, FALSE);

		// Add link to list control
		const int nListItem = GetListCtrl().InsertItem(GetListCtrl().GetItemCount(), dlgLinkProperties.m_strSourceURL);
		GetListCtrl().SetItemText(nListItem, 1, dlgLinkProperties.m_strTargetURL);
		GetListCtrl().SetItemText(nListItem, 2, dlgLinkProperties.m_strURLName);
		// The status stays unknown until the next refresh checks the link (column 4 is STATUS_COLUMN)
		GetListCtrl().SetItemText(nListItem, 4, _T("Unknown"));
		// The ID of the link is the item data of the row, as in RefreshList()
		GetListCtrl().SetItemData(nListItem, dwLinkID);
		// Put the new row in its place in the order
		GetListCtrl().Sort(0, TRUE, FALSE);
	}
	return true;
}

/**
 * ModifyLink - lets the user edit the selected link
 *
 * Opens the same dialog as a double-click on the row does (see DoubleClickEntry()), so the configuration file is
 * written there once the user has confirmed the dialog. CMainFrame::OnLinkModify saves once more after this
 * function returns, whether or not the dialog was confirmed.
 *
 * @return true if a link was selected, even if the user then cancelled the dialog; false if nothing is selected
 */
bool CLinkView::ModifyLink()
{
	// Get the selected item
	int nListItem = GetListCtrl().GetNextItem(-1, LVIS_SELECTED | LVIS_FOCUSED);
	if (nListItem != -1)
	{
		// Open properties dialog for selected item
		DoubleClickEntry(nListItem);
		return true;
	}
	return false;
}

/**
 * DeleteLink - deletes the selected link from the snapshot and from the list
 *
 * A check of that link that is still running is not cancelled: its result is ignored when it arrives, but it
 * still counts as checked, so the refresh can finish. The configuration file is not written here;
 * CMainFrame::OnLinkRemove does it.
 *
 * @return true if a link was deleted, false if nothing is selected or the snapshot does not know the link
 */
bool CLinkView::DeleteLink()
{
	// Get the selected item
	int nListItem = GetListCtrl().GetNextItem(-1, LVIS_SELECTED | LVIS_FOCUSED);
	if (nListItem != -1)
	{
		// Get link ID and remove from snapshot
		DWORD dwLinkID = (DWORD)GetListCtrl().GetItemData(nListItem);
		if (m_pLinkSnapshot.DeleteLink(dwLinkID))
		{
			// Remove from list control and re-sort
			GetListCtrl().DeleteItem(nListItem);
			GetListCtrl().Sort(0, TRUE, FALSE);
			return true;
		}
	}
	return false;
}

/**
 * IsSelected - tells whether a row of the list is selected
 *
 * CMainFrame uses it to enable or disable the commands that work on the selected link.
 *
 * @return true if a row is selected (and has the focus), false otherwise
 */
bool CLinkView::IsSelected()
{
	int nListItem = GetListCtrl().GetNextItem(-1, LVIS_SELECTED | LVIS_FOCUSED);
	return (nListItem != -1);
}

/**
 * IsVerified - tells whether every link of the current refresh was found on its source page
 *
 * A refresh starts with true and a failed check turns it to false, so the answer is final only when the
 * refresh has finished (IsRefreshing() is false). CMainFrame chooses the tray icon with it. Before the first
 * refresh it is false.
 *
 * @return false if at least one check has failed during the current refresh (or the checks could not be
 *         started), true otherwise
 */
bool CLinkView::IsVerified()
{
	return m_bIsVerified;
}

/**
 * LoadConfig - loads the links of the snapshot from the configuration file
 *
 * Only the snapshot is filled; call RefreshList() to show the links in the list.
 *
 * @return the result of CLinkSnapshot::LoadConfig(): true if the file was read, false otherwise
 * @throws std::runtime_error if a stored string cannot be converted (see CLinkSnapshot::LoadConfig)
 */
bool CLinkView::LoadConfig()
{
	return m_pLinkSnapshot.LoadConfig();
}

/**
 * SaveConfig - writes the links of the snapshot to the configuration file
 *
 * @return the result of CLinkSnapshot::SaveConfig(): true if the file was written, false otherwise
 * @throws std::runtime_error if a string cannot be converted to UTF-8 (see CLinkSnapshot::SaveConfig)
 */
bool CLinkView::SaveConfig()
{
	return m_pLinkSnapshot.SaveConfig();
}
