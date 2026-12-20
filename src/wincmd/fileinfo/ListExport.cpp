// ListExport.cpp : implementation file
//

#include "stdafx.h"
#include <afxtempl.h>
#include "ListExport.h"
#include "ListDlg.h"
#include <imagehlp.h>

#include "..\common\wait.h"

#ifdef _DEBUG
#define new DEBUG_NEW
#undef THIS_FILE
static char THIS_FILE[] = __FILE__;
#endif

#define FontSize 13
extern BOOL b_W95Protect;

/////////////////////////////////////////////////////////////////////////////
// CListExport property page

IMPLEMENT_DYNCREATE(CListExport, CResizePage)

CListExport::CListExport() : CResizePage(CListExport::IDD)
{
	//{{AFX_DATA_INIT(CListExport)
	m_undecorate = TRUE;
	m_bsort = FALSE;
	m_nbfunc = 0;
	//}}AFX_DATA_INIT
	m_pe = NULL;
	font = NULL;
	m_NbIF = 0;
	m_Hsize = 0;
	m_bsort = FALSE;
}

extern char inifilename[MAX_PATH];
CListExport::~CListExport()
{
	CleanUp();
}

void CListExport::OnDestroy() 
{
	TRACE0("CListExport : OnDestroy \n");
	CleanUp();
}

void CListExport::Renew(PE_EXE *pPE)
{
	m_pe=pPE;
	if (m_listmodule.m_hWnd) {
		m_listmodule.ResetContent();
		m_list.ResetContent();
		if (IsLoadable())
			Load();
	}
}

void CListExport::CleanUp()
{
	TRACE0("CListExport : CleanUp \n");
	if (font)	delete font;
	font = NULL;
	if (IsWindow(m_hWnd))   
	{
		UpdateData(TRUE);	
		char temp[50]; 
		WritePrivateProfileString( "Options", "Sort", _itoa(m_bsort, temp, 10), inifilename);
	}
}

void CListExport::DoDataExchange(CDataExchange* pDX)
{
	CPropertyPage::DoDataExchange(pDX);
	//{{AFX_DATA_MAP(CListExport)
	DDX_Control(pDX, IDC_LIST1, m_listmodule);
	DDX_Control(pDX, IDC_LIST2, m_list);
	DDX_Check(pDX, IDC_undecorate, m_undecorate);
	DDX_Check(pDX, IDC_CHECK1, m_bsort);
	DDX_Text(pDX, IDC_nbfunc, m_nbfunc);
	//}}AFX_DATA_MAP
}


BEGIN_MESSAGE_MAP(CListExport, CPropertyPage)
	//{{AFX_MSG_MAP(CListExport)
	ON_LBN_SELCHANGE(IDC_LIST1, OnSelchangeModules)
	ON_LBN_DBLCLK(IDC_LIST1, OnDblclkModules)
	ON_BN_CLICKED(IDC_undecorate, Onundecorate)
	ON_BN_CLICKED(IDC_BUTTON1, OnTestImport)
	ON_LBN_SELCHANGE(IDC_LIST2, OnSelchangeFunc)
	ON_BN_CLICKED(IDC_CHECK1, OnSort)
	ON_WM_DESTROY()
	ON_WM_CONTEXTMENU()
	ON_COMMAND_EX_RANGE(ID_COPY, ID_SELECTALL, OnMenu)
	ON_COMMAND(ID_OPENLISTER, OpenModuleInLister)
	ON_COMMAND(ID_TESTIMPORT, OnTestImport)
	//}}AFX_MSG_MAP
END_MESSAGE_MAP()

/////////////////////////////////////////////////////////////////////////////
// CListExport message handlers
void CListExport::Resize(CRect &rectPage)
{
   CResizePage::Resize(rectPage);

   m_list.GetWindowRect(&m_rectList);
   ScreenToClient(&m_rectList);
   m_rectList.right -= m_sizeRelChange.cx; 
   m_rectList.bottom -= m_sizeRelChange.cy;
   m_list.MoveWindow(&m_rectList);

   m_listmodule.GetWindowRect(&m_rectModule);
   ScreenToClient(&m_rectModule);
   m_rectModule.right -= m_sizeRelChange.cx;   
   m_listmodule.MoveWindow(&m_rectModule);
}

