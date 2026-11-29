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
 * @file LinkList.h
 * @brief Declares CLinkData, one hyperlink entry that can check itself, the CLinkList collection type and
 *        CLinkSnapshot, the set of links that is stored in the ConfigLink.xml file.
 */

#pragma once

///////////////////////////////////////////////////////////////////////////////
// CLinkData command target
///////////////////////////////////////////////////////////////////////////////

/**
 * CLinkData - one hyperlink entry: "the page at the source URL links to the target URL"
 *
 * A link is described by:
 *  - link ID     identifier that is unique in the process, handed out by CLinkSnapshot
 *  - source URL  address of the page that is expected to contain the link
 *  - target URL  address the link has to point to
 *  - URL name    text the link shows (the anchor text); empty means that any text is accepted
 *  - page rank   number supplied by the user and shown in the list of links
 *  - status      true when the last check found the link on the source page
 *
 * Thread safety: the class has no internal locking. The instances held by a CLinkSnapshot belong to
 * the UI thread; a worker thread has to check a private copy of the link (see IsValidLink).
 */
class CLinkData : public CObject
{
protected:
	DECLARE_DYNAMIC(CLinkData)
	
public:
	/**
	 * Creates an empty link: ID 0, empty URLs and name, page rank 0 and status false.
	 */
	CLinkData();

	/**
	 * Creates a link with the given values.
	 *
	 * @param dwLinkID - identifier of the link
	 * @param strSourceURL - address of the page that has to contain the link
	 * @param strTargetURL - address the link has to point to
	 * @param strURLName - text the link has to show; empty accepts any text
	 * @param nPageRank - page rank supplied by the user
	 * @param bStatus - result of the last check (true = the link was found)
	 */
	CLinkData(DWORD dwLinkID, CString strSourceURL, CString strTargetURL, CString strURLName, int nPageRank, bool bStatus);

	/**
	 * Destroys the link.
	 */
	virtual ~CLinkData();

public:
	/** @return the identifier of the link, unique in the process */
	DWORD GetLinkID() { return m_dwLinkID; }
	/** @param dwLinkID - the new identifier; it has to stay unique inside the owning CLinkSnapshot */
	void SetLinkID(DWORD dwLinkID) { m_dwLinkID = dwLinkID; }
	/** @return the address of the page that has to contain the link */
	CString GetSourceURL() { return m_strSourceURL; }
	/** @param strSourceURL - the address of the page that has to contain the link */
	void SetSourceURL(CString strSourceURL) { m_strSourceURL = strSourceURL; }
	/** @return the address the link has to point to */
	CString GetTargetURL() { return m_strTargetURL; }
	/** @param strTargetURL - the address the link has to point to */
	void SetTargetURL(CString strTargetURL) { m_strTargetURL = strTargetURL; }
	/** @return the text the link has to show; empty means that any text is accepted */
	CString GetURLName() { return m_strURLName; }
	/** @param strURLName - the text the link has to show; empty accepts any text */
	void SetURLName(CString strURLName) { m_strURLName = strURLName; }
	/** @return the page rank supplied by the user */
	int GetPageRank() { return m_nPageRank; }
	/** @param nPageRank - the page rank supplied by the user */
	void SetPageRank(int nPageRank) { m_nPageRank = nPageRank; }
	/** @return the result of the last check: true if the link was found on the source page */
	bool GetStatus() { return m_bStatus; }
	/** @param bStatus - the result of the last check: true if the link was found on the source page */
	void SetStatus(bool bStatus) { m_bStatus = bStatus; }

	/**
	 * IsValidLink - checks that the source page really contains the link
	 *
	 * Downloads the source page once (http and https only), decodes it with the character set it
	 * declares and looks for an anchor that points to the target URL and shows the URL name. A
	 * relative href is resolved against the address the page was finally served from, so redirects
	 * are followed.
	 *
	 * The method reads nothing but the members of this object, so it can run on a worker thread
	 * against a private copy of the link while the UI thread goes on using the original. It blocks
	 * until the check ends; the connect, transfer and total download times are all bounded.
	 *
	 * @param stopToken - lets another thread cancel the check, even while the download is blocked
	 *                    waiting for the server; a default constructed token never requests a stop
	 * @return true if the link was found; false if it was not found, the page could not be
	 *         downloaded, a URL is empty or is not http/https, or the check was cancelled
	 */
	bool IsValidLink(std::stop_token stopToken = {}) const;

