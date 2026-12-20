// PageTree.cpp : implementation file
//

#include "stdafx.h"
#include <afxtempl.h>
#include "PageTree.h"
#include "tcoptions.h"
#include "peexe\peexe.h"

#ifdef _DEBUG
#define new DEBUG_NEW
#undef THIS_FILE
static char THIS_FILE[] = __FILE__;
#endif

extern OPTIONS op;

// images of the tree (see OnInitDialog)
enum { IMG_FOUND, IMG_NOTFOUND, IMG_DELAYED, IMG_NFDELAYED, IMG_MISSING, IMG_DELMISSING };

/////////////////////////////////////////////////////////////////////////////
// CPageTree property page
IMPLEMENT_DYNCREATE(CPageTree, CResizePage)

CPageTree::CPageTree() : CResizePage(CPageTree::IDD)
{
//{{AFX_DATA_INIT(CPageTree)
	FillTree = NULL;
	pImageList = NULL;
	m_ptr = NULL;
//}}AFX_DATA_INIT
}

CPageTree::~CPageTree()
{
	TRACE0("Delete TreePage \n");
	CleanUp();
}

void CPageTree::OnDestroy() 
{
	TRACE0("CPageTree : OnDestroy \n");
	CleanUp();
}

void CPageTree::CleanUp()
{
	TRACE0("CPageTree : CleanUp \n");
	if (pImageList) delete pImageList;
	pImageList = NULL;
}

void CPageTree::DoDataExchange(CDataExchange* pDX)
{
	CResizePage::DoDataExchange(pDX);
	//{{AFX_DATA_MAP(CPageTree)
	DDX_Control(pDX, IDC_TREE1, m_tree);
	//}}AFX_DATA_MAP
}


BEGIN_MESSAGE_MAP(CPageTree, CResizePage)
	//{{AFX_MSG_MAP(CPageTree)
	ON_WM_DESTROY()
	ON_BN_CLICKED(IDC_EXPANDALL, OnExpandAll)
	ON_BN_CLICKED(IDC_COLLAPSEALL, OnCollapseAll)
	ON_WM_CONTEXTMENU()
	ON_COMMAND_EX_RANGE(ID_EXPANDALL, ID_COPYTREE, OnMenu)
	ON_NOTIFY(NM_DBLCLK, IDC_TREE1, OnDblclkTree)
	//}}AFX_MSG_MAP
END_MESSAGE_MAP()

/////////////////////////////////////////////////////////////////////////////
// CPageTree message handlers
void CPageTree::Resize(CRect &rectPage)
{
	CResizePage::Resize(rectPage);

	m_tree.GetWindowRect(&m_rectTree);
	ScreenToClient(&m_rectTree);
	m_rectTree.right -= m_sizeRelChange.cx; // + rectPage.left;
	m_rectTree.bottom -= m_sizeRelChange.cy; // + rectPage.top;
	m_tree.MoveWindow(&m_rectTree);
}

// Fill the tree and expand it according to the options
void CPageTree::Fill()
{
	if (!m_tree.m_hWnd || !FillTree) return;
	m_tree.SetRedraw(FALSE);
	m_tree.DeleteAllItems();
	{
		CWait wait(this);
		((pfunc) FillTree) (m_ptr, m_tree, wait);
	}
	// Windows 8 and later always reported an "unknown" Windows version here, so the
	// root was never expanded: expand without testing the version of Windows
	if (op.expandtree)
		ExpandAll(TRUE);
	else
		m_tree.Expand(m_tree.GetRootItem(), TVE_EXPAND);
	m_tree.SelectItem(m_tree.GetRootItem());
	m_tree.SetRedraw(TRUE);
	m_tree.Invalidate();
}

void CPageTree::Renew(PVOID pPE) 
{
	m_ptr = pPE;
	if (m_tree.m_hWnd) 
		Fill();
}

BOOL CPageTree::OnInitDialog() 
{
	CResizePage::OnInitDialog();

	CBitmap      bitmap;
	pImageList = new CImageList();
	pImageList->Create(23, 16, ILC_COLOR16 | ILC_MASK, 4, 4);

	bitmap.LoadBitmap(IDB_FOUND);
	pImageList->Add(&bitmap, (COLORREF)0xFFFFFF);
	bitmap.DeleteObject();

	bitmap.LoadBitmap(IDB_NOTFOUND);
	pImageList->Add(&bitmap, (COLORREF)0xFFFFFF);
	bitmap.DeleteObject();

	bitmap.LoadBitmap(IDB_DELAYED);
	pImageList->Add(&bitmap, (COLORREF)0xFFFFFF);
	bitmap.DeleteObject();

	bitmap.LoadBitmap(IDB_NFDELAYED);
	pImageList->Add(&bitmap, (COLORREF)0xFFFFFF);
	bitmap.DeleteObject();

	bitmap.LoadBitmap(IDB_MISSING);
	pImageList->Add(&bitmap, (COLORREF)0xFFFFFF);
	bitmap.DeleteObject();

	bitmap.LoadBitmap(IDB_DELMISSING);
	pImageList->Add(&bitmap, (COLORREF)0xFFFFFF);
	bitmap.DeleteObject();

	m_tree.SetImageList(pImageList, TVSIL_NORMAL);

	Fill();
	return TRUE;  // return TRUE unless you set the focus to a control
	              // EXCEPTION: OCX Property Pages should return FALSE
}