// The item data of each line of the module list points to its MODULE_FILE_INFO
// (line 0 = exported functions of the file itself, then the imported modules,
// then the delay-loaded modules)
PMODULE_FILE_INFO CListExport::GetModuleInfo(int sel)
{
	if (sel <= 0 || sel >= m_listmodule.GetCount()) return NULL;
	DWORD_PTR data = m_listmodule.GetItemData(sel);
	if (data == (DWORD_PTR) LB_ERR) return NULL;
	return (PMODULE_FILE_INFO) data;
}

void CListExport::Load()
{
		CString str;
		CWait wait(this);
		wait.SetStatus("Listing Modules...");
		
		m_NbIF = 0;
		m_pe->IsCoded();		//Test compressed and decompress
		str.Format("%s  ( Exported functions )", m_pe->GetBaseName() );
		int idx = m_listmodule.AddString( str );
		m_listmodule.SetItemData( idx, 0 );
		MODULE_DEPENDENCY_LIST *pDep = m_pe->GetDepends();
		if (pDep)
		{
			PMODULE_FILE_INFO pModInfo = pDep->GetNextModule( (PMODULE_FILE_INFO) 0 );
			if (pModInfo )
				while ( pModInfo = pDep->GetNextModule( pModInfo ) )
				{
					if ( pModInfo->IsNE() )
					{	// 16-bit module: show the module name, and the file if it was found
						if ( pModInfo->IsModuleFound() )
							str.Format("%s  ( %s )", pModInfo->GetNEModuleName(), pModInfo->GetBaseName() );
						else if ( pModInfo->IsBuiltin() )
							str.Format("%s  ( 16-bit Windows system module )", pModInfo->GetNEModuleName() );
						else
							str.Format("%s  ( not found )", pModInfo->GetNEModuleName() );
					}
					else if ( pModInfo->IsApiSet() )
						str.Format("%s  ( -> %s )", pModInfo->GetApiSetName(),
							pModInfo->IsModuleFound() ? pModInfo->GetBaseName() : "no host DLL" );
					else str = pModInfo->GetBaseName();
					idx = m_listmodule.AddString( str );
					m_listmodule.SetItemData( idx, (DWORD_PTR) pModInfo );
					m_NbIF++;
				}
			pModInfo = pDep->GetNextDelayedModule( (PMODULE_FILE_INFO) 0 );
			if (pModInfo )
				while ( pModInfo = pDep->GetNextDelayedModule( pModInfo ) )
				{
					if ( pModInfo->IsApiSet() )
						str.Format("%s  ( Delayed Import -> %s )", pModInfo->GetApiSetName(),
							pModInfo->IsModuleFound() ? pModInfo->GetBaseName() : "no host DLL" );
					else
						str.Format("%s  ( Delayed Import )", pModInfo->GetBaseName() );
					idx = m_listmodule.AddString( str );
					m_listmodule.SetItemData( idx, (DWORD_PTR) pModInfo );
				}
		}
		wait.SetStatus("Listing Functions...");
		AddFunction(0);
		m_listmodule.SetCurSel( 0 );
}

BOOL CListExport::OnInitDialog() 
{
	CResizePage::OnInitDialog();
	if (m_bsort) OnToggleListStyle();
	if (IsLoadable())
	{
		Load();
	}
	m_list.SetHorizontalExtent( m_Hsize * 10 );
/*
	font = new(CFont);
	font->CreateFont( -FontSize, 0, 0, 0, FW_THIN, 0, 0, 0, ANSI_CHARSET, OUT_DEVICE_PRECIS, CLIP_CHARACTER_PRECIS, PROOF_QUALITY, FF_MODERN, "Tahoma" ); // modern Courrier New
	m_list.SetFont( font );
*/
	
    return TRUE;  // return TRUE unless you set the focus to a control
                 // EXCEPTION: OCX Property Pages should return FALSE
}

