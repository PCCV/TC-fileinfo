//==========================================
// Matt Pietrek
// Microsoft Systems Journal, Feb 1997
// FILE: DEPENDENCYLIST.CPP
//==========================================
#include "stdafx.h"

#include <windows.h>
#include <malloc.h>
#pragma hdrstop
#include "dependencylist.h"
#include <delayimp.h>
#include <wctype.h>

#include "..\..\..\common\ffile.h"

BOOL test_Name( PCHAR str);

/////////////////////////////////////////////////////////////////////////////
// API sets (Windows 10 and later)
//
// "api-ms-win-*" and "ext-ms-*" are not files: the loader maps them to a host DLL
// (KERNELBASE.dll, ucrtbase.dll...) with the API set schema that Windows maps in
// every process (PEB->ApiSetMap). Only the schema version 6 (Windows 10 / 11) is
// read; on older Windows the names are searched as files as before.

struct API_SET_NAMESPACE_V6 { ULONG Version, Size, Flags, Count, EntryOffset, HashOffset, HashFactor; };
struct API_SET_NAMESPACE_ENTRY_V6 { ULONG Flags, NameOffset, NameLength, HashedLength, ValueOffset, ValueCount; };
struct API_SET_VALUE_ENTRY_V6 { ULONG Flags, NameOffset, NameLength, ValueOffset, ValueLength; };

static const BYTE *GetApiSetMap()
{
	// TEB->ProcessEnvironmentBlock, then PEB->ApiSetMap (same offsets on x86/x64/ARM64)
	const BYTE *teb = (const BYTE *) NtCurrentTeb();
	if ( !teb ) return NULL;
	const BYTE *peb = *(const BYTE * const *)(teb + (sizeof(void *) == 8 ? 0x60 : 0x30));
	if ( !peb ) return NULL;
	const BYTE *map = *(const BYTE * const *)(peb + (sizeof(void *) == 8 ? 0x68 : 0x38));
	if ( !map || ((const API_SET_NAMESPACE_V6 *) map)->Version != 6 ) return NULL;
	return map;
}

// Returns TRUE if pszName is an API set known to this Windows ("host" = host DLL,
// empty if the API set has no host on this system). FALSE = not an API set name, or
// no schema: search the name as a file.
static BOOL ResolveApiSet( PCSTR pszName, CString &host )
{
	host.Empty();
	if ( _strnicmp( pszName, "api-", 4 ) && _strnicmp( pszName, "ext-", 4 ) ) return FALSE;
	const BYTE *map = GetApiSetMap();
	if ( !map ) return FALSE;
	const API_SET_NAMESPACE_V6 *ns = (const API_SET_NAMESPACE_V6 *) map;
	if ( ns->Count > 100000 ) return FALSE;

	// the loader compares the name without ".dll" up to its last hyphen
	// ("api-ms-win-core-synch-l1-2-1" matches the entry "api-ms-win-core-synch-l1-2")
	CString name( pszName );
	if ( name.GetLength() > 4 && !name.Right(4).CompareNoCase(".dll") ) name = name.Left( name.GetLength() - 4 );
	int hyphen = name.ReverseFind('-');
	if ( hyphen <= 0 ) return FALSE;
	int keyLen = hyphen;

	const API_SET_NAMESPACE_ENTRY_V6 *entries = (const API_SET_NAMESPACE_ENTRY_V6 *)(map + ns->EntryOffset);
	for ( ULONG i = 0; i < ns->Count; i++ )
	{
		const API_SET_NAMESPACE_ENTRY_V6 &e = entries[i];
		if ( (int)(e.HashedLength / sizeof(WCHAR)) != keyLen ) continue;
		const WCHAR *ename = (const WCHAR *)(map + e.NameOffset);
		int k;
		for ( k = 0; k < keyLen; k++ )
		{
			WCHAR c1 = ename[k], c2 = (WCHAR)(unsigned char) name[k];
			if ( towlower(c1) != towlower(c2) ) break;
		}
		if ( k < keyLen ) continue;

		// default host : the value without importer name
		const API_SET_VALUE_ENTRY_V6 *values = (const API_SET_VALUE_ENTRY_V6 *)(map + e.ValueOffset);
		const API_SET_VALUE_ENTRY_V6 *v = NULL;
		for ( ULONG j = 0; j < e.ValueCount; j++ )
			if ( values[j].NameLength == 0 ) { v = &values[j]; break; }
		if ( !v && e.ValueCount ) v = &values[0];
		if ( v && v->ValueLength )
		{
			const WCHAR *h = (const WCHAR *)(map + v->ValueOffset);
			for ( ULONG c = 0; c < v->ValueLength / sizeof(WCHAR); c++ )
				host += (char) h[c];
		}
		return TRUE;
	}
	return TRUE;	// api-/ext- name unknown to this Windows : no host
}