/////////////////////////////////////////////////////////////////////////////
// Expand / collapse

void CPageTree::ExpandBranch(HTREEITEM hItem, UINT code)
{
	while (hItem)
	{
		if (m_tree.ItemHasChildren(hItem))
		{
			m_tree.Expand(hItem, code);
			ExpandBranch(m_tree.GetChildItem(hItem), code);
		}
		hItem = m_tree.GetNextSiblingItem(hItem);
	}
}

void CPageTree::ExpandAll(BOOL expand)
{
	if (!m_tree.m_hWnd) return;
	HTREEITEM hSel = m_tree.GetSelectedItem();
	m_tree.SetRedraw(FALSE);
	ExpandBranch(m_tree.GetRootItem(), expand ? TVE_EXPAND : TVE_COLLAPSE);
	if (!expand)	// keep the direct dependencies visible
		m_tree.Expand(m_tree.GetRootItem(), TVE_EXPAND);
	m_tree.SetRedraw(TRUE);
	m_tree.Invalidate();
	if (hSel) m_tree.EnsureVisible(hSel);
}

void CPageTree::OnExpandAll()
{
	ExpandAll(TRUE);
	m_tree.SetFocus();
}

void CPageTree::OnCollapseAll()
{
	ExpandAll(FALSE);
	m_tree.SetFocus();
}

/////////////////////////////////////////////////////////////////////////////
// Copy

CString CPageTree::GetItemDescription(HTREEITEM hItem)
{
	CString str = m_tree.GetItemText(hItem);
	int img, selImg;
	if (hItem != m_tree.GetRootItem() && m_tree.GetItemImage(hItem, img, selImg))
		switch (img)
		{
			case IMG_NOTFOUND:   str += "  [not found]"; break;
			case IMG_DELAYED:    str += "  [delay-load]"; break;
			case IMG_NFDELAYED:  str += "  [delay-load, not found]"; break;
			case IMG_MISSING:    str += "  [missing functions]"; break;
			case IMG_DELMISSING: str += "  [delay-load, missing functions]"; break;
		}
	return str;
}

void CPageTree::AppendBranchText(HTREEITEM hItem, int depth, CString &text)
{
	while (hItem)
	{
		for (int i = 0; i < depth; i++) text += "    ";
		text += GetItemDescription(hItem) + "\r\n";
		if (m_tree.ItemHasChildren(hItem))
			AppendBranchText(m_tree.GetChildItem(hItem), depth + 1, text);
		hItem = m_tree.GetNextSiblingItem(hItem);
	}
}

void CPageTree::CopySelected()
{
	HTREEITEM hItem = m_tree.GetSelectedItem();
	if (hItem) CopyTextToClipboard(this, m_tree.GetItemText(hItem));
}

void CPageTree::CopyTree()
{
	CString text;
	AppendBranchText(m_tree.GetRootItem(), 0, text);
	CopyTextToClipboard(this, text);
}

/////////////////////////////////////////////////////////////////////////////
// Search : all items are searched, collapsed branches included

void CPageTree::CollectItems(HTREEITEM hItem, CArray<HTREEITEM, HTREEITEM> &items)
{
	while (hItem)
	{
		items.Add(hItem);
		if (m_tree.ItemHasChildren(hItem))
			CollectItems(m_tree.GetChildItem(hItem), items);
		hItem = m_tree.GetNextSiblingItem(hItem);
	}
}

BOOL CPageTree::DoFind(LPCTSTR text, int flags)
{
	if (!m_tree.m_hWnd) return FALSE;
	CArray<HTREEITEM, HTREEITEM> items;
	CollectItems(m_tree.GetRootItem(), items);
	int n = (int) items.GetSize();
	if (!n) return FALSE;

	int cur = -1;
	HTREEITEM hSel = m_tree.GetSelectedItem();
	for (int i = 0; i < n && hSel; i++)
		if (items[i] == hSel) { cur = i; break; }

	BOOL back = (flags & FIND_BACKWARDS) != 0;
	int start;
	if (flags & FIND_FIRST) start = back ? n - 1 : 0;
	else start = back ? cur - 1 : cur + 1;

	for (int i = start; i >= 0 && i < n; i += back ? -1 : 1)
		if (MatchText(m_tree.GetItemText(items[i]), text, flags))
		{
			m_tree.EnsureVisible(items[i]);
			m_tree.SelectItem(items[i]);
			m_tree.SetFocus();
			return TRUE;
		}
	return FALSE;
}

/////////////////////////////////////////////////////////////////////////////
// Open a module in a new lister window

