//==========================================
// FILE: NEEXE.CPP
// Parser for 16-bit New Executable (NE) files
//==========================================
#include "stdafx.h"

#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <ctype.h>
#include <map>
#include <set>
#include <algorithm>
#include "neexe.h"

static int ne_stricmp(const char *a, const char *b)
{
	for (;; a++, b++)
	{
		int ca = toupper((unsigned char)*a), cb = toupper((unsigned char)*b);
		if (ca != cb) return ca - cb;
		if (!ca) return 0;
	}
}

static std::string ne_fmt(const char *fmt, ...)
{
	char buf[1024];
	va_list args;
	va_start(args, fmt);
#ifdef _MSC_VER
	_vsnprintf_s(buf, sizeof(buf), _TRUNCATE, fmt, args);
#else
	vsnprintf(buf, sizeof(buf), fmt, args);
#endif
	va_end(args);
	buf[sizeof(buf) - 1] = 0;
	return buf;
}

// Replace control characters so that a damaged name does not break the text
static std::string ne_clean(const std::string &s)
{
	std::string r(s);
	for (size_t i = 0; i < r.size(); i++)
		if ((unsigned char)r[i] < 0x20) r[i] = '?';
	return r;
}

/////////////////////////////////////////////////////////////////////////////
NE_MODULE::NE_MODULE()
{
	m_base = NULL;
	m_size = 0;
	m_valid = false;
	m_ne = 0;
	m_fileSize = 0;
	m_resAlign = 0;
	m_osFixups = 0;
	m_os2Res = false;
	memset(&m_hdr, 0, sizeof(m_hdr));
}

bool NE_MODULE::Rd8(unsigned off, unsigned &v) const
{
	if ((size_t)off >= m_size) return false;
	v = m_base[off];
	return true;
}

bool NE_MODULE::Rd16(unsigned off, unsigned &v) const
{
	if ((size_t)off + 2 > m_size || off > 0xFFFFFFF0u) return false;
	v = m_base[off] | (m_base[off + 1] << 8);
	return true;
}

bool NE_MODULE::Rd32(unsigned off, unsigned &v) const
{
	if ((size_t)off + 4 > m_size || off > 0xFFFFFFF0u) return false;
	v = m_base[off] | (m_base[off + 1] << 8) | (m_base[off + 2] << 16) | ((unsigned)m_base[off + 3] << 24);
	return true;
}

bool NE_MODULE::RdPStr(unsigned off, std::string &s) const
{
	unsigned len;
	s.clear();
	if (!Rd8(off, len)) return false;
	if ((size_t)off + 1 + len > m_size) return false;
	s.assign((const char *)m_base + off + 1, len);
	return true;
}

std::string NE_MODULE::RdCStr(unsigned off, unsigned maxLen) const
{
	std::string s;
	while (maxLen-- && (size_t)off < m_size && m_base[off])
		s += (char)m_base[off++];
	return s;
}

void NE_MODULE::Warn(const std::string &s)
{
	if (m_warnings.size() < 50) m_warnings.push_back(s);
}

bool NE_MODULE::LoadFile(const char *path)
{
	m_valid = false;
	FILE *f = NULL;
#ifdef _MSC_VER
	if (fopen_s(&f, path, "rb")) f = NULL;
#else
	f = fopen(path, "rb");
#endif
	if (!f) { m_error = "Cannot open file"; return false; }
	std::vector<unsigned char> data;
	unsigned char buf[65536];
	size_t n;
	while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
	{
		data.insert(data.end(), buf, buf + n);
		if (data.size() > 64u * 1024 * 1024) break;   // NE files are never this large
	}
	fclose(f);
	m_owned.swap(data);
	bool ok = Parse(m_owned.empty() ? NULL : &m_owned[0], m_owned.size());
	std::vector<unsigned char>().swap(m_owned);   // everything needed has been copied
	return ok;
}

bool NE_MODULE::Parse(const unsigned char *base, size_t size)
{
	m_base = base;
	m_size = size;
	m_fileSize = (unsigned)size;
	m_valid = false;
	m_error.clear();
	m_warnings.clear();
	m_segments.clear(); m_relocs.clear(); m_resources.clear();
	m_resident.clear(); m_nonResident.clear(); m_entries.clear();
	m_modrefs.clear(); m_version = NE_VERSIONINFO();
	m_moduleName.clear(); m_description.clear();
	m_osFixups = 0;
	m_os2Res = false;

	if (base && ParseHeader())
	{
		m_valid = true;
		ParseSegments();
		ParseResources();
		ParseNames(m_ne + m_hdr.residentNamesOffset, 0xFFFF, true);
		if (m_hdr.nonResidentNamesOffset && m_hdr.nonResidentTableSize)
			ParseNames(m_hdr.nonResidentNamesOffset, m_hdr.nonResidentTableSize, false);
		ParseEntries();
		ParseModuleRefs();
		ParseVersionInfo();
	}
	m_base = NULL;
	m_size = 0;
	return m_valid;
}

bool NE_MODULE::ParseHeader()
{
	unsigned v;
	if (!Rd16(0, v) || (v != 0x5A4D && v != 0x4D5A)) { m_error = "Not an MZ executable"; return false; }
	if (!Rd32(0x3C, m_ne)) { m_error = "Truncated DOS header"; return false; }
	if (!Rd16(m_ne, v) || v != 0x454E) { m_error = "No NE header"; return false; }
	if ((size_t)m_ne + 0x40 > m_size) { m_error = "Truncated NE header"; return false; }

	NE_HEADER_INFO &h = m_hdr;
	unsigned b = m_ne;
	h.headerOffset = b;
	Rd8(b + 0x02, h.linkerVersion);
	Rd8(b + 0x03, h.linkerRevision);
	Rd16(b + 0x04, h.entryTableOffset);
	Rd16(b + 0x06, h.entryTableLength);
	Rd32(b + 0x08, h.crc);
	Rd16(b + 0x0C, h.flags);
	Rd16(b + 0x0E, h.autoDataSegment);
	Rd16(b + 0x10, h.heapSize);
	Rd16(b + 0x12, h.stackSize);
	Rd16(b + 0x14, h.ip);
	Rd16(b + 0x16, h.cs);
	Rd16(b + 0x18, h.sp);
	Rd16(b + 0x1A, h.ss);
	Rd16(b + 0x1C, h.segmentCount);
	Rd16(b + 0x1E, h.moduleRefCount);
	Rd16(b + 0x20, h.nonResidentTableSize);
	Rd16(b + 0x22, h.segmentTableOffset);
	Rd16(b + 0x24, h.resourceTableOffset);
	Rd16(b + 0x26, h.residentNamesOffset);
	Rd16(b + 0x28, h.moduleRefOffset);
	Rd16(b + 0x2A, h.importedNamesOffset);
	Rd32(b + 0x2C, h.nonResidentNamesOffset);
	Rd16(b + 0x30, h.movableEntryCount);
	Rd16(b + 0x32, h.alignShift);
	Rd16(b + 0x34, h.resourceSegmentCount);
	Rd8(b + 0x36, h.targetOS);
	Rd8(b + 0x37, h.otherFlags);
	Rd16(b + 0x38, h.gangloadOffset);
	Rd16(b + 0x3A, h.gangloadLength);
	Rd16(b + 0x3C, h.minCodeSwap);
	Rd16(b + 0x3E, h.expectedWinVersion);
	// low byte = minor, high byte = major (3.10 is stored as 0Ah 03h)
	if (h.alignShift > 24)
	{
		Warn(ne_fmt("Invalid segment alignment shift %u", h.alignShift));
		h.alignShift = 9;
	}
	return true;
}