// 32 or 64 for a PE file, 0 otherwise
static int PEBitness( PCSTR pszPath )
{
	HANDLE h = CreateFile( pszPath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL );
	if ( h == INVALID_HANDLE_VALUE ) return 0;
	int bits = 0;
	IMAGE_DOS_HEADER dos;
	DWORD read;
	if ( ReadFile( h, &dos, sizeof(dos), &read, NULL ) && read == sizeof(dos) && dos.e_magic == IMAGE_DOS_SIGNATURE
		&& dos.e_lfanew > 0 && SetFilePointer( h, dos.e_lfanew, NULL, FILE_BEGIN ) != INVALID_SET_FILE_POINTER )
	{
		BYTE nt[4 + sizeof(IMAGE_FILE_HEADER) + 2];
		if ( ReadFile( h, nt, sizeof(nt), &read, NULL ) && read == sizeof(nt) && *(DWORD *) nt == IMAGE_NT_SIGNATURE )
		{
			WORD magic = *(WORD *)(nt + 4 + sizeof(IMAGE_FILE_HEADER));
			bits = (magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC) ? 64 : (magic == IMAGE_NT_OPTIONAL_HDR32_MAGIC) ? 32 : 0;
		}
	}
	CloseHandle( h );
	return bits;
}

// System directory of the bitness of the file : a 32-bit program loads its DLLs from
// SysWOW64 on 64-bit Windows, a 64-bit one from the real System32
static void GetSystemDirForImage( BOOL image64, char *dir, UINT size )
{
	*dir = 0;
	BOOL process64 = sizeof(void *) == 8;
	if ( !image64 && process64 )
	{
		typedef UINT (WINAPI *PGETSYSWOW64DIR)(LPSTR, UINT);
		PGETSYSWOW64DIR p = (PGETSYSWOW64DIR) GetProcAddress( GetModuleHandle("kernel32.dll"), "GetSystemWow64DirectoryA" );
		if ( p && p( dir, size ) ) return;
	}
	else if ( image64 && !process64 )
	{
		BOOL wow64 = FALSE;
		typedef BOOL (WINAPI *PISWOW64)(HANDLE, PBOOL);
		PISWOW64 p = (PISWOW64) GetProcAddress( GetModuleHandle("kernel32.dll"), "IsWow64Process" );
		if ( p && p( GetCurrentProcess(), &wow64 ) && wow64 && GetWindowsDirectory( dir, size ) )
		{	// 32-bit Total Commander on 64-bit Windows : System32 is redirected, use Sysnative
			lstrcatA( dir, "\\Sysnative" );
			return;
		}
	}
	GetSystemDirectory( dir, size );
}

