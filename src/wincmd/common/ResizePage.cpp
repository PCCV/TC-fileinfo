// ResizePage.cpp : implementation file
//

#include "stdafx.h"
#include "ResizePage.h"
#include <limits.h>

#ifdef _DEBUG
#define new DEBUG_NEW
#undef THIS_FILE
static char THIS_FILE[] = __FILE__;
#endif

/////////////////////////////////////////////////////////////////////////////
// CResizePage property page

CString CResizePage::s_findText;
int     CResizePage::s_findFlags = 0;

IMPLEMENT_DYNCREATE(CResizePage, CPropertyPage)

CResizePage::CResizePage(UINT nIDTemplate): CPropertyPage(nIDTemplate)
{
    m_first = TRUE;
    m_editmode = FALSE;
	m_forceredraw = FALSE;
   //{{AFX_DATA_INIT(CResizePage)
      // NOTE: the ClassWizard will add member initialization here
   //}}AFX_DATA_INIT
//   Construct(nIDTemplate);
}

CResizePage::~CResizePage()
{
//   TRACE0("Delete ResizePage \n");
//	CleanUp();
}

void CResizePage::OnDestroy( )
{
//	TRACE0("CResizePage : OnDestroy \n");
//	CleanUp();
	m_first = TRUE;
}

void CResizePage::CleanUp()
{
	TRACE0("CResizePage : CleanUp \n");
}

void CResizePage::DoDataExchange(CDataExchange* pDX)
{
   CPropertyPage::DoDataExchange(pDX);
   //{{AFX_DATA_MAP(CResizePage)
      // NOTE: the ClassWizard will add DDX and DDV calls here
   //}}AFX_DATA_MAP
}


BEGIN_MESSAGE_MAP(CResizePage, CPropertyPage)
   //{{AFX_MSG_MAP(CResizePage)
   ON_WM_SHOWWINDOW()
	ON_WM_DESTROY()
   //}}AFX_MSG_MAP
END_MESSAGE_MAP()

/////////////////////////////////////////////////////////////////////////////
// CResizePage message handlers


BOOL CResizePage::OnInitDialog() 
{
   CPropertyPage::OnInitDialog();
   GetWindowRect(&m_oldRect);
   GetParent()->ScreenToClient(&m_oldRect);
   return TRUE;  // return TRUE unless you set the focus to a control
                 // EXCEPTION: OCX Property Pages should return FALSE
}

void CResizePage::Resize(CRect &rectPage)
{ 
   m_sizeRelChange.cx = m_oldRect.right - rectPage.right;
   m_sizeRelChange.cy = m_oldRect.bottom - rectPage.bottom;
   MoveWindow(&rectPage);
   m_oldRect = rectPage; 
}


/////////////////////////////////////////////////////////////////////////////
// Search helpers

void CResizePage::SetLastFind(LPCTSTR text, int flags)
{
	s_findText = text;
	s_findFlags = flags & ~(FIND_FIRST | FIND_BACKWARDS);
}

BOOL CResizePage::FindNext(BOOL backwards)
{
	if (s_findText.IsEmpty()) return FALSE;
	return DoFind(s_findText, s_findFlags | (backwards ? FIND_BACKWARDS : 0));
}

static BOOL IsWordChar(TCHAR c)
{
	return _istalnum((_TUCHAR) c) || c == _T('_') || c == _T('@') || c == _T('?') || c == _T('$');
}

// Substring search with the options of the lister search dialog
BOOL CResizePage::MatchText(LPCTSTR haystack, LPCTSTR needle, int flags)
{
	if (!haystack || !needle || !*needle) return FALSE;
	int n = lstrlen(needle);
	for (LPCTSTR p = haystack; *p; p++)
	{
		int cmp = (flags & FIND_MATCHCASE) ? _tcsncmp(p, needle, n) : _tcsnicmp(p, needle, n);
		if (cmp) continue;
		if (flags & FIND_WHOLEWORDS)
		{
			if (p > haystack && IsWordChar(p[-1])) continue;
			if (IsWordChar(p[n])) continue;
		}
		return TRUE;
	}
	return FALSE;
}

// Rich edit search. Rich Edit 1.0 can only search downwards, so a backward
// search looks for the last match before the current selection.
BOOL CResizePage::FindInRichEdit(CRichEditCtrl &re, LPCTSTR text, int flags)
{
	if (!re.m_hWnd || !text || !*text) return FALSE;
	DWORD reFlags = FR_DOWN;
	if (flags & FIND_MATCHCASE) reFlags |= FR_MATCHCASE;
	if (flags & FIND_WHOLEWORDS) reFlags |= FR_WHOLEWORD;

	CHARRANGE sel;
	re.GetSel(sel);
	FINDTEXTEX ft;
	ft.lpstrText = (LPTSTR) text;
	CHARRANGE found = { -1, -1 };

	if (!(flags & FIND_BACKWARDS))
	{
		ft.chrg.cpMin = (flags & FIND_FIRST) ? 0 : sel.cpMax;
		ft.chrg.cpMax = -1;
		if (re.FindText(reFlags, &ft) < 0) return FALSE;
		found = ft.chrgText;
	}
	else
	{
		long limit = (flags & FIND_FIRST) ? LONG_MAX : sel.cpMin;
		ft.chrg.cpMin = 0;
		ft.chrg.cpMax = -1;
		for (int guard = 0; guard < 100000; guard++)
		{
			long pos = re.FindText(reFlags, &ft);
			if (pos < 0 || pos >= limit) break;
			found = ft.chrgText;
			ft.chrg.cpMin = (ft.chrgText.cpMax > pos) ? ft.chrgText.cpMax : pos + 1;
		}
		if (found.cpMin < 0) return FALSE;
	}
	re.HideSelection(FALSE, FALSE);
	re.SetSel(found);
	// show a few lines of context above the match
	int line = re.LineFromChar(found.cpMin) - 3;
	if (line < 0) line = 0;
	re.LineScroll(line - re.GetFirstVisibleLine());
	re.SetFocus();
	return TRUE;
}

BOOL CResizePage::CopyTextToClipboard(CWnd *pOwner, const CString &text)
{
	if (!pOwner || !pOwner->OpenClipboard()) return FALSE;
	EmptyClipboard();
	SIZE_T size = (text.GetLength() + 1) * sizeof(TCHAR);
	HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, size);
	BOOL ok = FALSE;
	if (hMem)
	{
		LPVOID p = GlobalLock(hMem);
		if (p)
		{
			memcpy(p, (LPCTSTR) text, size);
			GlobalUnlock(hMem);
#ifdef _UNICODE
			ok = SetClipboardData(CF_UNICODETEXT, hMem) != NULL;
#else
			ok = SetClipboardData(CF_TEXT, hMem) != NULL;
#endif
		}
		if (!ok) GlobalFree(hMem);
	}
	CloseClipboard();
	return ok;
}

void CResizePage::OnShowWindow(BOOL bShow, UINT nStatus) 
{
   CPropertyPage::OnShowWindow(bShow, nStatus);
   
   if (m_first)
   {
      CRect TempRect;
      GetWindowRect(&TempRect);
      GetParent()->ScreenToClient(&TempRect);
      m_oldRect.top += TempRect.top; 
      m_oldRect.left += TempRect.left; 
      m_oldRect.bottom += TempRect.top; 
      m_oldRect.right += TempRect.left; 
      m_first=FALSE;
   }
}