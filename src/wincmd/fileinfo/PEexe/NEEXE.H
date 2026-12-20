//==========================================
// FILE: NEEXE.H
// Parser for 16-bit New Executable (NE) files
// (Windows 1.x-3.x, OS/2 1.x).
//
// The parser copies everything it needs out of the image, so the buffer
// passed to Parse() does not have to outlive the NE_MODULE object.
// Every read is bounds-checked: a damaged file gives partial results and
// a warning, never a crash.
//
// This file does not depend on MFC or on <windows.h>.
//==========================================
#ifndef __NEEXE_H__
#define __NEEXE_H__

#include <string>
#include <vector>
#include <stddef.h>

// Segment flags
#define NESEG_DATA          0x0001
#define NESEG_ITERATED      0x0008
#define NESEG_MOVEABLE      0x0010
#define NESEG_SHAREABLE     0x0020
#define NESEG_PRELOAD       0x0040
#define NESEG_ERONLY        0x0080  // code: execute only / data: read only
#define NESEG_RELOCINFO     0x0100
#define NESEG_CONFORMING    0x0200
#define NESEG_DISCARDABLE   0x1000
#define NESEG_32BIT         0x2000
#define NESEG_HUGE          0x4000

// Relocation target types (low 2 bits of the flag byte)
#define NERELOC_INTERNALREF 0
#define NERELOC_IMPORTORD   1
#define NERELOC_IMPORTNAME  2
#define NERELOC_OSFIXUP     3
#define NERELOC_ADDITIVE    4

// Entry point in the entry table
struct NE_ENTRY
{
	unsigned ordinal;
	unsigned segment;   // 1..n, 0xFE = constant, 0 = unused (never stored)
	unsigned offset;
	unsigned flags;     // bit 0 = exported, bit 1 = uses shared data segment
	bool     movable;
};

// Exported name (resident or non-resident names table)
struct NE_NAME
{
	std::string name;
	unsigned    ordinal;
	bool        resident;
};

struct NE_SEGMENT
{
	unsigned index;       // 1-based
	unsigned sector;      // as stored (in alignment units)
	unsigned fileOffset;  // sector << align, 0 = no data in the file
	unsigned fileLength;  // bytes in the file (0 in table = 64 KB when sector != 0)
	unsigned flags;
	unsigned minAlloc;    // bytes in memory (0 in table = 64 KB)
	unsigned relocCount;
	unsigned relocOffset; // file offset of the relocation records
	int      resource;    // OS/2: index in Resources() if the segment holds a resource, else -1
};

struct NE_RELOC
{
	unsigned segment;     // segment holding the fixup
	unsigned addrType;    // 0 LOBYTE, 2 SELECTOR, 3 POINTER32, 5 OFFSET, 11 POINTER48, 13 OFFSET32
	unsigned flags;       // NERELOC_*
	unsigned offset;      // offset of the (first) fixup inside the segment
	unsigned target1;     // segment / module index / OS fixup type
	unsigned target2;     // offset / ordinal / name offset
	std::string importName; // imported name (NERELOC_IMPORTNAME only)
	unsigned sites;       // number of locations patched (chained fixups)
};

struct NE_RESOURCE
{
	unsigned    typeId;      // numeric type (without 0x8000) or 0 if named
	std::string typeName;    // name of the type if not numeric
	unsigned    id;          // numeric id (without 0x8000) or 0 if named
	std::string name;        // name of the resource if not numeric
	unsigned    fileOffset;
	unsigned    length;
	unsigned    flags;
	unsigned    segment;     // OS/2: segment holding the resource (0 for Windows files)
};

// One function imported from a module
struct NE_IMPORT
{
	unsigned    ordinal;  // valid if name is empty
	std::string name;     // imported by name if not empty
	unsigned    count;    // number of locations patched with it
};

struct NE_MODREF
{
	std::string            name;
	std::vector<NE_IMPORT> imports;
};