BOOL MODULE_DEPENDENCY_LIST::FindImportedModule( PCSTR pszName, PSTR szPath, BOOL &bApiSet )
{
	*szPath = 0;
	bApiSet = FALSE;
	BOOL image64 = m_pPE->Is64bits() ? TRUE : FALSE;
	char sysDir[MAX_PATH];
	GetSystemDirForImage( image64, sysDir, MAX_PATH );

	CString host;
	if ( ResolveApiSet( pszName, host ) )
	{
		bApiSet = TRUE;
		if ( host.IsEmpty() ) return FALSE;
		CString path = CString(sysDir) + "\\" + host;		// the host DLLs are in the system directory
		if ( GetFileAttributes( path ) == INVALID_FILE_ATTRIBUTES ) return FALSE;
		lstrcpyn( szPath, path, MAX_PATH );
		return TRUE;
	}

	// Search order of the loader: application directory, system directory,
	// 16-bit system directory, Windows directory, current directory, PATH.
	// Like the loader, skip the DLLs of the other bitness.
	CString dirs = m_pPE->GetPath();
	dirs += ";";
	dirs += sysDir;
	char winDir[MAX_PATH];
	if ( GetWindowsDirectory( winDir, MAX_PATH ) )
	{
		dirs += ";";
		dirs += CString(winDir) + "\\SYSTEM;" + winDir;
	}
	char curDir[MAX_PATH];
	if ( GetCurrentDirectory( MAX_PATH, curDir ) ) { dirs += ";"; dirs += curDir; }
	DWORD len = GetEnvironmentVariable( "PATH", NULL, 0 );
	if ( len )
	{
		CString path;
		GetEnvironmentVariable( "PATH", path.GetBuffer( len ), len );
		path.ReleaseBuffer();
		dirs += ";" + path;
	}
	int pos = 0;
	CString firstFound;
	while ( pos >= 0 )
	{
		CString dir = dirs.Tokenize( ";", pos );
		if ( pos < 0 ) break;
		dir.Trim();
		dir.Trim('"');
		if ( dir.IsEmpty() ) continue;
		if ( dir.Right(1) != "\\" ) dir += "\\";
		CString file = dir + pszName;
		if ( GetFileAttributes( file ) == INVALID_FILE_ATTRIBUTES ) continue;
		int bits = PEBitness( file );
		if ( bits == 0 || bits == (image64 ? 64 : 32) )
		{
			lstrcpyn( szPath, file, MAX_PATH );
			return TRUE;
		}
		if ( firstFound.IsEmpty() ) firstFound = file;
	}
	if ( !firstFound.IsEmpty() )
	{	// only a DLL of the other bitness: show it anyway
		lstrcpyn( szPath, firstFound, MAX_PATH );
		return TRUE;
	}
	return FALSE;
}

MODULE_DEPENDENCY_LIST::MODULE_DEPENDENCY_LIST(  )
{
	m_errorType = errMDL_GENERAL_FAILURE;
	m_cModules = 0;
	m_cDelayedModules = 0;
	m_pList = 0;
	m_pListDelayed = 0;
	m_pPE = NULL;
}

void MODULE_DEPENDENCY_LIST::LoadPE( PE_EXE *pPE )
{
	m_pPE = pPE;

	// If a path was part of the input filename, save the current directory, then switch to the new directory.
	char szOriginalPath[MAX_PATH];
	if ( *(pPE->GetPath()) != '\0')
	{	
		GetCurrentDirectory(MAX_PATH, szOriginalPath);  // Save original dir
		SetCurrentDirectory( pPE->GetPath() );				 // Switch to app's dir
	}

	if ( pPE->IsNE() )
		m_errorType = AddNEModules( );
	else
	{
		m_errorType = AddDirectModule( );
		m_errorType = AddDirectDelayedModule( );
	}
	 
	if ( *(pPE->GetPath()) != '\0')
		SetCurrentDirectory( szOriginalPath );
}

MODULE_DEPENDENCY_LIST::MODULE_DEPENDENCY_LIST( PE_EXE *pPE )
{
	MODULE_DEPENDENCY_LIST(  );
	LoadPE( pPE );
}