void NE_MODULE::ParseSegments()
{
	unsigned shift = GetAlignShift();
	unsigned tab = m_ne + m_hdr.segmentTableOffset;
	for (unsigned i = 0; i < m_hdr.segmentCount; i++)
	{
		NE_SEGMENT s;
		unsigned p = tab + i * 8;
		if (!Rd16(p, s.sector) || !Rd16(p + 2, s.fileLength) || !Rd16(p + 4, s.flags) || !Rd16(p + 6, s.minAlloc))
		{
			Warn(ne_fmt("Segment table truncated at segment %u", i + 1));
			break;
		}
		s.index = i + 1;
		s.fileOffset = s.sector << shift;
		if (s.sector && s.fileLength == 0) s.fileLength = 0x10000;
		if (!s.sector) s.fileLength = 0;
		if (s.minAlloc == 0) s.minAlloc = 0x10000;
		s.relocCount = 0;
		s.relocOffset = 0;
		s.resource = -1;
		if (s.sector && (s.flags & NESEG_RELOCINFO))
		{
			unsigned cnt;
			s.relocOffset = s.fileOffset + s.fileLength + 2;
			if (Rd16(s.fileOffset + s.fileLength, cnt))
			{
				s.relocCount = cnt;
				for (unsigned r = 0; r < cnt; r++)
				{
					unsigned q = s.relocOffset + r * 8;
					NE_RELOC rel;
					rel.segment = s.index;
					if (!Rd8(q, rel.addrType) || !Rd8(q + 1, rel.flags) || !Rd16(q + 2, rel.offset)
						|| !Rd16(q + 4, rel.target1) || !Rd16(q + 6, rel.target2))
					{
						Warn(ne_fmt("Relocations of segment %u truncated", s.index));
						s.relocCount = r;
						break;
					}
					// a non-additive fixup is the head of a chain of locations
					// inside the segment, linked through the segment data and ended by FFFFh
					rel.sites = 1;
					if (!(rel.flags & NERELOC_ADDITIVE) && (rel.addrType & 0x0F) != 0)
					{
						unsigned at = rel.offset, next, guard = 0;
						while (at + 2 <= s.fileLength && Rd16(s.fileOffset + at, next)
							&& next != 0xFFFF && next != at && guard++ < 0x8000)
						{
							rel.sites++;
							at = next;
						}
					}
					m_relocs.push_back(rel);
					if ((rel.flags & 3) == NERELOC_OSFIXUP) m_osFixups++;
				}
			}
			else Warn(ne_fmt("Relocation count of segment %u is outside the file", s.index));
		}
		else if (s.sector && (size_t)s.fileOffset + s.fileLength > m_size)
			Warn(ne_fmt("Data of segment %u extends past the end of file", s.index));
		m_segments.push_back(s);
	}
}

void NE_MODULE::ParseResources()
{
	m_resAlign = 0;
	if (m_hdr.resourceTableOffset == m_hdr.residentNamesOffset) return;   // no resource table
	unsigned tab = m_ne + m_hdr.resourceTableOffset;

	// OS/2: the table is a list of (type, id) pairs, one per resource segment;
	// the resources are the last "resourceSegmentCount" segments
	if (m_hdr.resourceSegmentCount && m_hdr.targetOS != 2 && m_hdr.targetOS != 4)
	{
		unsigned cnt = m_hdr.resourceSegmentCount;
		if (cnt > m_segments.size())
		{
			Warn("More resource segments than segments");
			cnt = (unsigned) m_segments.size();
		}
		m_os2Res = true;
		size_t first = m_segments.size() - cnt;
		for (unsigned i = 0; i < cnt; i++)
		{
			unsigned type, id;
			if (!Rd16(tab + i * 4, type) || !Rd16(tab + i * 4 + 2, id)) { Warn("Resource table truncated"); return; }
			NE_SEGMENT &g = m_segments[first + i];
			NE_RESOURCE r;
			r.typeId = type;
			r.id = id;
			r.fileOffset = g.fileOffset;
			r.length = g.fileLength;
			r.flags = g.flags;
			r.segment = g.index;
			g.resource = (int) m_resources.size();
			m_resources.push_back(r);
		}
		return;
	}

	if (!Rd16(tab, m_resAlign)) return;
	if (m_resAlign > 24) { Warn("Invalid resource alignment shift"); return; }
	unsigned p = tab + 2;
	unsigned guard = 0;
	for (;;)
	{
		unsigned typeId, count;
		if (!Rd16(p, typeId)) { Warn("Resource table truncated"); return; }
		if (typeId == 0) break;
		if (!Rd16(p + 2, count)) { Warn("Resource table truncated"); return; }
		p += 8;
		std::string typeName;
		unsigned tid = 0;
		if (typeId & 0x8000) tid = typeId & 0x7FFF;
		else RdPStr(tab + typeId, typeName);
		for (unsigned i = 0; i < count; i++, p += 12)
		{
			unsigned off, len, flags, id;
			if (!Rd16(p, off) || !Rd16(p + 2, len) || !Rd16(p + 4, flags) || !Rd16(p + 6, id))
			{
				Warn("Resource table truncated");
				return;
			}
			NE_RESOURCE r;
			r.typeId = tid;
			r.typeName = typeName;
			r.id = 0;
			if (id & 0x8000) r.id = id & 0x7FFF;
			else RdPStr(tab + id, r.name);
			r.fileOffset = off << m_resAlign;
			r.length = len << m_resAlign;
			r.flags = flags;
			r.segment = 0;
			m_resources.push_back(r);
			if (++guard > 65535) return;
		}
		if (++guard > 65535) return;
	}
}