void CListExport::OnToggleListStyle() 
{
	CRect rc;
	CFont *fnt = m_list.GetFont();
	m_list.GetWindowRect(&rc);
	ScreenToClient(&rc);
	m_ListStyle = m_list.GetStyle() ^ LBS_SORT | WS_VSCROLL | WS_HSCROLL | LBS_EXTENDEDSEL | LBS_NOTIFY;
	m_list.DestroyWindow();
	m_list.Create( m_ListStyle, rc, this, IDC_LIST2 );
	m_list.ModifyStyleEx( 0, WS_EX_CLIENTEDGE, SWP_DRAWFRAME );
	m_list.SetFont( fnt );
	UpdateData(FALSE);
}

#define SIZEBUFFER 1024
extern PSTR Undecorate(PSTR Textin, PSTR Textout, int len);

// Undecorate a function name if the option is set.
// 16-bit names are shown as "NAME @ordinal": only the name part is undecorated.
CString CListExport::FormatName(const CString &name)
{
	if (!m_undecorate || strncmp("ordinal ", name, 8) == 0) return name;
	CString base = name, suffix;
	int at = name.Find(" @");
	if (at > 0 && m_pe && m_pe->IsNE()) { base = name.Left(at); suffix = name.Mid(at); }
	char Textin[SIZEBUFFER], Textout[SIZEBUFFER];
	lstrcpyn(Textin, base, SIZEBUFFER);
	return CString(Undecorate(Textin, Textout, SIZEBUFFER)) + suffix;
}

void CListExport::AddFunction(int sel)
{
	m_list.ResetContent( );
	CString strTemp="";
	int i;
	m_Hsize =0;
	m_nbfunc = 0;
	if (sel)
	{
// Import Section
		PMODULE_FILE_INFO pModInfo = GetModuleInfo( sel );
		if (pModInfo)
		{
			CStringList *pFlist = pModInfo->GetFList();
			POSITION pos = pFlist->GetHeadPosition();
			while ( pos )
			{
				strTemp = FormatName( pFlist->GetNext(pos) );
				if (m_Hsize < strTemp.GetLength()) m_Hsize = strTemp.GetLength();
				m_list.AddString( strTemp );
				m_nbfunc ++;
			}
		}
	}
	else if ( m_pe->IsNE() )
	{
// Export Section of a 16-bit module : named and ordinal-only entry points
		std::vector<NE_EXPORT> ex = m_pe->GetNE()->GetExports();
		for (size_t j = 0; j < ex.size(); j++)
		{
			if ( ex[j].name.empty() )
				strTemp.Format( "ordinal %u", ex[j].ordinal );
			else 
			{
				strTemp.Format( "%s @%u", ex[j].name.c_str(), ex[j].ordinal );
				strTemp = FormatName( strTemp );
			}
			if (m_Hsize < strTemp.GetLength()) m_Hsize = strTemp.GetLength();
			m_list.AddString( strTemp );
			m_nbfunc ++;
		}
	}
	else
	{
// Export Section
		PIMAGE_EXPORT_DIRECTORY exportDir = m_pe->GetExportsDesc();
		if ( exportDir  && m_pe->IsValidPtr(( DWORD) exportDir )) 
		{
			PSTR	filename = (PSTR)m_pe->GetReadablePointerFromRVA( exportDir->Name );
			if (!(((DWORD) filename > (DWORD) exportDir + m_pe->GetFileSize()) || ((DWORD) filename < (DWORD) exportDir)))
			{
				PDWORD functions = ( PDWORD ) m_pe->GetReadablePointerFromRVA( exportDir->AddressOfFunctions );
				PWORD ordinals = (PWORD) m_pe->GetReadablePointerFromRVA( exportDir->AddressOfNameOrdinals );
				PDWORD name = ( PDWORD ) m_pe->GetReadablePointerFromRVA( exportDir->AddressOfNames);			
				for(i=0; i < (int) exportDir->NumberOfFunctions; i++)
				{
					BOOL found = FALSE;
					DWORD entryPointRVA = functions[i];
					if ( entryPointRVA == 0 ) continue; // Skip over gaps in exported function
					for ( int j=0; j < (int) exportDir->NumberOfNames; j++ )
						if ( ordinals[j] == i )
						{
							found = TRUE;
							PSTR Name = (PSTR) m_pe->GetReadablePointerFromRVA( name[j] );
							if ( !Name ) continue;
							if ( m_undecorate ) 	// Undecorate Name
							{
								char Textout[SIZEBUFFER];
								m_list.AddString( Undecorate(Name, Textout, SIZEBUFFER));								
							}
							else m_list.AddString( Name );
							m_nbfunc ++;
							int size = strlen(Name);
							if (m_Hsize < size) m_Hsize = size;
						}
					if (!found) 
					{	// exported by ordinal only : ordinal = index + base
						strTemp.Format( "ordinal %d", i + exportDir->Base );
						m_list.AddString( strTemp );
						m_nbfunc ++;
					}

				}
			}
		}
	}
	UpdateData(FALSE);
}