void MODULE_DEPENDENCY_LIST::DeletePList(PMODULE_FILE_INFO pList)
{
	 PMODULE_FILE_INFO pTemp;
	 // Delete each MODULE_FILE_INFO structures in the regular linked list
	 pTemp = pList;
	 while ( pTemp )
	 {
		  pTemp = pList->m_pNext;
		  delete pList;
		  pList = pTemp;
	 }
 	m_cModules = 0;
	m_cDelayedModules = 0;

}

MODULE_DEPENDENCY_LIST::~MODULE_DEPENDENCY_LIST( )
{
	DeletePList( m_pList );
	DeletePList( m_pListDelayed );

	m_pList = 0;
	m_pListDelayed = 0;
}

// Given the name of a file, find the MODULE_FILE_INFO structure that
// represents it.  The fFullName parameter specifies whether the full path
// names or just the base file names will be compared.
PMODULE_FILE_INFO MODULE_DEPENDENCY_LIST::LookupModule( PSTR pszFileName, BOOL fFullName )
{
	PMODULE_FILE_INFO p = m_pList;  // Start at the list head
	while ( p ) // While there's still entries in the list...
	{
		PSTR pszCompName = fFullName ? p->m_szFullName : p->m_szBaseName;
		if ( !fFullName && p->IsApiSet() ) pszCompName = (PSTR) p->GetApiSetName();	// imported name
		if ( 0 == lstrcmpi( pszFileName, pszCompName ) )
			return p;
		p = p->m_pNext;
	}
	return 0;
}

PSTR MODULE_DEPENDENCY_LIST::GetErrorString( void )
{
	switch ( m_errorType )
	{
		case errMDL_NO_ERROR:		return "No error";
		case errMDL_FILE_NOT_FOUND:	return "File not found";
		case errMDL_NOT_PE_FILE:	return "Not a PE file";
		case errMDL_GENERAL_FAILURE:return "General failure";
		default:					return "<Error ???>";
	}
}