void NE_MODULE::ParseNames(unsigned offset, unsigned maxLen, bool resident)
{
	unsigned end = offset + maxLen;
	unsigned p = offset;
	bool first = true;
	while (p < end)
	{
		unsigned len, ord;
		if (!Rd8(p, len)) { Warn(resident ? "Resident names table truncated" : "Non-resident names table truncated"); return; }
		if (len == 0) break;
		std::string name;
		if (!RdPStr(p, name) || !Rd16(p + 1 + len, ord))
		{
			Warn(resident ? "Resident names table truncated" : "Non-resident names table truncated");
			return;
		}
		p += 3 + len;
		if (first)
		{
			// first entry: module name (resident) or description (non-resident)
			if (resident) m_moduleName = name; else m_description = name;
			first = false;
			continue;
		}
		NE_NAME n;
		n.name = name;
		n.ordinal = ord;
		n.resident = resident;
		(resident ? m_resident : m_nonResident).push_back(n);
	}
}

void NE_MODULE::ParseEntries()
{
	unsigned p = m_ne + m_hdr.entryTableOffset;
	unsigned end = p + m_hdr.entryTableLength;
	unsigned ordinal = 1;
	while (p < end)
	{
		unsigned count, type;
		if (!Rd8(p, count)) { Warn("Entry table truncated"); return; }
		if (count == 0) break;
		if (!Rd8(p + 1, type)) { Warn("Entry table truncated"); return; }
		p += 2;
		if (type == 0) { ordinal += count; continue; }        // unused entries
		for (unsigned i = 0; i < count; i++, ordinal++)
		{
			NE_ENTRY e;
			e.ordinal = ordinal;
			if (type == 0xFF)
			{   // movable: flags, INT 3Fh, segment, offset
				unsigned seg, off, fl;
				if (!Rd8(p, fl) || !Rd8(p + 3, seg) || !Rd16(p + 4, off)) { Warn("Entry table truncated"); return; }
				e.flags = fl; e.segment = seg; e.offset = off; e.movable = true;
				p += 6;
			}
			else
			{   // fixed (or constant if 0xFE): flags, offset
				unsigned off, fl;
				if (!Rd8(p, fl) || !Rd16(p + 1, off)) { Warn("Entry table truncated"); return; }
				e.flags = fl; e.segment = type; e.offset = off; e.movable = false;
				p += 3;
			}
			m_entries.push_back(e);
		}
	}
}

void NE_MODULE::ParseModuleRefs()
{
	unsigned mod = m_ne + m_hdr.moduleRefOffset;
	unsigned imp = m_ne + m_hdr.importedNamesOffset;
	for (unsigned i = 0; i < m_hdr.moduleRefCount; i++)
	{
		NE_MODREF m;
		unsigned off;
		if (!Rd16(mod + i * 2, off) || !RdPStr(imp + off, m.name))
		{
			Warn(ne_fmt("Module reference %u is invalid", i + 1));
			m.name = ne_fmt("<module %u>", i + 1);
		}
		m_modrefs.push_back(m);
	}

	// Collect the imported functions from the relocation records
	std::vector< std::map<unsigned, size_t> > byOrd(m_modrefs.size());
	std::vector< std::map<std::string, size_t> > byName(m_modrefs.size());
	for (size_t r = 0; r < m_relocs.size(); r++)
	{
		NE_RELOC &rel = m_relocs[r];
		unsigned kind = rel.flags & 3;
		if (kind != NERELOC_IMPORTORD && kind != NERELOC_IMPORTNAME) continue;
		if (rel.target1 == 0 || rel.target1 > m_modrefs.size())
		{
			Warn(ne_fmt("Relocation in segment %u refers to invalid module %u", rel.segment, rel.target1));
			continue;
		}
		size_t m = rel.target1 - 1;
		NE_MODREF &mr = m_modrefs[m];
		if (kind == NERELOC_IMPORTORD)
		{
			std::map<unsigned, size_t>::iterator it = byOrd[m].find(rel.target2);
			if (it != byOrd[m].end()) { mr.imports[it->second].count += rel.sites; continue; }
			NE_IMPORT im;
			im.ordinal = rel.target2;
			im.count = rel.sites;
			byOrd[m][rel.target2] = mr.imports.size();
			mr.imports.push_back(im);
		}
		else
		{
			std::string name;
			if (!RdPStr(imp + rel.target2, name) || name.empty())
				name = ne_fmt("<invalid name offset %04Xh>", rel.target2);
			rel.importName = name;
			std::map<std::string, size_t>::iterator it = byName[m].find(name);
			if (it != byName[m].end()) { mr.imports[it->second].count += rel.sites; continue; }
			NE_IMPORT im;
			im.ordinal = 0;
			im.name = name;
			im.count = rel.sites;
			byName[m][name] = mr.imports.size();
			mr.imports.push_back(im);
		}
	}
}

// 16-bit version resource:
//   WORD cbBlock; WORD cbValue; char szKey[] (DWORD aligned); value (DWORD aligned); children
bool NE_MODULE::ParseVersionBlock(unsigned start, unsigned end, unsigned depth, const std::string &parentKey)
{
	if (depth > 4) return false;
	unsigned cbBlock, cbValue;
	if (!Rd16(start, cbBlock) || !Rd16(start + 2, cbValue)) return false;
	if (cbBlock < 4 || start + cbBlock > end) return false;
	unsigned blockEnd = start + cbBlock;
	std::string key = RdCStr(start + 4, blockEnd - start - 4);
	unsigned p = (start + 4 + (unsigned)key.size() + 1 + 3) & ~3u;
	unsigned valueStart = p;
	if (cbValue > blockEnd - (p < blockEnd ? p : blockEnd)) cbValue = (p < blockEnd) ? blockEnd - p : 0;

	if (depth == 0)
	{
		if (key != "VS_VERSION_INFO") return false;
		unsigned sig;
		if (cbValue >= 52 && Rd32(p, sig) && sig == 0xFEEF04BD)
		{
			m_version.hasFixed = true;
			Rd32(p + 8, m_version.fileVersionMS);
			Rd32(p + 12, m_version.fileVersionLS);
			Rd32(p + 16, m_version.productVersionMS);
			Rd32(p + 20, m_version.productVersionLS);
			Rd32(p + 24, m_version.fileFlagsMask);
			Rd32(p + 28, m_version.fileFlags);
			Rd32(p + 32, m_version.fileOS);
			Rd32(p + 36, m_version.fileType);
			Rd32(p + 40, m_version.fileSubtype);
			Rd32(p + 44, m_version.fileDateMS);
			Rd32(p + 48, m_version.fileDateLS);
		}
		m_version.valid = true;
	}
	else if (depth == 3 && parentKey == "StringFileInfo")
	{   // string value (only the first language block is kept)
		if (m_version.langCodepage.size() <= 1)
			m_version.strings.push_back(std::make_pair(key, RdCStr(valueStart, cbValue)));
		return true;
	}
	else if (depth == 2 && parentKey == "VarFileInfo" && key == "Translation")
	{
		for (unsigned i = 0; i + 4 <= cbValue; i += 4)
		{
			unsigned lang, cp;
			if (Rd16(valueStart + i, lang) && Rd16(valueStart + i + 2, cp))
				m_version.translations.push_back(lang | (cp << 16));
		}
		return true;
	}
	else if (depth == 2 && parentKey == "StringFileInfo")
		m_version.langCodepage.push_back(key);

	p = (valueStart + cbValue + 3) & ~3u;
	// children of the root and of "StringFileInfo"/"VarFileInfo" get this block's key,
	// deeper blocks keep the name of the section they belong to
	std::string childParent = (depth >= 2) ? parentKey : key;
	unsigned guard = 0;
	while (p + 4 <= blockEnd && guard++ < 1000)
	{
		unsigned cb;
		if (!Rd16(p, cb) || cb < 4) break;
		ParseVersionBlock(p, blockEnd, depth + 1, childParent);
		p = (p + cb + 3) & ~3u;
	}
	return true;
}