void CPageTree::OpenInLister(HTREEITEM hItem)
{
	if (!hItem) return;
	int img, selImg;
	if ((m_tree.GetItemImage(hItem, img, selImg) && (img == IMG_NOTFOUND || img == IMG_NFDELAYED))
		|| m_tree.GetItemData(hItem) == TREEDATA_BUILTIN)
	{
		MessageBeep(MB_ICONASTERISK);	// the file was not found / is not on disk
		return;
	}
	SHELLEXECUTEINFO sei  = { sizeof(sei ) };
	sei.fMask = SEE_MASK_DOENVSUBST;
	sei.nShow = SW_SHOWNORMAL;
	sei.lpFile = "%commander_exe%";
	CString file = m_tree.GetItemText(hItem);
	int arrow = file.Find("  ->  ");		// API set : "api-ms-win-xxx.dll  ->  host path"
	if (arrow >= 0) file = file.Mid(arrow + 6);
	CString com = "/S=L \"" + file + "\"";
	sei.lpParameters = com;
	if(ShellExecuteEx(&sei) == FALSE)
	{
		CString mess;
		mess.Format("ShellExecuteEx Error \narg : %s",(const char *)com);
		AfxMessageBox(mess,MB_ICONEXCLAMATION);
	}
}

void CPageTree::OnDblclkTree(NMHDR* pNMHDR, LRESULT* pResult)
{
	// a double click on an item with children expands it, otherwise open the module
	HTREEITEM hItem = m_tree.GetSelectedItem();
	*pResult = 0;
	if (hItem && !m_tree.ItemHasChildren(hItem))
	{
		OpenInLister(hItem);
		*pResult = 1;
	}
}

/////////////////////////////////////////////////////////////////////////////
// Context menu

void CPageTree::OnContextMenu(CWnd* pWnd, CPoint point) 
{
	if (pWnd->m_hWnd != m_tree.m_hWnd) return;
	if (point.x == -1 && point.y == -1)
	{	// from the keyboard: show the menu at the selected item
		CRect rc;
		HTREEITEM hSel = m_tree.GetSelectedItem();
		if (hSel && m_tree.GetItemRect(hSel, &rc, TRUE)) point = CPoint(rc.left, rc.bottom);
		else point = CPoint(0, 0);
		m_tree.ClientToScreen(&point);
	}
	else
	{	// select the item under the mouse
		CPoint pt = point;
		m_tree.ScreenToClient(&pt);
		UINT uFlags;
		HTREEITEM hItem = m_tree.HitTest(pt, &uFlags);
		if (hItem) m_tree.SelectItem(hItem);
	}
	CMenu menu;
	if (!menu.CreatePopupMenu()) return;
	menu.AppendMenu(MF_STRING, ID_OPENLISTER, "&Open in new Lister\tEnter");
	menu.AppendMenu(MF_SEPARATOR);
	menu.AppendMenu(MF_STRING, ID_EXPANDALL, "&Expand all\tNum *");
	menu.AppendMenu(MF_STRING, ID_COLLAPSEALL, "Co&llapse all\tNum /");
	menu.AppendMenu(MF_SEPARATOR);
	menu.AppendMenu(MF_STRING, ID_COPYITEM, "&Copy\tCtrl+C");
	menu.AppendMenu(MF_STRING, ID_COPYTREE, "Copy &whole tree");
	menu.TrackPopupMenu(TPM_LEFTALIGN | TPM_RIGHTBUTTON | TPM_LEFTBUTTON, point.x, point.y, this);
}

BOOL CPageTree::OnMenu(UINT nID) 
{
	switch(nID) {
		case ID_EXPANDALL:   ExpandAll(TRUE); break;
		case ID_COLLAPSEALL: ExpandAll(FALSE); break;
		case ID_OPENLISTER:  OpenInLister(m_tree.GetSelectedItem()); break;
		case ID_COPYITEM:    CopySelected(); break;
		case ID_COPYTREE:    CopyTree(); break;
	}
	return TRUE;
}

BOOL CPageTree::PreTranslateMessage(MSG* pMsg) 
{
	if (pMsg->message == WM_COPY)
	{	// sent by Total Commander (Ctrl+C / lc_copy)
		CopySelected();
		return TRUE;
	}
	if (pMsg->message == WM_KEYDOWN) 
	{
		BOOL ctrl = (0x8000 & GetKeyState(VK_CONTROL)) != 0;
		switch (pMsg->wParam)
		{
			case VK_MULTIPLY:	// numpad *
				ExpandAll(TRUE);
				return TRUE;
			case VK_DIVIDE:		// numpad /
				ExpandAll(FALSE);
				return TRUE;
			case VK_RETURN:		// was F3 before 2.25 (F3 is now "find next")
				if (pMsg->hwnd == m_tree.m_hWnd)
				{
					OpenInLister(m_tree.GetSelectedItem());
					return TRUE;
				}
				break;
			case 'C':
				if (ctrl && !(0x8000 & GetKeyState(VK_SHIFT)))
				{
					CopySelected();
					return TRUE;
				}
				break;
		}
	}
	return CResizePage::PreTranslateMessage(pMsg);
}
