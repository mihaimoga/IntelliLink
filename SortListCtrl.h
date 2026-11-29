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
 * @file SortListCtrl.h
 * @brief Declares CSortListCtrl, the list control of IntelliLink that sorts its rows by the values of the links that
 * they show.
 */

#pragma once

#include "LinkList.h"

/**
 * CSortListCtrl - a list control that sorts its rows by the values of the links that the rows show
 *
 * It is a CMFCListCtrl, so a click on a column header sorts the list by that column, and the header shows the sort
 * arrow. The base class does not order the rows (its OnCompareItems() treats all of them as equal), so this class
 * does it: the item data of a row is the ID of its link (CLinkView sets it), and OnCompareItems() looks the two links
 * up in the snapshot of the links (m_pLinkSnapshot) and compares their values, not the text of the rows.
 *
 * The list has five columns: Source URL, Target URL, URL Name, Page Rank and Status. The first three are compared as
 * text, ignoring the case. The last two are compared in the reverse order, so in the ascending order the biggest page
 * rank comes first, and the verified links come before the others.
 *
 * CMFCListView creates the control and CLinkView fills it. The implementation is in SortListCtrl.cpp.
 */
class CSortListCtrl : public CMFCListCtrl
{
	DECLARE_DYNAMIC(CSortListCtrl)

public:
	/**
	 * Creates the list control object
	 *
	 * The window of the control is created later (see CMFCListView::OnCreate()). The control does not sort until its
	 * owner sets m_pLinkSnapshot.
	 */
	CSortListCtrl();
	/** Destroys the list control object; it does not delete the snapshot of the links (it is not the owner) */
	virtual ~CSortListCtrl();

protected:
	/**
	 * OnCompareItems - compares two rows of the list; the base class calls it to sort the rows by a column
	 *
	 * The item data of a row is the ID of its link: the function compares the values of column iColumn of the two
	 * links, which it looks up in the snapshot (m_pLinkSnapshot). The result is for the ascending order; the base
	 * class turns it around when the user sorts the list in the descending order. Columns 0, 1 and 2 (Source URL,
	 * Target URL and URL Name) are compared as text, ignoring the case. Columns 3 and 4 (Page Rank and Status) are
	 * compared in the reverse order: the biggest page rank and the verified links come first. For any other column,
	 * and while there is no snapshot, all the rows are equal.
	 *
	 * @param lParam1 - the item data of the first row: the ID of its link
	 * @param lParam2 - the item data of the second row: the ID of its link
	 * @param iColumn - the index of the column that the list is sorted by
	 * @return a negative value if the first row goes before the second one, zero if they are equal, a positive value
	 * if the first row goes after the second one
	 */
	virtual int OnCompareItems(LPARAM lParam1, LPARAM lParam2, int iColumn);

public:
	/**
	 * the snapshot of the links that the rows of the list show; OnCompareItems() looks the links up in it by their ID.
	 * It is null until the owner of the list sets it, and the list does not own it: CLinkView sets it to its own
	 * snapshot.
	 */
	CLinkSnapshot* m_pLinkSnapshot;

protected:
	DECLARE_MESSAGE_MAP()
};