void NE_MODULE::ParseVersionInfo()
{
	if (m_os2Res) return;   // OS/2 type 16 is not a version resource
	for (size_t i = 0; i < m_resources.size(); i++)
	{
		const NE_RESOURCE &r = m_resources[i];
		if (r.typeId != 16) continue;   // RT_VERSION
		if (!r.length || (size_t)r.fileOffset + 4 > m_size) continue;
		unsigned end = r.fileOffset + r.length;
		if (end > m_size || end < r.fileOffset) end = (unsigned)m_size;
		ParseVersionBlock(r.fileOffset, end, 0, "");
		break;
	}
}

/////////////////////////////////////////////////////////////////////////////
// Lookups

const NE_ENTRY *NE_MODULE::FindEntry(unsigned ordinal) const
{
	// entries are stored in ordinal order
	size_t lo = 0, hi = m_entries.size();
	while (lo < hi)
	{
		size_t mid = (lo + hi) / 2;
		if (m_entries[mid].ordinal < ordinal) lo = mid + 1;
		else hi = mid;
	}
	if (lo < m_entries.size() && m_entries[lo].ordinal == ordinal) return &m_entries[lo];
	return NULL;
}

const NE_NAME *NE_MODULE::FindName(unsigned ordinal) const
{
	for (size_t i = 0; i < m_resident.size(); i++)
		if (m_resident[i].ordinal == ordinal) return &m_resident[i];
	for (size_t i = 0; i < m_nonResident.size(); i++)
		if (m_nonResident[i].ordinal == ordinal) return &m_nonResident[i];
	return NULL;
}

const NE_NAME *NE_MODULE::FindName(const char *name) const
{
	for (size_t i = 0; i < m_resident.size(); i++)
		if (!ne_stricmp(m_resident[i].name.c_str(), name)) return &m_resident[i];
	for (size_t i = 0; i < m_nonResident.size(); i++)
		if (!ne_stricmp(m_nonResident[i].name.c_str(), name)) return &m_nonResident[i];
	return NULL;
}

bool NE_MODULE::HasExport(const NE_IMPORT &imp) const
{
	if (!imp.name.empty())
	{   // the Windows loader looks names up in the resident and non-resident tables
		const NE_NAME *n = FindName(imp.name.c_str());
		return n && (m_entries.empty() || FindEntry(n->ordinal));
	}
	return FindEntry(imp.ordinal) != NULL;
}

std::vector<NE_EXPORT> NE_MODULE::GetExports() const
{
	std::vector<NE_EXPORT> out;
	std::set<unsigned> named;
	for (int t = 0; t < 2; t++)
	{
		const std::vector<NE_NAME> &v = t ? m_nonResident : m_resident;
		for (size_t i = 0; i < v.size(); i++)
		{
			NE_EXPORT e;
			e.ordinal = v[i].ordinal;
			e.name = v[i].name;
			e.resident = v[i].resident;
			e.hasEntry = FindEntry(e.ordinal) != NULL;
			out.push_back(e);
			named.insert(e.ordinal);
		}
	}
	for (size_t i = 0; i < m_entries.size(); i++)
	{
		if (named.count(m_entries[i].ordinal)) continue;
		NE_EXPORT e;
		e.ordinal = m_entries[i].ordinal;
		e.resident = false;
		e.hasEntry = true;
		out.push_back(e);
	}
	struct ByOrd { bool operator()(const NE_EXPORT &a, const NE_EXPORT &b) const { return a.ordinal < b.ordinal; } };
	std::stable_sort(out.begin(), out.end(), ByOrd());
	return out;
}

/////////////////////////////////////////////////////////////////////////////
// Text helpers

std::string NE_MODULE::ImportDisplayName(const NE_IMPORT &imp, const NE_MODULE *target, const char *moduleName)
{
	if (!imp.name.empty())
	{
		unsigned ord;
		if (target)
		{
			const NE_NAME *n = target->FindName(imp.name.c_str());
			if (n) return ne_fmt("%s @%u", ne_clean(imp.name).c_str(), n->ordinal);
		}
		else if (NE_KnownExportOrdinal(moduleName, imp.name.c_str(), ord))
			return ne_fmt("%s @%u", ne_clean(imp.name).c_str(), ord);
		return ne_clean(imp.name);
	}
	const char *name = NULL;
	if (target)
	{
		const NE_NAME *n = target->FindName(imp.ordinal);
		if (n) name = n->name.c_str();
	}
	if (!name) name = NE_KnownExportName(target ? target->GetModuleName().c_str() : moduleName, imp.ordinal);
	if (!name && target) name = NE_KnownExportName(moduleName, imp.ordinal);
	if (name) return ne_fmt("%s @%u", ne_clean(name).c_str(), imp.ordinal);
	return ne_fmt("ordinal %u", imp.ordinal);
}

std::string NE_MODULE::SegmentFlagsString(unsigned f)
{
	std::string s = (f & NESEG_DATA) ? "DATA" : "CODE";
	if (f & NESEG_DATA) s += (f & NESEG_ERONLY) ? " READONLY" : " READWRITE";
	else s += (f & NESEG_ERONLY) ? " EXECUTEONLY" : " EXECUTEREAD";
	s += (f & NESEG_MOVEABLE) ? " MOVEABLE" : " FIXED";
	if (f & NESEG_SHAREABLE) s += " SHARED";
	s += (f & NESEG_PRELOAD) ? " PRELOAD" : " LOADONCALL";
	if (f & NESEG_DISCARDABLE) s += " DISCARDABLE";
	if (f & NESEG_ITERATED) s += " ITERATED";
	if (f & NESEG_RELOCINFO) s += " RELOCINFO";
	if (f & NESEG_CONFORMING) s += " CONFORMING";
	if (f & NESEG_32BIT) s += " USE32";
	if (f & NESEG_HUGE) s += " HUGE";
	unsigned dpl = (f >> 10) & 3;
	if (dpl) s += ne_fmt(" IOPL%u", dpl);
	return s;
}