struct NE_VERSIONINFO
{
	bool     valid;
	bool     hasFixed;
	unsigned fileVersionMS, fileVersionLS;
	unsigned productVersionMS, productVersionLS;
	unsigned fileFlagsMask, fileFlags, fileOS, fileType, fileSubtype;
	unsigned fileDateMS, fileDateLS;
	std::vector<std::string> langCodepage;                         // "040904E4", ...
	std::vector< std::pair<std::string, std::string> > strings;     // key/value (first lang block)
	std::vector<unsigned> translations;                            // lang | (cp << 16)
	NE_VERSIONINFO() : valid(false), hasFixed(false), fileVersionMS(0), fileVersionLS(0),
		productVersionMS(0), productVersionLS(0), fileFlagsMask(0), fileFlags(0), fileOS(0),
		fileType(0), fileSubtype(0), fileDateMS(0), fileDateLS(0) {}
};

// The raw 64-byte header
struct NE_HEADER_INFO
{
	unsigned headerOffset;      // file offset of the NE header (e_lfanew)
	unsigned linkerVersion, linkerRevision;
	unsigned entryTableOffset, entryTableLength;
	unsigned crc;
	unsigned flags;
	unsigned autoDataSegment;
	unsigned heapSize, stackSize;
	unsigned ip, cs, sp, ss;
	unsigned segmentCount, moduleRefCount, nonResidentTableSize;
	unsigned segmentTableOffset, resourceTableOffset, residentNamesOffset;
	unsigned moduleRefOffset, importedNamesOffset;
	unsigned nonResidentNamesOffset;  // absolute
	unsigned movableEntryCount;
	unsigned alignShift;              // as stored (0 means 9)
	unsigned resourceSegmentCount;
	unsigned targetOS;
	unsigned otherFlags;
	unsigned gangloadOffset, gangloadLength;  // in alignment units
	unsigned minCodeSwap;
	unsigned expectedWinVersion;      // major << 8 | minor
};

// Exported function (named, or ordinal-only entry point).
// Note: not called EXPORT, which the Windows headers define as an empty macro
struct NE_EXPORT { unsigned ordinal; std::string name; bool resident; bool hasEntry; };

class NE_MODULE
{
public:
	NE_MODULE();

	// Parse an image held in memory (whole file, starting with "MZ")
	bool Parse(const unsigned char *base, size_t size);
	// Read the file and parse it
	bool LoadFile(const char *path);

	bool IsValid() const { return m_valid; }
	const std::string &GetError() const { return m_error; }
	const std::vector<std::string> &GetWarnings() const { return m_warnings; }

	const NE_HEADER_INFO &Header() const { return m_hdr; }
	const std::string &GetModuleName() const { return m_moduleName; }
	const std::string &GetDescription() const { return m_description; }
	bool IsLibrary() const { return (m_hdr.flags & 0x8000) != 0; }
	unsigned GetAlignShift() const { return m_hdr.alignShift ? m_hdr.alignShift : 9; }
	unsigned GetFileSize() const { return m_fileSize; }

	const std::vector<NE_SEGMENT>  &Segments() const { return m_segments; }
	const std::vector<NE_RELOC>    &Relocations() const { return m_relocs; }
	const std::vector<NE_RESOURCE> &Resources() const { return m_resources; }
	unsigned GetResourceAlignShift() const { return m_resAlign; }
	// OS/2 1.x files keep their resources in the last segments of the segment table,
	// Windows files in a separate resource area
	bool HasOS2Resources() const { return m_os2Res; }
	const std::vector<NE_NAME>     &ResidentNames() const { return m_resident; }     // without module name
	const std::vector<NE_NAME>     &NonResidentNames() const { return m_nonResident; } // without description
	const std::vector<NE_ENTRY>    &Entries() const { return m_entries; }
	const std::vector<NE_MODREF>   &ModuleRefs() const { return m_modrefs; }
	const NE_VERSIONINFO           &VersionInfo() const { return m_version; }
	unsigned GetOSFixupCount() const { return m_osFixups; }

	// Lookups used to check imports against this module's exports
	const NE_ENTRY *FindEntry(unsigned ordinal) const;
	const NE_NAME  *FindName(unsigned ordinal) const;                 // resident first
	const NE_NAME  *FindName(const char *name) const;                 // case-insensitive
	bool            HasExport(const NE_IMPORT &imp) const;