	/**
	 * How many links may be checked at the same time.
	 *
	 * IsValidLink lets the process open this many connections to one server, so that a slow host
	 * cannot make the other checks on it wait until they time out.
	 */
	static constexpr size_t MAX_PARALLEL_CHECKS = 8;

protected:
	/** identifier of the link, unique in the process */
	DWORD m_dwLinkID;
	/** address of the page that has to contain the link */
	CString m_strSourceURL;
	/** address the link has to point to */
	CString m_strTargetURL;
	/** text the link has to show; empty accepts any text */
	CString m_strURLName;
	/** page rank supplied by the user */
	int m_nPageRank;
	/** result of the last check, true if the link was found; it is not stored in the configuration file */
	bool m_bStatus;
};

/**
 * CLinkList - the array that keeps the links of a CLinkSnapshot
 *
 * It stores plain pointers and does not own them: CLinkSnapshot creates the CLinkData objects with
 * new and is the only place that deletes them.
 */
typedef CArray<CLinkData*> CLinkList;

///////////////////////////////////////////////////////////////////////////////
// CLinkSnapshot command target
///////////////////////////////////////////////////////////////////////////////

/**
 * CLinkSnapshot - the set of links the application is working with
 *
 * Owns the CLinkData objects, hands out their identifiers and keeps them in insertion order.
 * LoadConfig() and SaveConfig() persist the whole set in the ConfigLink.xml file.
 *
 * Thread safety: not thread safe, use it from the UI thread only. A pointer returned by GetAt() or
 * SelectLink() stays valid until that link is deleted or the snapshot is cleared or reloaded.
 */
class CLinkSnapshot : public CObject
{
protected:
	DECLARE_DYNAMIC(CLinkSnapshot)
	
public:
	/**
	 * Creates an empty snapshot.
	 */
	CLinkSnapshot();

	/**
	 * Destroys the snapshot together with all the links it owns.
	 */
	virtual ~CLinkSnapshot();

public:
	/**
	 * RemoveAll - deletes every link
	 *
	 * @return true on success
	 */
	bool RemoveAll();

	/** @return the number of links in the snapshot */
	int GetSize() { return (int)m_arrLinkList.GetSize(); }

	/**
	 * @param nIndex - position of the link, from 0 to GetSize() - 1
	 * @return the link at that position; it stays owned by the snapshot
	 */
	CLinkData* GetAt(int nIndex) { return m_arrLinkList.GetAt(nIndex); }

	/**
	 * Refresh - placeholder for reloading the links from an outside source; it does nothing yet
	 *
	 * @return always true
	 */
	bool Refresh();

	/**
	 * SelectLink - finds a link by its identifier (linear search)
	 *
	 * @param dwLinkID - identifier of the link
	 * @return the link, or nullptr if there is none with that identifier
	 */
	CLinkData* SelectLink(DWORD dwLinkID);

	/**
	 * InsertLink - creates a link and appends it to the snapshot
	 *
	 * @param strSourceURL - address of the page that has to contain the link
	 * @param strTargetURL - address the link has to point to
	 * @param strURLName - text the link has to show; empty accepts any text
	 * @param nPageRank - page rank supplied by the user
	 * @param bStatus - initial status of the link
	 * @return the identifier assigned to the new link
	 */
	DWORD InsertLink(CString strSourceURL, CString strTargetURL, CString strURLName, int nPageRank, bool bStatus);

	/**
	 * DeleteLink - removes a link from the snapshot and frees it
	 *
	 * @param dwLinkID - identifier of the link
	 * @return true if the link was found and deleted, false if there is no such link
	 */
	bool DeleteLink(DWORD dwLinkID);

	/**
	 * LoadConfig - replaces the content of the snapshot with the links stored in ConfigLink.xml
	 *
	 * The file is read from the user profile folder, or from the folder of the executable when the
	 * profile folder is not available. Every link gets a new identifier and the status false: the
	 * identifier and the status are not read from the file, so the links have to be checked again.
	 *
	 * @return true if the file was read, even when it holds no link; false if the file is missing
	 *         or is not an IntelliLink file (the snapshot is empty in that case)
	 * @throws std::runtime_error if a stored string cannot be converted from UTF-8
	 */
	bool LoadConfig();

	/**
	 * SaveConfig - writes all the links to ConfigLink.xml, replacing the previous content
	 *
	 * @return true if the file was written, false otherwise
	 * @throws std::runtime_error if a string cannot be converted to UTF-8
	 */
	bool SaveConfig();

protected:
	/** the links in insertion order; the snapshot owns the objects */
	CLinkList m_arrLinkList;
	/** the last identifier handed out; shared by all snapshots, so an identifier is never reused in the process */
	static DWORD m_dwLastID;
};