std::string NE_MODULE::ResourceTypeName(unsigned t)
{
	switch (t)
	{
		case 1: return "CURSOR";
		case 2: return "BITMAP";
		case 3: return "ICON";
		case 4: return "MENU";
		case 5: return "DIALOG";
		case 6: return "STRINGTABLE";
		case 7: return "FONTDIR";
		case 8: return "FONT";
		case 9: return "ACCELERATOR";
		case 10: return "RCDATA";
		case 11: return "MESSAGETABLE";
		case 12: return "GROUP_CURSOR";
		case 14: return "GROUP_ICON";
		case 15: return "NAMETABLE";
		case 16: return "VERSION";
		case 17: return "DLGINCLUDE";
		case 19: return "PLUGPLAY";
		case 20: return "VXD";
		case 22: return "ANICURSOR";
		case 23: return "ANIICON";
		case 24: return "MANIFEST";
		case 240: return "DLGINIT";
		case 241: return "TOOLBAR";
	}
	return ne_fmt("%u", t);
}

std::string NE_MODULE::OS2ResourceTypeName(unsigned t)
{
	static const char *names[] = { NULL, "POINTER", "BITMAP", "MENU", "DIALOG", "STRINGTABLE", "FONTDIR",
		"FONT", "ACCELTABLE", "RCDATA", "MESSAGETABLE", "DLGINCLUDE", "VKEYTBL", "KEYTBL", "CHARTBL",
		"DISPLAYINFO", "FKASHORT", "FKALONG", "HELPTABLE", "HELPSUBTABLE", "FDDIR", "FD" };
	if (t > 0 && t < sizeof(names) / sizeof(names[0])) return names[t];
	return ne_fmt("%u", t);
}

std::string NE_MODULE::ResourceTypeText(const NE_RESOURCE &r) const
{
	if (!r.typeId) return "\"" + ne_clean(r.typeName) + "\"";
	return m_os2Res ? OS2ResourceTypeName(r.typeId) : ResourceTypeName(r.typeId);
}

const char *NE_MODULE::TargetOSName(unsigned os)
{
	switch (os)
	{
		case 0: return "Unknown (any \"new-format\" OS)";
		case 1: return "Microsoft/IBM OS/2";
		case 2: return "Microsoft Windows";
		case 3: return "European MS-DOS 4.x";
		case 4: return "Microsoft Windows 386";
		case 5: return "BOSS (Borland Operating System Services)";
		case 0x81: return "PharLap 286|DOS-Extender, OS/2";
		case 0x82: return "PharLap 286|DOS-Extender, Windows";
	}
	return "Unknown";
}

const char *NE_MODULE::RelocAddrTypeName(unsigned t)
{
	switch (t & 0x0F)
	{
		case 0: return "LOBYTE";
		case 2: return "SELECTOR";
		case 3: return "POINTER32";
		case 5: return "OFFSET";
		case 11: return "POINTER48";
		case 13: return "OFFSET32";
	}
	return "?";
}

const char *NE_MODULE::OSFixupName(unsigned t)
{
	switch (t)
	{
		case 1: return "FIARQQ/FJARQQ";
		case 2: return "FISRQQ/FJSRQQ";
		case 3: return "FICRQQ/FJCRQQ";
		case 4: return "FIERQQ";
		case 5: return "FIDRQQ";
		case 6: return "FIWRQQ";
	}
	return "?";
}

/////////////////////////////////////////////////////////////////////////////
// Dump

#define NL "\r\n"

static std::string VerString(unsigned ms, unsigned ls)
{
	return ne_fmt("%u.%u.%u.%u", ms >> 16, ms & 0xFFFF, ls >> 16, ls & 0xFFFF);
}