errModuleDependencyList MODULE_DEPENDENCY_LIST::AddDirectModule()
{
	PSTR pszBaseName;

	if (m_pList) 	DeletePList( m_pList );
	m_pList = new MODULE_FILE_INFO( (const PSTR) m_pPE->GetName(), 0, FALSE);
	if ( !m_pList ) return errMDL_GENERAL_FAILURE;	
	PMODULE_FILE_INFO pNew = m_pList;
	PMODULE_FILE_INFO pTemp;
	BOOL  findyet = FALSE;
// correct bug from Cygwin
	ULONG lastNameAdd = -1;

	m_cModules++;
	if ( FALSE == m_pPE->IsValid() )	 // A valid PE file???
		return (errModuleDependencyList)m_pPE->GetErrorType();
	if (0 == m_pPE->GetDataDirectoryEntrySize( IMAGE_DIRECTORY_ENTRY_IMPORT )) 
		return errMDL_NO_ERROR;

	PIMAGE_IMPORT_DESCRIPTOR pImportDir = m_pPE->GetImportsDesc();
	DWORD Importsz = m_pPE->GetImportsSz();
	if ( !pImportDir ) return errMDL_NO_ERROR;
	if ( !m_pPE->IsValidPtr( (DWORD) pImportDir))
	{
		pNew->m_pNext = new MODULE_FILE_INFO( "Error in IMPORT TABLE", 0, FALSE);
		return errMDL_NO_ERROR;
	} 
	while ( pszBaseName = (PSTR) m_pPE->GetReadablePointerFromRVA(pImportDir->Name))
	{
// correct bug from Cygwin
		if ( lastNameAdd == pImportDir->Name)
		{
			pImportDir++;
			continue;
		} lastNameAdd = pImportDir->Name;
// end
		char szPath[MAX_PATH];
		if ( pszBaseName )
		{
			pTemp = LookupModule( pszBaseName, FALSE );	
			findyet = (pTemp != NULL);
			if ( !findyet )
			{
				BOOL bApiSet;
				BOOL found = FindImportedModule( pszBaseName, szPath, bApiSet );
				pTemp = pNew->m_pNext = new MODULE_FILE_INFO( found ? szPath : pszBaseName, pImportDir->Name, found );
				if ( bApiSet ) pTemp->SetApiSet( pszBaseName );
			}
			CString strTemp="";

//	Add function
			PIMAGE_THUNK_DATA32 thunk, thunkIAT=0;
			PIMAGE_THUNK_DATA64 thunk64, thunkIAT64=0;
			thunk = (PIMAGE_THUNK_DATA32)pImportDir->Characteristics;
			thunkIAT = (PIMAGE_THUNK_DATA32)pImportDir->FirstThunk;

			if ( thunk == 0 )   // No Characteristics field?
			{
				thunk = thunkIAT;
				if ( thunk == 0 ) return errMDL_GENERAL_FAILURE;
			}
			thunk = (PIMAGE_THUNK_DATA32)m_pPE->GetReadablePointerFromRVA((DWORD) thunk);
			if (!thunk ) return errMDL_GENERAL_FAILURE;
			thunkIAT = (PIMAGE_THUNK_DATA32) m_pPE->GetReadablePointerFromRVA((DWORD)thunkIAT);
			if (m_pPE->Is64bits()) 
			{
				thunk64 = (PIMAGE_THUNK_DATA64) thunk;
				thunkIAT64 = (PIMAGE_THUNK_DATA64) thunkIAT;

				while ( 1 ) // Loop forever (or until we break out)
				{
					if ( thunk64->u1.AddressOfData == 0 ) break;
					if ( thunk64->u1.Ordinal & IMAGE_ORDINAL_FLAG64 )
					{
						strTemp.Format( "ordinal %d", IMAGE_ORDINAL(thunk64->u1.Ordinal) );
						pTemp->AddFunc( strTemp );
					}
					else				
					{
						PIMAGE_IMPORT_BY_NAME pOrdinalName = ( PIMAGE_IMPORT_BY_NAME ) thunk64->u1.AddressOfData;
						pOrdinalName = (PIMAGE_IMPORT_BY_NAME) m_pPE->GetReadablePointerFromRVA((DWORD)pOrdinalName);
						if ((pOrdinalName) && test_Name((PCHAR) pOrdinalName->Name))
							pTemp->AddFunc( (PCHAR) pOrdinalName->Name );
						else pTemp->AddFunc( (PCHAR) "<invalid name>" );
					}
					thunk64++;            // Advance to next thunk
					thunkIAT64++;         // advance to next thunk
				} /**/
			} else {
				if (! m_pPE->IsValidPtr( (DWORD) thunk ))
					return errMDL_NO_ERROR; // !!!!!!!!!!!!!!!!!!!!!!!!!!!
				while ( 1 ) // Loop forever (or until we break out)
				{
					if ( thunk->u1.AddressOfData == 0 ) break;
					if ( thunk->u1.Ordinal & IMAGE_ORDINAL_FLAG32 )
					{
						strTemp.Format( "ordinal %d", IMAGE_ORDINAL(thunk->u1.Ordinal) );
						pTemp->AddFunc( strTemp );
					}
					else				
					{
						PIMAGE_IMPORT_BY_NAME pOrdinalName = ( PIMAGE_IMPORT_BY_NAME ) thunk->u1.AddressOfData;
						pOrdinalName = (PIMAGE_IMPORT_BY_NAME) m_pPE->GetReadablePointerFromRVA((DWORD)pOrdinalName);
						if ((DWORD) pOrdinalName <= Importsz)
						{	
#ifdef _DEBUG 
	AfxMessageBox("Ptr out of bound", MB_OK|MB_ICONEXCLAMATION);
#endif /**/
							break;
						}
						
						if ((pOrdinalName) && test_Name((PCHAR) pOrdinalName->Name))
							pTemp->AddFunc( (PCHAR) pOrdinalName->Name );
						else pTemp->AddFunc( (PCHAR) "<invalid name>" );
					}
					thunk++;            // Advance to next thunk
					thunkIAT++;         // advance to next thunk
				}
			}
		} else pNew->m_pNext = new MODULE_FILE_INFO( "unknown or error", 0, FALSE);		
		if ( !pNew ) return errMDL_GENERAL_FAILURE;
		if (!findyet) 
		{
			pNew = pNew->m_pNext;
			m_cModules++;
		}
		pImportDir++;	// Advance to next imported module
		findyet = FALSE;
	} 
	return errMDL_NO_ERROR;
}

