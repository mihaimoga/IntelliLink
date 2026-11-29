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
 * @file SortListCtrl.cpp
 * @brief Implements CSortListCtrl, the list control that sorts its rows by the values of the links that they show.
 */

#include "stdafx.h"
#include "IntelliLink.h"
#include "SortListCtrl.h"

// CSortListCtrl

/** Provides the run-time class information that the framework needs for the control, such as IsKindOf() */
IMPLEMENT_DYNAMIC(CSortListCtrl, CMFCListCtrl)

/**
 * Creates the list control object
 *
 * There is no snapshot of the links yet: the owner of the control sets m_pLinkSnapshot (CLinkView does it in its
 * constructor), and until then all the rows are equal for the sort. The window of the control is created later.
 */
CSortListCtrl::CSortListCtrl()
{
	// no snapshot of the links yet; the owner of the control sets it
	m_pLinkSnapshot = nullptr;
}

/** Destroys the list control object; it does not delete the snapshot of the links (it is not the owner) */
CSortListCtrl::~CSortListCtrl()
{
}

/**
 * The message map of the list control: it is empty, because the control handles no message of its own. The base
 * class handles its messages, for example the click on a column header that starts the sort (see OnCompareItems()).
 */
BEGIN_MESSAGE_MAP(CSortListCtrl, CMFCListCtrl)
END_MESSAGE_MAP()

// CSortListCtrl message handlers

/**
 * OnCompareItems - compares two rows of the list: the base class calls it to sort the rows by a column
 *
 * CMFCListCtrl::Sort() calls this function for pairs of rows. Sort() runs when the user clicks a column header, and
 * when CLinkView sorts the list itself, for example after it loads or changes the links. The item data of a row is
 * the ID of its link, so the function looks the two links up in the snapshot (m_pLinkSnapshot) and compares the value
 * of column iColumn of the two links, and not the text that the rows show. The result is for the ascending order; the
 * base class turns it around when the order is descending.
 *
 * Columns 0, 1 and 2 (Source URL, Target URL and URL Name) are compared as text, ignoring the case. Columns 3 and 4
 * (Page Rank and Status) are compared with the operands swapped, which reverses the order: in the ascending order the
 * biggest page rank comes first, and the verified links come before the others. For any other column, and while
 * there is no snapshot, the function says that the rows are equal.
 *
 * Every row must carry the ID of a link that is in the snapshot. The function only checks that with ASSERT, so the
 * release build would dereference a null pointer for a row that has no link.
 *
 * @param lParam1 - the item data of the first row: the ID of its link
 * @param lParam2 - the item data of the second row: the ID of its link
 * @param iColumn - the index of the column that the list is sorted by
 * @return a negative value if the first row goes before the second one, zero if they are equal, a positive value if
 * the first row goes after the second one
 */
int CSortListCtrl::OnCompareItems(LPARAM lParam1, LPARAM lParam2, int iColumn)
{
	// without the snapshot of the links there is nothing to compare: all the rows are equal
	if (m_pLinkSnapshot != nullptr)
	{
		// the item data of a row is the ID of its link: look the links of the two rows up in the snapshot;
		// SelectLink() returns null for an ID that is not there, which only the debug build checks (ASSERT)
		CLinkData* pParam1 = (CLinkData*)m_pLinkSnapshot->SelectLink((DWORD)lParam1);
		ASSERT(pParam1);
		CLinkData* pParam2 = (CLinkData*)m_pLinkSnapshot->SelectLink((DWORD)lParam2);
		ASSERT(pParam2);
		// compare the two links by the column that the list is sorted by
		switch (iColumn)
		{
			// Source URL: the text, ignoring the case
			case 0:
			{
				CString strSourceURL1 = pParam1->GetSourceURL();
				CString strSourceURL2 = pParam2->GetSourceURL();
				return strSourceURL1.CompareNoCase(strSourceURL2);
			}
			// Target URL: the text, ignoring the case
			case 1:
			{
				CString strTargetURL1 = pParam1->GetTargetURL();
				CString strTargetURL2 = pParam2->GetTargetURL();
				return strTargetURL1.CompareNoCase(strTargetURL2);
			}
			// URL Name: the text, ignoring the case
			case 2:
			{
				CString strURLName1 = pParam1->GetURLName();
				CString strURLName2 = pParam2->GetURLName();
				return strURLName1.CompareNoCase(strURLName2);
			}
			// Page Rank: the numbers are compared with the operands swapped (second minus first), so the biggest
			// page rank comes first in the ascending order
			case 3:
			{
				int nPageRank1 = pParam1->GetPageRank();
				int nPageRank2 = pParam2->GetPageRank();
				return (nPageRank2 - nPageRank1);
			}
			// Status: swapped in the same way, so the verified links (status true) come before the others in the
			// ascending order
			case 4:
			{
				BOOL bStatus1 = pParam1->GetStatus();
				BOOL bStatus2 = pParam2->GetStatus();
				return (bStatus2 - bStatus1);
			}
		}
	}
	// no snapshot, or a column that has no order: the two rows are equal
	return 0;
}
