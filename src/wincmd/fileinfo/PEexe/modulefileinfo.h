//==========================================
// Matt Pietrek
// Microsoft Systems Journal, Feb 1997
// FILE: MODULEFILEINFO.H
//==========================================
#ifndef __MODULEFILEINFO_H__
#define __MODULEFILEINFO_H__

// item data of the "Dll Dependency" tree items
#define TREEDATA_BUILTIN	1		// 16-bit Windows system module not present on disk

#include <vector>
#include "neexe.h"

class MODULE_DEPENDENCY_LIST;
//
// This structure represents one executable file in a module dependency list.
// Both the base filename and the complete path are stored.
class MODULE_FILE_INFO
{
private:
    MODULE_FILE_INFO * m_pNext;
	long	m_Address;
	CStringList m_Flist;
	char	*m_szBaseName;
	char	m_szFullName[MAX_PATH];
	BOOL	m_bFound, m_bIFound, m_Tested;
	// 16-bit NE module
	BOOL	m_bNE;
	BOOL	m_bBuiltin;				// standard Windows module (KERNEL, USER...) not on disk: checked with the built-in tables
	CString	m_neModule;				// name in the module reference table (KERNEL, USER, ...)
	std::vector<NE_IMPORT> m_neImports;
	CStringList m_missing;			// imported functions not exported by the module (after TestFunction)
	// API set (api-ms-win-*, ext-ms-*) : name imported by the program, the file is the host DLL
	CString	m_apiSet;
	
	friend class MODULE_DEPENDENCY_LIST;

public:
    MODULE_FILE_INFO( const PSTR pszFileName, long address, BOOL Found);
    ~MODULE_FILE_INFO( void ){}

    PSTR GetBaseName( void ){ return m_szBaseName; }
    PSTR GetFullName( void ){ return m_szFullName; }
	void SetImportedFPresent(BOOL pres) { m_bIFound = pres; };
	BOOL TestFunction( );
	CStringList *GetFList() { return &m_Flist; }

// *** FG	
	BOOL IsIFPresent() { return m_bIFound; };
	BOOL IsModuleFound() { return m_bFound; };
	void AddFunc(CString str) { m_Flist.AddTail(str); }

// *** NE
	// Set the functions imported from a 16-bit module and check them against its exports
	void SetNEImports(const char *moduleName, const std::vector<NE_IMPORT> &imports);
	BOOL IsNE() { return m_bNE; }
	BOOL IsBuiltin() { return m_bBuiltin; }
	const char *GetNEModuleName() { return m_neModule; }
	// Imported functions that the module does not export (valid after TestFunction)
	CStringList *GetMissing() { TestFunction(); return &m_missing; }

// *** API sets
	void SetApiSet(const char *name) { m_apiSet = name; }
	BOOL IsApiSet() { return !m_apiSet.IsEmpty(); }
	const char *GetApiSetName() { return m_apiSet; }
	// Text of the "Dll Dependency" tree item: full path, or "api-set.dll  ->  host path"
	CString GetDisplayName();
};

typedef MODULE_FILE_INFO * PMODULE_FILE_INFO;

#endif
