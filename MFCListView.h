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
 * @file MFCListView.h
 * @brief Declares CMFCListView, a form view whose client area is filled by one sortable list control.
 */

#pragma once

#include "SortListCtrl.h"

/**
 * CMFCListView - a form view whose whole client area is a list control (CSortListCtrl)
 *
 * When its window is created, the view creates the list control in report mode (a table with columns). It keeps the
 * control as big as the client area and gives it the first chance to handle the commands. GetListCtrl() gives access
 * to the control. The dialog template of the form view, IDD_MFCLISTVIEW, is an empty dialog without controls: a form
 * view needs a template, and the list control is created by the code instead.
 *
 * The class does not know what the list shows. The derived class CLinkView fills the list with the links and reacts
 * to it; it is the only class derived from this one, and CMainFrame::OnCreateClient() creates it dynamically. This is
 * why the constructor is protected: only the framework (see DECLARE_DYNCREATE) and the derived classes call it.
 *
 * The implementation is in MFCListView.cpp.
 */
class CMFCListView : public CFormView
{
	DECLARE_DYNCREATE(CMFCListView)

protected:
	/**
	 * Creates the view object
	 *
	 * It gives the form view its dialog template, IDD_MFCLISTVIEW. The constructor is protected, because the
	 * framework creates the view dynamically. The window and the list control are created later, when the frame
	 * creates the view.
	 */
	CMFCListView();           // protected constructor used by dynamic creation
	/** Destroys the view object; the list control is a member, so it is destroyed with the view */
	virtual ~CMFCListView();

public:
	/** the ID of the dialog template of the form view (an empty dialog; OnCreate() creates the list control) */
	enum { IDD = IDD_MFCLISTVIEW };
#ifdef _DEBUG
	/** AssertValid - checks that the object is in a valid state (debug build only) */
	virtual void AssertValid() const;
#ifndef _WIN32_WCE
	/** Dump - writes the state of the object to the dump context (debug build only) */
	virtual void Dump(CDumpContext& dc) const;
#endif
#endif

protected:
	/**
	 * DoDataExchange - exchanges and validates the data of the dialog controls (DDX/DDV)
	 *
	 * The view has no data of its own to exchange, so it only calls the base class.
	 *
	 * @param pDX - the data exchange object, which tells the direction of the exchange
	 */
	virtual void DoDataExchange(CDataExchange* pDX);    // DDX/DDV support
public:
	/**
	 * OnCreate - handles WM_CREATE: creates the list control
	 *
	 * @param lpCreateStruct - the creation parameters of the window
	 * @return 0 to go on with the creation of the window, -1 to cancel it
	 */
	afx_msg int OnCreate(LPCREATESTRUCT lpCreateStruct);
	/** OnDestroy - handles WM_DESTROY: destroys the window of the list control */
	afx_msg void OnDestroy();
	/**
	 * OnSize - handles WM_SIZE: makes the list control fill the client area of the view
	 *
	 * @param nType - the kind of resizing, such as SIZE_MINIMIZED or SIZE_MAXIMIZED
	 * @param cx - the new width of the client area
	 * @param cy - the new height of the client area
	 */
	afx_msg void OnSize(UINT nType, int cx, int cy);
	/**
	 * OnEraseBkgnd - handles WM_ERASEBKGND: leaves the background alone, because the list control covers it
	 *
	 * @param pDC - the device context of the view; not used
	 * @return always TRUE, which tells Windows that the background has been erased
	 */
	afx_msg BOOL OnEraseBkgnd(CDC* pDC);
	/**
	 * OnInitialUpdate - called by the framework once, before the view is shown for the first time
	 *
	 * It switches the scroll bars of the view off: the list control has scroll bars of its own.
	 */
	virtual void OnInitialUpdate();
	/**
	 * OnCmdMsg - routes the commands: the list control gets the first chance to handle a command, then the view
	 *
	 * @param nID - the ID of the command
	 * @param nCode - the notification code
	 * @param pExtra - depends on nCode
	 * @param pHandlerInfo - if it is not null, it receives the handler of the command instead of the command being run
	 * @return TRUE if the command has been handled
	 */
	virtual BOOL OnCmdMsg(UINT nID, int nCode, void* pExtra, AFX_CMDHANDLERINFO* pHandlerInfo);
	/**
	 * GetListCtrl - gives access to the list control of the view
	 *
	 * The control object exists as long as the view does, but its window exists only from OnCreate() to OnDestroy().
	 *
	 * @return a reference to the list control
	 */
	CSortListCtrl& GetListCtrl() { return m_mfcListCtrl; }

protected:
	/** the list control that fills the client area of the view (its window exists from OnCreate() to OnDestroy()) */
	CSortListCtrl m_mfcListCtrl;

	DECLARE_MESSAGE_MAP()
};