void CListExport::OnSelchangeModules() 
{
	CWait wait(this);
	wait.SetStatus("Listing Functions...");
	int sel = m_listmodule.GetCurSel( );
	if (sel == -1) return;
	AddFunction(sel);
	m_list.SetHorizontalExtent( m_Hsize *10 );
	m_listmodule.SetFocus();
}

void CListExport::Onundecorate() 
{
	// UpdateData(TRUE);
	m_undecorate = !m_undecorate;
	// keep the selected functions
	CArray<int, int> sel;
	int n = m_list.GetSelCount();
	if (n > 0)
	{
		sel.SetSize(n);
		m_list.GetSelItems(n, sel.GetData());
	}
	int top = m_list.GetTopIndex();
	AddFunction(m_listmodule.GetCurSel( ));
	m_list.SetHorizontalExtent( m_Hsize * 10 );
	for (int i = 0; i < sel.GetSize(); i++)
		m_list.SetSel( sel[i], TRUE );
	m_list.SetTopIndex( top );
	UpdateData(TRUE);
}

void CListExport::OnTestImport() 
{
	int sel = m_listmodule.GetCurSel( );
	PMODULE_FILE_INFO pModInfo = GetModuleInfo( sel );
	if (!pModInfo) return;

	if ( pModInfo->IsNE() )
	{	// 16-bit module : the imports were checked against its export tables
		if ( !pModInfo->IsModuleFound() && !pModInfo->IsBuiltin() )
			AfxMessageBox("Cannot find Module ");
		else if ( pModInfo->GetMissing()->IsEmpty() )
			AfxMessageBox( pModInfo->IsBuiltin()
				? "16-bit Windows system module (not on disk) : all imported functions are in its export table"
				: "Module found and all imported functions are exported by it" );
		else
		{
			ListDlg ldlg( pModInfo->GetMissing() );
			ldlg.DoModal();
		}
		return;
	}

	// the export table of the module is read from the file (32- or 64-bit)
	if ( !pModInfo->IsModuleFound() )
		AfxMessageBox("Cannot find Module ");
	else if ( pModInfo->GetMissing()->IsEmpty() )
		AfxMessageBox("Module found and all imported functions are exported by it");
	else
	{
		ListDlg ldlg( pModInfo->GetMissing() );
		ldlg.DoModal();
	}
}

/////////////////////////////////////////////////////////////////////////////
// Copy : several functions can be selected (Shift/Ctrl + click)

CString CListExport::GetFunctionsText(BOOL all)
{
	CString text, item;
	int n = m_list.GetCount();
	for (int i = 0; i < n; i++)
		if (all || m_list.GetSel(i) > 0)
		{
			m_list.GetText(i, item);
			if (!text.IsEmpty()) text += "\r\n";
			text += item;
		}
	return text;
}

void CListExport::CopyFunctions(BOOL all)
{
	CString text = GetFunctionsText(all);
	if (!text.IsEmpty()) CopyTextToClipboard(this, text);
}

void CListExport::SelectAllFunctions()
{
	if (m_list.GetCount() > 0)
		m_list.SelItemRange(TRUE, 0, m_list.GetCount() - 1);
	CopyFunctions(FALSE);
}