// 16-bit New Executable: the modules come from the module reference table and
// the imported functions from the relocation records of the segments.
// NE modules have no delay-load imports.
errModuleDependencyList MODULE_DEPENDENCY_LIST::AddNEModules()
{
	DeletePList( m_pList );
	DeletePList( m_pListDelayed );
	m_pList = new MODULE_FILE_INFO( (const PSTR) m_pPE->GetName(), 0, FALSE);
	m_pListDelayed = new MODULE_FILE_INFO( (const PSTR) m_pPE->GetName(), 0, FALSE);
	m_cModules = 1;
	m_cDelayedModules = 1;

	NE_MODULE *pNE = m_pPE->GetNE();
	if ( !pNE || !pNE->IsValid() ) return errMDL_NOT_PE_FILE;

	PMODULE_FILE_INFO pNew = m_pList;
	const std::vector<NE_MODREF> &mods = pNE->ModuleRefs();
	for (size_t i = 0; i < mods.size(); i++)
	{
		char szPath[MAX_PATH];
		BOOL found = NE_FindModuleFile( mods[i].name.c_str(), m_pPE->GetPath(), szPath, MAX_PATH ) ? TRUE : FALSE;
		PMODULE_FILE_INFO pInfo = new MODULE_FILE_INFO( found ? szPath : (PSTR) mods[i].name.c_str(), (long) (i + 1), found );
		pInfo->SetNEImports( mods[i].name.c_str(), mods[i].imports );
		pNew->m_pNext = pInfo;
		pNew = pInfo;
		m_cModules++;
	}
	return errMDL_NO_ERROR;
}

