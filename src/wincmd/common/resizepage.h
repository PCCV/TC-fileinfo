#if !defined( __resizepage_H )
#define __resizepage_H

#if !defined(AFX_RESIZEPAGE_H__0CD00AF5_B9A4_4D56_926E_5F19F6DE0FE0__INCLUDED_)
#define AFX_RESIZEPAGE_H__0CD00AF5_B9A4_4D56_926E_5F19F6DE0FE0__INCLUDED_

#if _MSC_VER > 1000
#pragma once
#endif // _MSC_VER > 1000
// ResizePage.h : header file
//

// Search flags, same values as lcs_xxx of the lister plugin interface
#define FIND_FIRST       1
#define FIND_MATCHCASE   2
#define FIND_WHOLEWORDS  4
#define FIND_BACKWARDS   8

/////////////////////////////////////////////////////////////////////////////
// CResizePage dialog

class CResizePage : public CPropertyPage
{
	DECLARE_DYNCREATE(CResizePage)
protected:
	CResizePage() { };
	CSize	m_sizeRelChange;
	CRect	m_oldRect;
	BOOL	m_first;
	bool	m_editmode;
	bool	m_forceredraw;
// Construction
public:
	CResizePage(UINT nIDTemplate);
	~CResizePage();
	virtual void Init() { m_first = TRUE; }
	virtual void Resize(CRect &rectPage);
	inline bool IsEditable() { return m_editmode; }

// Search (Ctrl+F / F3 / Shift+F3 in the lister)
	// Search for text in the page, flags = FIND_xxx. Returns TRUE and selects the match if found.
	virtual BOOL DoFind(LPCTSTR text, int flags) { return FALSE; }
	// Repeat the last search (F3 / Shift+F3)
	BOOL FindNext(BOOL backwards);
	static void SetLastFind(LPCTSTR text, int flags);
	static BOOL HasLastFind() { return !s_findText.IsEmpty(); }
	// Helpers for the pages
	static BOOL MatchText(LPCTSTR haystack, LPCTSTR needle, int flags);
	static BOOL FindInRichEdit(CRichEditCtrl &re, LPCTSTR text, int flags);
	static BOOL CopyTextToClipboard(CWnd *pOwner, const CString &text);
protected:
	static CString s_findText;
	static int     s_findFlags;
public:
// Dialog Data
	//{{AFX_DATA(CResizePage)
		// NOTE - ClassWizard will add data members here.
		//    DO NOT EDIT what you see in these blocks of generated code !
	//}}AFX_DATA

protected:
	void CleanUp();

// Overrides
	// ClassWizard generate virtual function overrides
	//{{AFX_VIRTUAL(CResizePage)
	public:
	protected:
	virtual void DoDataExchange(CDataExchange* pDX);    // DDX/DDV support
	//}}AFX_VIRTUAL

// Implementation
protected:
	// Generated message map functions
	//{{AFX_MSG(CResizePage)
	virtual BOOL OnInitDialog();
	afx_msg void OnShowWindow(BOOL bShow, UINT nStatus);
	afx_msg void OnDestroy( );
	//}}AFX_MSG
	DECLARE_MESSAGE_MAP()

};

//{{AFX_INSERT_LOCATION}}
// Microsoft Visual C++ will insert additional declarations immediately before the previous line.

#endif // !defined(AFX_RESIZEPAGE_H__0CD00AF5_B9A4_4D56_926E_5F19F6DE0FE0__INCLUDED_)

#endif 