void CListExport::OnSelchangeFunc() 
{
	// the selected functions are copied to the clipboard as before
	CopyFunctions(FALSE);
}

void CListExport::OnSort() 
{
	// UpdateData(TRUE);
	m_bsort = !m_bsort;
	OnToggleListStyle();
	int sel = m_listmodule.GetCurSel( );
	if (sel == -1) return;
	AddFunction(sel);
	m_list.SetHorizontalExtent( m_Hsize * 10 );
	UpdateData(TRUE);
}

/////////////////////////////////////////////////////////////////////////////
// Search : functions of the current module first, then of the next modules

void CListExport::SelectFunction(int index)
{
	if (m_list.GetCount() > 0)
		m_list.SelItemRange(FALSE, 0, m_list.GetCount() - 1);
	m_list.SetSel(index, TRUE);
	m_list.SetCaretIndex(index, FALSE);
	int top = index - 3;
	m_list.SetTopIndex(top < 0 ? 0 : top);
	m_list.SetFocus();
}

BOOL CListExport::FindInFunctions(LPCTSTR text, int flags, int start)
{
	CString item;
	int n = m_list.GetCount();
	BOOL back = (flags & FIND_BACKWARDS) != 0;
	for (int i = start; i >= 0 && i < n; i += back ? -1 : 1)
	{
		m_list.GetText(i, item);
		if (MatchText(item, text, flags))
		{
			SelectFunction(i);
			return TRUE;
		}
	}
	return FALSE;
}

BOOL CListExport::DoFind(LPCTSTR text, int flags)
{
	if (!m_listmodule.m_hWnd || !IsLoadable()) return FALSE;
	int nMod = m_listmodule.GetCount();
	if (nMod <= 0) return FALSE;
	BOOL back = (flags & FIND_BACKWARDS) != 0;
	int curMod = m_listmodule.GetCurSel();
	if (curMod < 0) curMod = 0;

	int mod, start;
	if (flags & FIND_FIRST)
	{
		mod = back ? nMod - 1 : 0;
		start = -2;	// beginning (or end) of the list
	}
	else
	{
		mod = curMod;
		int caret = m_list.GetCaretIndex();
		if (m_list.GetSelCount() <= 0) caret = back ? m_list.GetCount() : -1;
		start = back ? caret - 1 : caret + 1;
	}

	CWait wait(this);
	wait.SetStatus("Searching...");
	for ( ; mod >= 0 && mod < nMod; mod += back ? -1 : 1)
	{
		if (mod != m_listmodule.GetCurSel())
		{
			m_listmodule.SetCurSel(mod);
			AddFunction(mod);
			m_list.SetHorizontalExtent( m_Hsize * 10 );
		}
		if (start == -2) start = back ? m_list.GetCount() - 1 : 0;
		if (FindInFunctions(text, flags, start)) return TRUE;
		start = -2;
	}
	// not found : go back to the module shown before the search
	if (m_listmodule.GetCurSel() != curMod)
	{
		m_listmodule.SetCurSel(curMod);
		AddFunction(curMod);
		m_list.SetHorizontalExtent( m_Hsize * 10 );
	}
	return FALSE;
}

/////////////////////////////////////////////////////////////////////////////
// Open an imported module in a new lister window

void CListExport::OpenModuleInLister()
{
	PMODULE_FILE_INFO pModInfo = GetModuleInfo( m_listmodule.GetCurSel() );
	if (!pModInfo) return;
	if (!pModInfo->IsModuleFound())
	{
		MessageBeep(MB_ICONASTERISK);
		return;
	}
	SHELLEXECUTEINFO sei  = { sizeof(sei ) };
	sei.fMask = SEE_MASK_DOENVSUBST;
	sei.nShow = SW_SHOWNORMAL;
	sei.lpFile = "%commander_exe%";
	CString com = "/S=L \"" + (CString) pModInfo->GetFullName() + "\"";
	sei.lpParameters = com;
	if(ShellExecuteEx(&sei) == FALSE)
	{
		CString mess;
		mess.Format("ShellExecuteEx Error \narg : %s",(const char *)com);
		AfxMessageBox(mess,MB_ICONEXCLAMATION);
	}
}