errModuleDependencyList MODULE_DEPENDENCY_LIST::AddDirectDelayedModule()
{
	if (m_pListDelayed) 	DeletePList( m_pListDelayed );
	m_pListDelayed = new MODULE_FILE_INFO( (const PSTR) m_pPE->GetName(), 0, FALSE);
	if ( !m_pListDelayed ) return errMDL_GENERAL_FAILURE;
	PMODULE_FILE_INFO pNew = m_pListDelayed;

	m_cDelayedModules++;
	if ( FALSE == m_pPE->IsValid() )	 // A valid PE file???
		return (errModuleDependencyList)m_pPE->GetErrorType();
	DWORD DDESize = m_pPE->GetDataDirectoryEntrySize( IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT );
	if (0 == DDESize) 
		return errMDL_NO_ERROR;
	ImgDelayDescr *pDImportDesc = m_pPE->GetDelayImportsDesc();
	if ( !pDImportDesc ) 
		return errMDL_NO_ERROR;
	if ( !m_pPE->IsValidPtr( (DWORD) pDImportDesc))
	{
		pNew->m_pNext = new MODULE_FILE_INFO( "Error in DELAYED IMPORT TABLE", 0, FALSE);
		return errMDL_NO_ERROR;
	}
	while( pDImportDesc->rvaDLLName )
	{
		char szPath[MAX_PATH];

		bool bUsingRVA = pDImportDesc->grAttrs & 1;
		PSTR pszDLLName = bUsingRVA
			? (PSTR)m_pPE->GetReadablePointerFromRVA((DWORD)pDImportDesc->rvaDLLName)
			: (PSTR)m_pPE->GetReadablePointerFromVA((PBYTE)0+(DWORD)pDImportDesc->rvaDLLName);
		if (!pszDLLName)
		{
#ifdef _DEBUG 
	AfxMessageBox("Error in DELAYED IMPORT TABLE", MB_OK|MB_ICONEXCLAMATION);
#endif
			pNew->m_pNext = new MODULE_FILE_INFO( "Error in DELAYED IMPORT TABLE", 0, FALSE);
			return errMDL_NO_ERROR;
		}
		if (pszDLLName) 
		{
			BOOL bApiSet;
			BOOL found = FindImportedModule( pszDLLName, szPath, bApiSet );
			pNew->m_pNext = new MODULE_FILE_INFO( found ? szPath : pszDLLName, 0, found );
			if ( bApiSet ) pNew->m_pNext->SetApiSet( pszDLLName );
			CString strTemp="";
// Add functions
			bool bUsingRVA = pDImportDesc->grAttrs & 1;
			PIMAGE_THUNK_DATA32 thunk = bUsingRVA  
				? (PIMAGE_THUNK_DATA32) m_pPE->GetReadablePointerFromRVA((DWORD)pDImportDesc->rvaINT)
				: (PIMAGE_THUNK_DATA32) m_pPE->GetReadablePointerFromVA((PBYTE)0+(DWORD)pDImportDesc->rvaINT);

			if (m_pPE->Is64bits()) {
				PIMAGE_THUNK_DATA64 thunk64 = (PIMAGE_THUNK_DATA64) thunk;
				while ( 1 ) 
				{
					if ( thunk64->u1.AddressOfData == 0 )	break;
					if ( thunk64->u1.Ordinal & IMAGE_ORDINAL_FLAG64 )
					{
						strTemp.Format( "ordinal %d", IMAGE_ORDINAL(thunk64->u1.Ordinal) );
						pNew->m_pNext->AddFunc( strTemp );
					}
					else
					{
						PIMAGE_IMPORT_BY_NAME pOrdinalName = ( PIMAGE_IMPORT_BY_NAME ) thunk64->u1.AddressOfData;
						if ( bUsingRVA ) 
							pOrdinalName = (PIMAGE_IMPORT_BY_NAME) m_pPE->GetReadablePointerFromRVA((DWORD)pOrdinalName);
						else 
							pOrdinalName = (PIMAGE_IMPORT_BY_NAME) m_pPE->GetReadablePointerFromVA((PBYTE)0+(DWORD)pOrdinalName);
						if (pOrdinalName) 
							pNew->m_pNext->AddFunc( (PCHAR) pOrdinalName->Name );
						else pNew->m_pNext->AddFunc( (PCHAR) "<invalid name>" );
					}
					thunk64++;
				}
			} else {
				if (! m_pPE->IsValidPtr( (DWORD) thunk ))
					return errMDL_NO_ERROR; // !!!!!!!!!!!!!!!!!!!!!!!!!!!
				while ( 1 ) 
				{
					if ( thunk->u1.AddressOfData == 0 )	break;
					if ( thunk->u1.Ordinal & IMAGE_ORDINAL_FLAG32 )
					{
						strTemp.Format( "ordinal %d", IMAGE_ORDINAL(thunk->u1.Ordinal) );
						pNew->m_pNext->AddFunc( strTemp );
					}
					else
					{
						PIMAGE_IMPORT_BY_NAME pOrdinalName = ( PIMAGE_IMPORT_BY_NAME ) thunk->u1.AddressOfData;
						if ( bUsingRVA ) 
							pOrdinalName = (PIMAGE_IMPORT_BY_NAME) m_pPE->GetReadablePointerFromRVA((DWORD)pOrdinalName);
						else 
							pOrdinalName = (PIMAGE_IMPORT_BY_NAME) m_pPE->GetReadablePointerFromVA((PBYTE)0+(DWORD)pOrdinalName);
						if (pOrdinalName) 
							pNew->m_pNext->AddFunc( (PCHAR) pOrdinalName->Name );
						else pNew->m_pNext->AddFunc( (PCHAR) "<invalid name>" );
						
					}
					thunk++;            // Advance to next thunk
				}
			}
		} else pNew->m_pNext = new MODULE_FILE_INFO( "unknown or error", 0, FALSE);		
		pNew = pNew->m_pNext;
		if ( !pNew ) return errMDL_GENERAL_FAILURE;
		m_cDelayedModules++;
		pDImportDesc++;
	}
	return errMDL_NO_ERROR;
}