std::string NE_DumpModule(const NE_MODULE &ne, bool showRelocations, bool showStrings,
	const std::vector<NE_IMPORT_SOURCE> *sources)
{
	std::string s;
	const NE_HEADER_INFO &h = ne.Header();
	if (!ne.IsValid())
		return "Not a valid New Executable (NE) file : " + ne.GetError() + NL;

	s += "Module Name :\t" + ne_clean(ne.GetModuleName()) + NL;
	s += "Description :\t" + ne_clean(ne.GetDescription()) + NL;
	s += ne_fmt("Module Type :\t%s", ne.IsLibrary() ? "Library (DLL / driver)" : "Application") + NL;
	s += NL;

	// ---- Characteristics
	s += ne_fmt("File Characteristics :\t%04Xh", h.flags) + NL;
	switch (h.flags & 3)
	{
		case 0: s += "\t\tNOAUTODATA" NL; break;
		case 1: s += "\t\tSINGLEDATA (shared automatic data segment)" NL; break;
		case 2: s += "\t\tMULTIPLEDATA (one automatic data segment per instance)" NL; break;
		case 3: s += "\t\tInvalid data segment type" NL; break;
	}
	if (h.flags & 0x0004) s += "\t\tPer-process library initialization (global init)" NL;
	if (h.flags & 0x0008) s += "\t\tProtected mode only" NL;
	if (h.flags & 0x0010) s += "\t\t8086 instructions" NL;
	if (h.flags & 0x0020) s += "\t\t80286 instructions" NL;
	if (h.flags & 0x0040) s += "\t\t80386 instructions" NL;
	if (h.flags & 0x0080) s += "\t\t80x87 (floating-point) instructions" NL;
	switch ((h.flags >> 8) & 7)
	{
		case 1: s += "\t\tFull screen (not aware of Windows/P.M. API)" NL; break;
		case 2: s += "\t\tCompatible with Windows/P.M. API" NL; break;
		case 3: s += "\t\tUses Windows/P.M. API" NL; break;
	}
	if (h.flags & 0x0800) s += "\t\tSelf-loading application (OS/2 family app)" NL;
	if (h.flags & 0x2000) s += "\t\tErrors in image (link-time errors)" NL;
	if (h.flags & 0x4000) s += "\t\tNon-conforming program" NL;
	if (h.flags & 0x8000) s += "\t\tLibrary module (DLL)" NL;
	s += NL;

	// ---- Header
	s += "Header Information :" NL NL;
	s += ne_fmt("\tSignature :\tNE (header at file offset %08Xh)", h.headerOffset) + NL;
	s += ne_fmt("\tTarget Operating system :\t%s (%u)", NE_MODULE::TargetOSName(h.targetOS), h.targetOS) + NL;
	if (h.expectedWinVersion)
		s += ne_fmt("\tExpected Windows Version :\t%u.%02u", h.expectedWinVersion >> 8, h.expectedWinVersion & 0xFF) + NL;
	s += ne_fmt("\tLinker Version :\t%u.%02u", h.linkerVersion, h.linkerRevision) + NL;
	s += ne_fmt("\tChecksum of whole file :\t%08Xh", h.crc) + NL;
	s += ne_fmt("\tAutomatic Data Segment :\t%u", h.autoDataSegment) + NL;
	s += ne_fmt("\tInitial heap allocation :\t%04Xh (%u bytes)", h.heapSize, h.heapSize) + NL;
	s += ne_fmt("\tInitial stack allocation :\t%04Xh (%u bytes)", h.stackSize, h.stackSize) + NL;
	s += ne_fmt("\tEntry point (CS:IP) :\t%04Xh:%04Xh", h.cs, h.ip) + NL;
	s += ne_fmt("\tInitial stack (SS:SP) :\t%04Xh:%04Xh", h.ss, h.sp) + NL;
	s += ne_fmt("\tSegment Table :\toffset %04Xh, %u entries", h.segmentTableOffset, h.segmentCount) + NL;
	s += ne_fmt("\tResource Table :\toffset %04Xh, %u resources", h.resourceTableOffset, (unsigned)ne.Resources().size()) + NL;
	s += ne_fmt("\tResident Names Table :\toffset %04Xh", h.residentNamesOffset) + NL;
	s += ne_fmt("\tModule Reference Table :\toffset %04Xh, %u entries", h.moduleRefOffset, h.moduleRefCount) + NL;
	s += ne_fmt("\tImported Names Table :\toffset %04Xh", h.importedNamesOffset) + NL;
	s += ne_fmt("\tEntry Table :\toffset %04Xh, %u bytes", h.entryTableOffset, h.entryTableLength) + NL;
	s += ne_fmt("\tNon-resident Names Table :\tfile offset %08Xh, %u bytes", h.nonResidentNamesOffset, h.nonResidentTableSize) + NL;
	s += ne_fmt("\tMovable entry points :\t%u", h.movableEntryCount) + NL;
	s += ne_fmt("\tSegment alignment shift :\t%u (%u bytes)", ne.GetAlignShift(), 1u << ne.GetAlignShift()) + NL;
	s += ne_fmt("\tResource segments :\t%u", h.resourceSegmentCount) + NL;
	s += ne_fmt("\tOther flags :\t%02Xh", h.otherFlags) + NL;
	if (h.otherFlags & 0x01) s += "\t\tSupports long file names" NL;
	if (h.otherFlags & 0x02) s += "\t\tWindows 2.x application running in 3.x protected mode" NL;
	if (h.otherFlags & 0x04) s += "\t\tWindows 2.x application supporting proportional fonts" NL;
	if (h.otherFlags & 0x08) s += "\t\tContains a gangload (fast-load) area" NL;
	if (h.gangloadOffset || h.gangloadLength)
		s += ne_fmt("\tGangload area :\tfile offset %08Xh, %u bytes",
			h.gangloadOffset << ne.GetAlignShift(), h.gangloadLength << ne.GetAlignShift()) + NL;
	s += ne_fmt("\tMinimum code swap area :\t%04Xh", h.minCodeSwap) + NL;

	// ---- Version info
	const NE_VERSIONINFO &v = ne.VersionInfo();
	if (v.valid)
	{
		s += NL "Version Information (16-bit VERSIONINFO resource) :" NL NL;
		if (v.hasFixed)
		{
			s += "\tFile Version :\t" + VerString(v.fileVersionMS, v.fileVersionLS) + NL;
			s += "\tProduct Version :\t" + VerString(v.productVersionMS, v.productVersionLS) + NL;
			s += ne_fmt("\tFile Flags :\t%08Xh (mask %08Xh)", v.fileFlags, v.fileFlagsMask) + NL;
			s += ne_fmt("\tFile OS :\t%08Xh", v.fileOS) + NL;
			s += ne_fmt("\tFile Type :\t%08Xh, subtype %08Xh", v.fileType, v.fileSubtype) + NL;
		}
		for (size_t i = 0; i < v.langCodepage.size(); i++)
			s += "\tString block :\t" + ne_clean(v.langCodepage[i]) + NL;
		for (size_t i = 0; i < v.strings.size(); i++)
			s += "\t" + ne_clean(v.strings[i].first) + " :\t" + ne_clean(v.strings[i].second) + NL;
		for (size_t i = 0; i < v.translations.size(); i++)
			s += ne_fmt("\tTranslation :\t%04X, code page %u", v.translations[i] & 0xFFFF, v.translations[i] >> 16) + NL;
	}

	// ---- Segments
	const std::vector<NE_SEGMENT> &segs = ne.Segments();
	s += NL + ne_fmt("SEGMENT TABLE : %u segments", (unsigned)segs.size()) + NL NL;
	s += "\t#  File offset  File size  Mem size  Relocs  Flags" NL;
	for (size_t i = 0; i < segs.size(); i++)
	{
		const NE_SEGMENT &g = segs[i];
		s += ne_fmt("\t%02u  %08Xh    %05Xh     %05Xh    %5u   %04Xh  %s",
			g.index, g.fileOffset, g.fileLength, g.minAlloc, g.relocCount, g.flags,
			NE_MODULE::SegmentFlagsString(g.flags).c_str());
		if (g.index == h.cs && !ne.IsLibrary()) s += "  <entry point>";
		else if (g.index == h.cs && h.cs) s += "  <LibMain>";
		if (g.index == h.autoDataSegment) s += "  <DGROUP>";
		if (g.resource >= 0)
		{
			const NE_RESOURCE &r = ne.Resources()[g.resource];
			s += "  <resource " + ne.ResourceTypeText(r) + ne_fmt(" %u>", r.id);
		}
		s += NL;
	}

	// ---- What is in each segment : NE files keep no segment names, but the entry
	// table and the relocations tell which functions a segment holds and calls
	const std::vector<NE_MODREF> &mods = ne.ModuleRefs();
	std::vector<NE_EXPORT> ex = ne.GetExports();
	s += NL "SEGMENT CONTENTS (exported functions in the segment, functions it imports) :" NL;
	for (size_t i = 0; i < segs.size(); i++)
	{
		const NE_SEGMENT &g = segs[i];
		if (g.resource >= 0)
		{
			const NE_RESOURCE &r = ne.Resources()[g.resource];
			s += NL + ne_fmt("\tSegment %u  (resource ", g.index) + ne.ResourceTypeText(r) + ne_fmt(" %u, %u bytes)", r.id, g.fileLength) + NL;
			continue;
		}
		s += NL + ne_fmt("\tSegment %u  (%s, %u bytes)", g.index, (g.flags & NESEG_DATA) ? "data" : "code", g.minAlloc);
		if (g.index == h.autoDataSegment)
			s += ne_fmt("  automatic data segment (DGROUP) : static data, local heap %u bytes, stack %u bytes", h.heapSize, h.stackSize);
		s += NL;
		if (g.index == h.cs && h.cs)
			s += ne_fmt("\t\t%04Xh  %s", h.ip, ne.IsLibrary() ? "<library initialization (LibEntry)>" : "<program entry point>") + NL;
		// exported functions, by offset
		std::vector< std::pair<unsigned, std::string> > here;
		for (size_t k = 0; k < ex.size(); k++)
		{
			const NE_ENTRY *e = ne.FindEntry(ex[k].ordinal);
			if (!e || e->segment != g.index) continue;
			here.push_back(std::make_pair(e->offset,
				(ex[k].name.empty() ? ne_fmt("<ordinal %u>", ex[k].ordinal) : ne_clean(ex[k].name)) + ne_fmt(" @%u", ex[k].ordinal)));
		}
		std::sort(here.begin(), here.end());
		for (size_t k = 0; k < here.size(); k++)
			s += ne_fmt("\t\t%04Xh  ", here[k].first) + here[k].second + NL;
		// imported functions referenced from this segment, by module
		std::vector< std::set<std::string> > called(mods.size());
		const std::vector<NE_RELOC> &rl = ne.Relocations();
		for (size_t k = 0; k < rl.size(); k++)
		{
			const NE_RELOC &r = rl[k];
			unsigned kind = r.flags & 3;
			if (r.segment != g.index || (kind != NERELOC_IMPORTORD && kind != NERELOC_IMPORTNAME)) continue;
			if (!r.target1 || r.target1 > mods.size()) continue;
			NE_IMPORT im;
			im.ordinal = (kind == NERELOC_IMPORTORD) ? r.target2 : 0;
			if (kind == NERELOC_IMPORTNAME) im.name = r.importName;
			im.count = 0;
			const NE_MODULE *t = (sources && r.target1 <= sources->size()) ? (*sources)[r.target1 - 1].module : NULL;
			called[r.target1 - 1].insert(NE_MODULE::ImportDisplayName(im, t, mods[r.target1 - 1].name.c_str()));
		}
		for (size_t m = 0; m < called.size(); m++)
		{
			if (called[m].empty()) continue;
			std::string line = "\t\tcalls " + ne_clean(mods[m].name) + " :  ";
			size_t n = 0;
			for (std::set<std::string>::const_iterator it = called[m].begin(); it != called[m].end(); ++it, n++)
				line += (n ? ", " : "") + *it;
			s += line + NL;
		}
	}

	// ---- Resources
	const std::vector<NE_RESOURCE> &res = ne.Resources();
	if (!res.empty())
	{
		if (ne.HasOS2Resources())
			s += NL + ne_fmt("RESOURCE TABLE : %u resources (OS/2 : stored as the last segments)", (unsigned)res.size()) + NL NL;
		else
			s += NL + ne_fmt("RESOURCE TABLE : %u resources (alignment shift %u)", (unsigned)res.size(), ne.GetResourceAlignShift()) + NL NL;
		std::string lastType = "\x01";
		for (size_t i = 0; i < res.size(); i++)
		{
			const NE_RESOURCE &r = res[i];
			std::string type = ne.ResourceTypeText(r);
			if (type != lastType)
			{
				s += "\t" + type + NL;
				lastType = type;
			}
			std::string id = r.id ? ne_fmt("%u", r.id) : "\"" + ne_clean(r.name) + "\"";
			std::string fl;
			if (r.flags & 0x0010) fl += " MOVEABLE";
			if (r.flags & 0x0020) fl += " PURE";
			if (r.flags & 0x0040) fl += " PRELOAD";
			if (r.flags & 0x1000) fl += " DISCARDABLE";
			s += ne_fmt("\t\t%-20s offset %08Xh  size %6u  flags %04Xh", id.c_str(), r.fileOffset, r.length, r.flags) + fl;
			if (r.segment) s += ne_fmt("  (segment %u)", r.segment);
			s += NL;
		}
	}

	// ---- Module references / imports
	// "references" = number of places in the code that the loader patches with the
	// address of the function (calls, or far pointers to it)
	s += NL + ne_fmt("IMPORTED MODULES : %u", (unsigned)mods.size()) + NL NL;
	for (size_t i = 0; i < mods.size(); i++)
	{
		const NE_MODULE *t = (sources && i < sources->size()) ? (*sources)[i].module : NULL;
		std::string where;
		if (t) where = ", " + (*sources)[i].path;
		else if (NE_IsKnownModule(mods[i].name.c_str())) where = ", 16-bit Windows system module";
		else where = ", file not found";
		s += ne_fmt("\t%u\t%s  (%u function%s", (unsigned)(i + 1), ne_clean(mods[i].name).c_str(),
			(unsigned)mods[i].imports.size(), mods[i].imports.size() == 1 ? "" : "s") + where + ")" NL;
		for (size_t j = 0; j < mods[i].imports.size(); j++)
		{
			const NE_IMPORT &im = mods[i].imports[j];
			s += "\t\t\t" + NE_MODULE::ImportDisplayName(im, t, mods[i].name.c_str());
			s += ne_fmt("  (%u reference%s)", im.count, im.count > 1 ? "s" : "") + NL;
		}
	}

	// ---- Entry table / exports
	s += NL + ne_fmt("ENTRY TABLE / EXPORTS : %u entry points, %u resident names, %u non-resident names",
		(unsigned)ne.Entries().size(), (unsigned)ne.ResidentNames().size(), (unsigned)ne.NonResidentNames().size()) + NL NL;
	s += "\tOrdinal  Address     Type      Flags  Name" NL;
	for (size_t i = 0; i < ex.size(); i++)
	{
		const NE_ENTRY *e = ne.FindEntry(ex[i].ordinal);
		std::string addr = "    -    ", type = "        ";
		unsigned fl = 0;
		if (e)
		{
			if (e->segment == 0xFE) { addr = ne_fmt("    %04Xh", e->offset); type = "constant"; }
			else { addr = ne_fmt("%02X:%04Xh", e->segment, e->offset); type = e->movable ? "movable " : "fixed   "; }
			fl = e->flags;
		}
		std::string name = ex[i].name.empty() ? "<no name>" : ne_clean(ex[i].name);
		if (!ex[i].name.empty()) name += ex[i].resident ? "" : "  (non-resident)";
		s += ne_fmt("\t%5u    %s  %s  %02Xh    %s%s", ex[i].ordinal, addr.c_str(), type.c_str(), fl,
			name.c_str(), (fl & 1) || !e ? "" : "  (not exported)") + NL;
	}

	// ---- Relocations
	const std::vector<NE_RELOC> &rel = ne.Relocations();
	if (showRelocations && !rel.empty())
	{
		s += NL + ne_fmt("RELOCATIONS : %u records, %u OS fixups", (unsigned)rel.size(), ne.GetOSFixupCount()) + NL;
		unsigned curSeg = 0;
		for (size_t i = 0; i < rel.size(); i++)
		{
			const NE_RELOC &r = rel[i];
			if (r.segment != curSeg)
			{
				curSeg = r.segment;
				s += NL + ne_fmt("\tSegment %u", curSeg) + NL;
			}
			std::string tgt;
			switch (r.flags & 3)
			{
				case NERELOC_INTERNALREF:
					if (r.target1 == 0xFF) tgt = ne_fmt("internal, movable entry ordinal %u", r.target2);
					else tgt = ne_fmt("internal %02X:%04Xh", r.target1, r.target2);
					break;
				case NERELOC_IMPORTORD:
				{
					std::string m = (r.target1 && r.target1 <= mods.size()) ? mods[r.target1 - 1].name : ne_fmt("<module %u>", r.target1);
					tgt = ne_fmt("%s.%u", ne_clean(m).c_str(), r.target2);
					NE_IMPORT im;
					im.ordinal = r.target2;
					im.count = 0;
					const NE_MODULE *t = (sources && r.target1 && r.target1 <= sources->size()) ? (*sources)[r.target1 - 1].module : NULL;
					std::string dn = NE_MODULE::ImportDisplayName(im, t, m.c_str());
					if (dn.compare(0, 8, "ordinal ") != 0) tgt += " (" + dn.substr(0, dn.rfind(" @")) + ")";
					break;
				}
				case NERELOC_IMPORTNAME:
				{
					std::string m = (r.target1 && r.target1 <= mods.size()) ? mods[r.target1 - 1].name : ne_fmt("<module %u>", r.target1);
					tgt = ne_clean(m) + "." + ne_clean(r.importName);
					break;
				}
				case NERELOC_OSFIXUP:
					tgt = ne_fmt("OS fixup %s", NE_MODULE::OSFixupName(r.target1));
					break;
			}
			s += ne_fmt("\t\t%04Xh  %-9s %s  %s", r.offset, NE_MODULE::RelocAddrTypeName(r.addrType),
				(r.flags & NERELOC_ADDITIVE) ? "ADD" : "   ", tgt.c_str());
			if (r.sites > 1) s += ne_fmt("  (chain of %u locations)", r.sites);
			s += NL;
		}
	}

	if (showStrings && !ne.GetWarnings().empty())
	{
		s += NL "WARNINGS :" NL;
		for (size_t i = 0; i < ne.GetWarnings().size(); i++)
			s += "\t" + ne.GetWarnings()[i] + NL;
	}
	return s;
}