void CListExport::OnDblclkModules()
{
	OpenModuleInLister();
}

/////////////////////////////////////////////////////////////////////////////
// Context menus

void CListExport::OnContextMenu(CWnd* pWnd, CPoint point) 
{
	CMenu menu;
	if (!menu.CreatePopupMenu()) return;
	if (pWnd->m_hWnd == m_list.m_hWnd)
	{
		menu.AppendMenu(MF_STRING | (m_list.GetSelCount() > 0 ? 0 : MF_GRAYED), ID_COPY, "&Copy selected\tCtrl+C");
		menu.AppendMenu(MF_STRING, ID_COPY_S, "Copy &all");
		menu.AppendMenu(MF_STRING, ID_SELECTALL, "&Select all\tCtrl+A");
	}
	else if (pWnd->m_hWnd == m_listmodule.m_hWnd)
	{
		if (point.x != -1 || point.y != -1)
		{	// select the module under the mouse
			CPoint pt = point;
			m_listmodule.ScreenToClient(&pt);
			BOOL outside;
			UINT item = m_listmodule.ItemFromPoint(pt, outside);
			if (!outside && (int) item != m_listmodule.GetCurSel())
			{
				m_listmodule.SetCurSel(item);
				OnSelchangeModules();
			}
		}
		PMODULE_FILE_INFO pModInfo = GetModuleInfo( m_listmodule.GetCurSel() );
		UINT state = (pModInfo && pModInfo->IsModuleFound()) ? 0 : MF_GRAYED;
		menu.AppendMenu(MF_STRING | state, ID_OPENLISTER, "&Open in new Lister\tEnter");
		menu.AppendMenu(MF_STRING | (pModInfo ? 0 : MF_GRAYED), ID_TESTIMPORT, "&Test imported functions");
	}
	else return;
	if (point.x == -1 && point.y == -1)
	{
		CRect rc;
		pWnd->GetWindowRect(&rc);
		point = rc.TopLeft();
	}
	menu.TrackPopupMenu(TPM_LEFTALIGN | TPM_RIGHTBUTTON | TPM_LEFTBUTTON, point.x, point.y, this);
}

BOOL CListExport::OnMenu(UINT nID) 
{
	switch(nID) {
		case ID_COPY:      CopyFunctions(FALSE); break;
		case ID_COPY_S:    CopyFunctions(TRUE); break;
		case ID_SELECTALL: SelectAllFunctions(); break;
	}
	return TRUE;
}

BOOL CListExport::PreTranslateMessage(MSG* pMsg) 
{
	if (pMsg->message == WM_COPY)
	{	// Ctrl+C in Total Commander (lc_copy)
		CopyFunctions(FALSE);
		return TRUE;
	}
	if (pMsg->message == EM_SETSEL)
	{	// Ctrl+A in Total Commander (lc_selectall)
		SelectAllFunctions();
		return TRUE;
	}
	if (pMsg->message == WM_KEYDOWN ) 
	{
		BOOL ctrl = (0x8000 & GetKeyState(VK_CONTROL)) != 0;
		BOOL alt = (0x8000 & GetKeyState(VK_MENU)) != 0;
		if (ctrl && !alt)
		{
			if (pMsg->wParam == 'C')
			{
				CopyFunctions(FALSE);
				return TRUE;
			}
			if (pMsg->wParam == 'A')
			{
				SelectAllFunctions();
				return TRUE;
			}
		}
		else if (!alt)
		{
			if (pMsg->wParam == 'U')
			{
				Onundecorate();
				return TRUE;
			}
			if (pMsg->wParam == 'S')
			{
				OnSort();
				return TRUE;
			}
			// Enter : open the selected module in a new lister (was F3 before 2.25,
			// F3 is now "find next")
			if (pMsg->wParam == VK_RETURN && pMsg->hwnd == m_listmodule.m_hWnd)
			{
				OpenModuleInLister();
				return TRUE;
			}
		}
	}
	return CResizePage::PreTranslateMessage(pMsg);
}