/*
errModuleDependencyList MODULE_DEPENDENCY_LIST::AddModule( PSTR pszFileName )
{
	 PE_EXE peFile( pszFileName );		 // Get easy access to the executable
	 
	 if ( FALSE == peFile.IsValid() )	 // A valid PE file???
		  return (errModuleDependencyList)peFile.GetErrorType();

	 PMODULE_FILE_INFO pNew = new MODULE_FILE_INFO( pszFileName );
	 if ( !pNew )
		  return errMDL_GENERAL_FAILURE;

	 pNew->m_pNext = m_pList;
	 m_pList = pNew;
	 m_cModules++;
	 //
	 // Now see if this module imports any other modules.  If so, we need
	 // to recurse and add them as well.
	 if (0 == peFile.GetDataDirectoryEntrySize( m_type ))
		  return errMDL_NO_ERROR;

	if (m_type == IMAGE_DIRECTORY_ENTRY_IMPORT)
	{	// Make a pointer to the imports table
		PIMAGE_IMPORT_DESCRIPTOR pImportDir;
		pImportDir = (PIMAGE_IMPORT_DESCRIPTOR) peFile.GetDataDirectoryEntryPointer(m_type);
		if ( !pImportDir ) return errMDL_NO_ERROR;

		// While there are still non-null IMAGE_IMPORT_DESCRIPTORs...
		while ( pImportDir->Name )
		{
			// Get a pointer to the imported module's base name
			PSTR pszBaseName;
			pszBaseName = (PSTR)peFile.GetReadablePointerFromRVA(pImportDir->Name);

			if ( !pszBaseName )	break;

			// Check to see if it's already in our list.  Don't add again if so.
			if ( 0 == LookupModule( pszBaseName, FALSE ) )
			{
				// Search path supposedly has the same searching algorithm as
				// the the Win32 loader...
				char szPath[MAX_PATH];
				PSTR pszDontCare;
				if ( SearchPath(0, pszBaseName, 0, MAX_PATH, szPath, &pszDontCare))
					AddModule( szPath );
				else
					pNew->AddNotFoundModule( pszBaseName );
			}
			pImportDir++;	// Advance to next imported module
		}
	}
	else 
	{
		ImgDelayDescr *pe_delay = (ImgDelayDescr *)peFile.GetDataDirectoryEntryPointer(m_type);
		PSTR pszBaseName;
		while (pszBaseName = (PSTR) ((pe_delay->grAttrs & 1)?peFile.GetReadablePointerFromRVA((DWORD) pe_delay->szName):(PSTR) pe_delay->szName))
		{
			if ( ! pszBaseName) break;

			// Check to see if it's already in our list.  Don't add again if so.
			if ( 0 == LookupModule( pszBaseName, FALSE ) )
			{
				// Search path supposedly has the same searching algorithm as
				// the the Win32 loader...
				char szPath[MAX_PATH];
				PSTR pszDontCare;
				if ( SearchPath(0, pszBaseName, 0, MAX_PATH, szPath, &pszDontCare))
					AddModule( szPath );
				else
					pNew->AddNotFoundModule( pszBaseName);
			}
			pe_delay++;
		}
	}	
	 return errMDL_NO_ERROR;
}
*/