/////////////////////////////////////////////////////////////////////////////
// Module search (Windows only)

#ifdef _WIN32
static bool IsNEFile(const char *path)
{
	FILE *f = NULL;
	if (fopen_s(&f, path, "rb") || !f) return false;
	unsigned char hdr[0x40];
	bool ok = false;
	if (fread(hdr, 1, sizeof(hdr), f) == sizeof(hdr) && hdr[0] == 'M' && hdr[1] == 'Z')
	{
		unsigned long off = hdr[0x3C] | (hdr[0x3D] << 8) | (hdr[0x3E] << 16) | ((unsigned long)hdr[0x3F] << 24);
		unsigned char sig[2];
		if (off < 0x10000000 && !fseek(f, (long)off, SEEK_SET) && fread(sig, 1, 2, f) == 2)
			ok = (sig[0] == 'N' && sig[1] == 'E');
	}
	fclose(f);
	return ok;
}

bool NE_FindModuleFile(const char *moduleName, const char *appDir, char *outPath, unsigned outSize)
{
	if (!moduleName || !*moduleName || !outPath || !outSize) return false;
	*outPath = 0;

	// candidate file names
	std::vector<std::string> names;
	std::string mod(moduleName);
	bool hasExt = mod.find('.') != std::string::npos;
	if (!ne_stricmp(moduleName, "KERNEL")) { names.push_back("KRNL386.EXE"); names.push_back("KRNL286.EXE"); names.push_back("KERNEL.EXE"); }
	else if (!ne_stricmp(moduleName, "USER")) names.push_back("USER.EXE");
	else if (!ne_stricmp(moduleName, "GDI")) names.push_back("GDI.EXE");
	if (hasExt) names.push_back(mod);
	else
	{
		names.push_back(mod + ".DLL");
		names.push_back(mod + ".EXE");
		names.push_back(mod + ".DRV");
		names.push_back(mod + ".FON");
		names.push_back(mod + ".MOD");
	}

	// candidate directories (same order as the Windows 3.x loader)
	std::vector<std::string> dirs;
	if (appDir && *appDir) dirs.push_back(appDir);
	char buf[MAX_PATH];
	if (GetCurrentDirectoryA(MAX_PATH, buf)) dirs.push_back(buf);
	if (GetWindowsDirectoryA(buf, MAX_PATH))
	{
		std::string win(buf);
		dirs.push_back(win + "\\SYSTEM");
		if (GetSystemDirectoryA(buf, MAX_PATH)) dirs.push_back(buf);
		dirs.push_back(win);
	}

	for (size_t d = 0; d < dirs.size(); d++)
		for (size_t n = 0; n < names.size(); n++)
		{
			std::string p = dirs[d];
			if (!p.empty() && p[p.size() - 1] != '\\') p += '\\';
			p += names[n];
			if (GetFileAttributesA(p.c_str()) != INVALID_FILE_ATTRIBUTES && IsNEFile(p.c_str()))
			{
				lstrcpynA(outPath, p.c_str(), outSize);
				return true;
			}
		}
	// finally the PATH
	for (size_t n = 0; n < names.size(); n++)
	{
		char *pDontCare;
		if (SearchPathA(NULL, names[n].c_str(), NULL, MAX_PATH, buf, &pDontCare) && IsNEFile(buf))
		{
			lstrcpynA(outPath, buf, outSize);
			return true;
		}
	}
	return false;
}
#endif
