//==========================================
// Matt Pietrek
// Microsoft Systems Journal, Feb 1997
// FILE: MODULEFILEINFO.CPP
//==========================================
#include "stdafx.h"

#include <windows.h>
#include "modulefileinfo.h"
#include "peexe.h"

#include "..\..\..\common\ffile.h"
extern BOOL b_W95Protect;

MODULE_FILE_INFO::MODULE_FILE_INFO( const PSTR pszFileName, long address, BOOL found)
{
    m_pNext = NULL;
	m_bFound = found;
	m_bIFound = TRUE;
	m_Tested = FALSE;
	m_bNE = FALSE;
	m_bBuiltin = FALSE;
	m_Address = address;
    // Initialize the new MODULE_FILE_INFO, and stick it at the head of the list.
    lstrcpyn( m_szFullName, pszFileName, sizeof(m_szFullName) );
	if (found) m_szBaseName = (char *) ::GetBaseName(m_szFullName);
	else m_szBaseName = m_szFullName;
}

void MODULE_FILE_INFO::SetNEImports(const char *moduleName, const std::vector<NE_IMPORT> &imports)
{
	m_bNE = TRUE;
	m_neModule = moduleName;
	m_neImports = imports;
	m_Flist.RemoveAll();
	m_missing.RemoveAll();

	NE_MODULE target;
	BOOL bTarget = m_bFound && target.LoadFile(m_szFullName);
	// KRNL386.EXE, USER.EXE, GDI.EXE... do not exist on 64-bit Windows (no NTVDM):
	// check the imports of the standard modules against the built-in export tables
	m_bBuiltin = !bTarget && NE_IsKnownModule(moduleName);
	for (size_t i = 0; i < imports.size(); i++)
	{
		const NE_IMPORT &imp = imports[i];
		CString name = NE_MODULE::ImportDisplayName(imp, bTarget ? &target : NULL, moduleName).c_str();
		m_Flist.AddTail(name);
		BOOL exists = TRUE;
		if (bTarget)
			exists = target.HasExport(imp);
		else if (m_bBuiltin)
		{
			unsigned ord;
			exists = imp.name.empty() ? (NE_KnownExportName(moduleName, imp.ordinal) != NULL)
			                          : NE_KnownExportOrdinal(moduleName, imp.name.c_str(), ord);
		}
		if (!exists)
			m_missing.AddTail(name);
	}
	m_Tested = TRUE;
	m_bIFound = (bTarget || m_bBuiltin) && m_missing.IsEmpty();
}

// Check that every imported function is in the export table of the module.
// The export table is read from the file : this works for 32- and 64-bit DLLs
// whatever the bitness of Total Commander, and runs no code of the DLL
// (it used LoadLibraryEx + GetProcAddress before).
BOOL MODULE_FILE_INFO::TestFunction( )
{
	if ( m_bNE || m_Tested ) return m_bIFound;	// NE : already checked against the NE export tables
	m_Tested = TRUE;
	m_bIFound = TRUE;
	m_missing.RemoveAll();
	if ( !m_bFound ) return m_bIFound;

	PE_EXE pe( m_szFullName );
	std::set<std::string> names;
	std::set<DWORD> ordinals;
	if ( !pe.GetExportSet( names, ordinals ) ) 
	{	// no export table (or not a PE file) : every imported function is missing
		if ( pe.IsValid() && !m_Flist.IsEmpty() )
		{
			m_missing.AddTail( &m_Flist );
			m_bIFound = FALSE;
		}
		return m_bIFound;
	}
	POSITION pos = m_Flist.GetHeadPosition();
	while ( pos )
	{
		CString func = m_Flist.GetNext(pos);
		if (strncmp(func, "<invalid name>", 14) == 0) continue;
		BOOL present;
		if (strncmp("ordinal ", func, 8) == 0)
			present = ordinals.count( (DWORD) atoi((LPCTSTR) func + 8) ) != 0;
		else
			present = names.count( (LPCTSTR) func ) != 0;
		if ( !present ) m_missing.AddTail( func );
	}
	m_bIFound = m_missing.IsEmpty();
	return m_bIFound;
}

CString MODULE_FILE_INFO::GetDisplayName()
{
	if ( m_apiSet.IsEmpty() ) return m_szFullName;
	CString str;
	if ( m_bFound ) str.Format( "%s  ->  %s", (LPCTSTR) m_apiSet, m_szFullName );
	else str.Format( "%s  (API set without a host DLL on this Windows)", (LPCTSTR) m_apiSet );
	return str;
}