	// All exported functions (ordinal-sorted): named entries and entries without names
	std::vector<NE_EXPORT> GetExports() const;

	// Text helpers
	static std::string SegmentFlagsString(unsigned flags);
	static std::string ResourceTypeName(unsigned typeId);
	static std::string OS2ResourceTypeName(unsigned typeId);
	std::string ResourceTypeText(const NE_RESOURCE &r) const;
	static const char *TargetOSName(unsigned os);
	static const char *RelocAddrTypeName(unsigned type);
	static const char *OSFixupName(unsigned type);
	// "NAME @12", "NAME" or "ordinal 12".  The name of a function imported by
	// ordinal comes from the target module if it was found, otherwise from the
	// built-in tables of the standard Windows modules (see NEKNOWN.CPP).
	static std::string ImportDisplayName(const NE_IMPORT &imp, const NE_MODULE *target, const char *moduleName = NULL);

private:
	bool ParseHeader();
	void ParseSegments();
	void ParseResources();
	void ParseNames(unsigned offset, unsigned maxLen, bool resident);
	void ParseEntries();
	void ParseModuleRefs();
	void ParseVersionInfo();
	bool ParseVersionBlock(unsigned start, unsigned end, unsigned depth, const std::string &parentKey);

	bool Rd8(unsigned off, unsigned &v) const;
	bool Rd16(unsigned off, unsigned &v) const;
	bool Rd32(unsigned off, unsigned &v) const;
	bool RdPStr(unsigned off, std::string &s) const;  // length-prefixed string
	std::string RdCStr(unsigned off, unsigned maxLen) const;
	void Warn(const std::string &s);

	const unsigned char *m_base;   // only valid during Parse()
	size_t               m_size;
	std::vector<unsigned char> m_owned;

	bool m_valid;
	std::string m_error;
	std::vector<std::string> m_warnings;
	unsigned m_ne;          // offset of NE header
	unsigned m_fileSize;
	unsigned m_resAlign;
	unsigned m_osFixups;
	bool     m_os2Res;

	NE_HEADER_INFO           m_hdr;
	std::string              m_moduleName;
	std::string              m_description;
	std::vector<NE_SEGMENT>  m_segments;
	std::vector<NE_RELOC>    m_relocs;
	std::vector<NE_RESOURCE> m_resources;
	std::vector<NE_NAME>     m_resident;
	std::vector<NE_NAME>     m_nonResident;
	std::vector<NE_ENTRY>    m_entries;
	std::vector<NE_MODREF>   m_modrefs;
	NE_VERSIONINFO           m_version;
};

// Built-in export tables of the standard 16-bit Windows modules (NEKNOWN.CPP)
bool        NE_IsKnownModule(const char *module);
const char *NE_KnownExportName(const char *module, unsigned ordinal);
bool        NE_KnownExportOrdinal(const char *module, const char *name, unsigned &ordinal);

// Where an imported module was found (one per module reference, same order)
struct NE_IMPORT_SOURCE
{
	std::string      path;     // file found on disk, empty if none
	const NE_MODULE *module;   // parsed file, NULL if not found
};

// Text dump of the whole module for the "Image File Header" tab.
// Lines end with "\r\n"; fields are separated with tabs like the PE dump.
// With sources, the names of functions imported by ordinal are read from the
// imported modules found on disk (otherwise only the built-in tables are used).
std::string NE_DumpModule(const NE_MODULE &ne, bool showRelocations, bool showStrings,
	const std::vector<NE_IMPORT_SOURCE> *sources = NULL);

// Locate the file that implements an imported NE module (KERNEL -> KRNL386.EXE,
// USER -> USER.EXE, ...).  Searches the application directory, Windows\SYSTEM,
// the system directory, the Windows directory and the PATH, and only accepts
// files that are NE executables.  Windows only.
bool NE_FindModuleFile(const char *moduleName, const char *appDir, char *outPath, unsigned outSize);

#endif
