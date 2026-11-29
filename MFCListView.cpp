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
 * @file MFCListView.cpp
 * @brief Implements CMFCListView, a form view whose client area is filled by one sortable list control.
 */

#include "stdafx.h"
#include "IntelliLink.h"
#include "MFCListView.h"
#include "LinkView.h"

// CMFCListView

/** Provides the run-time class information and the dynamic creation that the framework needs to create the view */
IMPLEMENT_DYNCREATE(CMFCListView, CFormView)

/**
 * Creates the view object
 *
 * It gives the form view its dialog template, IDD_MFCLISTVIEW. The constructor is protected, because the framework
 * creates the view dynamically (see IMPLEMENT_DYNCREATE above). The window and the list control are created later,
 * when the frame creates the view.
 */
CMFCListView::CMFCListView()
	: CFormView(CMFCListView::IDD)
{
}

/** Destroys the view object; the list control is a member, so it is destroyed with the view */
CMFCListView::~CMFCListView()
{
}

/**
 * DoDataExchange - exchanges and validates the data of the dialog controls (DDX/DDV)
 *
 * The view has no data of its own to exchange, so it only calls the base class.
 *
 * @param pDX - the data exchange object, which tells the direction of the exchange
 */
void CMFCListView::DoDataExchange(CDataExchange* pDX)
{
	CFormView::DoDataExchange(pDX);
}

/**
 * The message map of the view: it connects the Windows messages that the view handles with the functions that handle
 * them, which are documented where they are defined below. The double click on a row of the list is not handled here,
 * but in the derived class CLinkView (see the ON_NOTIFY line that is commented out).
 */
BEGIN_MESSAGE_MAP(CMFCListView, CFormView)
	// the window is being created: create the list control
	ON_WM_CREATE()
	// the window is being destroyed: destroy the list control
	ON_WM_DESTROY()
	// the size of the window changed: make the list control fill it
	ON_WM_SIZE()
	// the background must be erased: nothing to do, because the list control covers it
	ON_WM_ERASEBKGND()
	// ON_NOTIFY(NM_DBLCLK, ID_MFCLISTCTRL, OnDblClickEntry)
END_MESSAGE_MAP()

// CMFCListView diagnostics

#ifdef _DEBUG
/** AssertValid - checks that the view is in a valid state (debug build only); it only calls the base class */
void CMFCListView::AssertValid() const
{
	CFormView::AssertValid();
}

#ifndef _WIN32_WCE
/**
 * Dump - writes the state of the view to the dump context (debug build only); it only calls the base class
 *
 * @param dc - the dump context that receives the text
 */
void CMFCListView::Dump(CDumpContext& dc) const
{
	CFormView::Dump(dc);
}
#endif
#endif //_DEBUG

// CMFCListView message handlers

/**
 * OnCreate - handles WM_CREATE: creates the list control
 *
 * The control is a child of the view, in report mode (a table with columns). Its ID is ID_MFCLISTCTRL, which the
 * derived class uses to receive the notifications of the list, such as the double click on a row. The rectangle is
 * empty, because OnSize() gives the control its size.
 *
 * @param lpCreateStruct - the creation parameters of the window
 * @return 0 to go on with the creation of the window, -1 to cancel it (the base class or the list control failed)
 */
int CMFCListView::OnCreate(LPCREATESTRUCT lpCreateStruct)
{
	// the base class handles the creation of the form view first
	if (CFormView::OnCreate(lpCreateStruct) == -1)
		return -1;

	// the list control is a child of the view, in report mode, and the selected row stays highlighted when the
	// control does not have the focus
	if (!m_mfcListCtrl.Create(WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SHOWSELALWAYS, CRect(0, 0, 0, 0), this, ID_MFCLISTCTRL))
		return -1;

	return 0;
}

/**
 * OnDestroy - handles WM_DESTROY: destroys the window of the list control
 *
 * The control object itself is a member of the view, so it lives until the view object is deleted.
 */
void CMFCListView::OnDestroy()
{
	// the base class goes first: if the view is the active view of the frame, it deactivates it
	CFormView::OnDestroy();

	// destroy the window of the list control; VERIFY checks the result in the debug build only
	VERIFY(m_mfcListCtrl.DestroyWindow());
}

/**
 * OnSize - handles WM_SIZE: makes the list control fill the whole client area of the view
 *
 * The control has a window only from OnCreate() to OnDestroy(), so a size message outside that time is ignored.
 *
 * @param nType - the kind of resizing, such as SIZE_MINIMIZED or SIZE_MAXIMIZED
 * @param cx - the new width of the client area
 * @param cy - the new height of the client area
 */
void CMFCListView::OnSize(UINT nType, int cx, int cy)
{
	// the base class handles the size first (a scroll view updates its scroll bars)
	CFormView::OnSize(nType, cx, cy);

	// the list control takes the whole client area, if its window exists
	if (m_mfcListCtrl.GetSafeHwnd() != nullptr)
		m_mfcListCtrl.MoveWindow(0, 0, cx, cy);
}

/**
 * OnEraseBkgnd - handles WM_ERASEBKGND: leaves the background alone, because the list control covers it
 *
 * The list control fills the whole client area, so there is nothing of the view to show, and erasing the background
 * would only make the view flicker when it is resized.
 *
 * @param pDC - the device context of the view; not used
 * @return always TRUE, which tells Windows that the background has been erased
 */
BOOL CMFCListView::OnEraseBkgnd(CDC* pDC)
{
	UNREFERENCED_PARAMETER(pDC);
	// return CFormView::OnEraseBkgnd(pDC);

	// report the background as erased, so that Windows does not paint it
	return TRUE;
}

/**
 * OnInitialUpdate - called by the framework once, before the view is shown for the first time
 *
 * It switches the scroll bars of the view off. A form view is a scroll view whose total size is the size of its
 * dialog template, so it would show scroll bars when the window is smaller than the template. The list control has
 * scroll bars of its own.
 */
void CMFCListView::OnInitialUpdate()
{
	// the base class sets up the form view first
	CFormView::OnInitialUpdate();

	// a total size of 0 x 0 means that the view never needs scroll bars
	SetScrollSizes(MM_TEXT, CSize(0, 0));
}

/**
 * OnCmdMsg - routes the commands: the list control gets the first chance to handle a command, then the view
 *
 * A view sends a command only to its own message map and to its document, not to its child windows. This function
 * lets the message map of the list control see the commands too. The frame sends the commands to the view first (see
 * CMainFrame::OnCmdMsg()).
 *
 * @param nID - the ID of the command
 * @param nCode - the notification code
 * @param pExtra - depends on nCode
 * @param pHandlerInfo - if it is not null, it receives the handler of the command instead of the command being run
 * @return TRUE if the command has been handled
 */
BOOL CMFCListView::OnCmdMsg(UINT nID, int nCode, void* pExtra, AFX_CMDHANDLERINFO* pHandlerInfo)
{
	// let the list control have first crack at the command
	if (m_mfcListCtrl.OnCmdMsg(nID, nCode, pExtra, pHandlerInfo))
		return TRUE;

	// otherwise, do the default routing of the view: its own message map, then its document
	return CFormView::OnCmdMsg(nID, nCode, pExtra, pHandlerInfo);
}
