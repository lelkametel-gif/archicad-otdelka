// Файл параметров зон
#include "ZoneParamsFile.hpp"

#include <cstdio>
#include <cwchar>
#include <sstream>

namespace zp {

static std::wstring Esc (const std::wstring& s)
{
	std::wstring r;
	for (wchar_t c : s) {
		if (c == L'\\') r += L"\\\\";
		else if (c == L'\t') r += L"\\t";
		else if (c == L'\n') r += L"\\n";
		else if (c == L'\r') r += L"\\r";
		else r += c;
	}
	return r;
}

static std::wstring Unesc (const std::wstring& s)
{
	std::wstring r;
	for (size_t i = 0; i < s.size (); ++i) {
		if (s[i] == L'\\' && i + 1 < s.size ()) {
			const wchar_t n = s[++i];
			r += n == L't' ? L'\t' : n == L'n' ? L'\n' : n == L'r' ? L'\r' : n;
		} else
			r += s[i];
	}
	return r;
}

static std::wstring Num (double v)
{
	wchar_t b[64];
	std::swprintf (b, 64, L"%.17g", v);		// round-trip: иначе параметр при каждом восстановлении «меняется»
	std::wstring s (b);
	for (wchar_t& c : s) if (c == L',') c = L'.';	// разделитель не должен зависеть от локали
	return s;
}

static double ToD (const std::wstring& s)
{
	std::wstring t = s;
	for (wchar_t& c : t) if (c == L',') c = L'.';
	try { size_t n = 0; const double v = std::stod (t, &n); return n > 0 ? v : 0; } catch (...) { return 0; }
}

static std::vector<std::wstring> Split (const std::wstring& s, wchar_t sep)
{
	std::vector<std::wstring> r;
	std::wstring cur;
	for (wchar_t c : s) {
		if (c == sep) { r.push_back (cur); cur.clear (); }
		else cur += c;
	}
	r.push_back (cur);
	return r;
}

std::wstring Write (const std::vector<ZoneRec>& zones, const std::wstring& header)
{
	std::wstring out = L"# Параметры зон — надстройка «Ведомость отделки». " + Esc (header) + L"\n"
					   L"# Z: GUID, индекс этажа, номер, имя; C — категория (код, имя); затем параметры: S — строка, N — число, A — массив чисел (размеры, значения через ;)\n";
	for (const auto& z : zones) {
		out += L"Z\t" + z.guid + L"\t" + std::to_wstring (z.story) + L"\t" + Esc (z.number) + L"\t" + Esc (z.name) + L"\n";
		if (!z.catCode.empty () || !z.catName.empty ())
			out += L"C\t" + Esc (z.catCode) + L"\t" + Esc (z.catName) + L"\n";
		for (const auto& p : z.pars) {
			if (p.kind == 's') out += L"S\t" + Esc (p.name) + L"\t" + Esc (p.str) + L"\n";
			else if (p.kind == 'n') out += L"N\t" + Esc (p.name) + L"\t" + Num (p.num) + L"\n";
			else {
				std::wstring v;
				for (size_t i = 0; i < p.arr.size (); ++i) v += (i ? L";" : L"") + Num (p.arr[i]);
				out += L"A\t" + Esc (p.name) + L"\t" + std::to_wstring (p.dim1) + L"\t" + std::to_wstring (p.dim2) + L"\t" + v + L"\n";
			}
		}
	}
	return out;
}

std::vector<ZoneRec> Read (const std::wstring& text, std::vector<std::wstring>* warnings)
{
	std::vector<ZoneRec> res;
	std::wistringstream in (text);
	std::wstring line;
	int lineNo = 0;
	bool inZone = false;		// параметры привязываются только к разобранной Z-строке, не к предыдущей зоне
	while (std::getline (in, line)) {
		++lineNo;
		if (!line.empty () && line.back () == L'\r') line.pop_back ();
		if (!line.empty () && line[0] == 0xFEFF) line.erase (0, 1);
		if (line.empty () || line[0] == L'#') continue;
		const auto f = Split (line, L'\t');
		if (f[0] == L"Z") {
			inZone = false;
			if (f.size () >= 5) {
				ZoneRec z;
				z.guid = f[1];
				z.story = (int) ToD (f[2]);
				z.number = Unesc (f[3]);
				z.name = Unesc (f[4]);
				res.push_back (z);
				inZone = true;
			} else if (warnings)
				warnings->push_back (L"Файл параметров зон, строка " + std::to_wstring (lineNo) +
									 L": у зоны меньше 5 полей — зона и её параметры пропущены.");
		} else if (inZone && f[0] == L"C" && f.size () >= 3) {
			res.back ().catCode = Unesc (f[1]);
			res.back ().catName = Unesc (f[2]);
		} else if (inZone && f[0] == L"S" && f.size () >= 3) {
			Par p; p.kind = 's'; p.name = Unesc (f[1]); p.str = Unesc (f[2]);
			res.back ().pars.push_back (p);
		} else if (inZone && f[0] == L"N" && f.size () >= 3) {
			Par p; p.kind = 'n'; p.name = Unesc (f[1]); p.num = ToD (f[2]);
			res.back ().pars.push_back (p);
		} else if (inZone && f[0] == L"A" && f.size () >= 5) {
			Par p; p.kind = 'a'; p.name = Unesc (f[1]); p.dim1 = (int) ToD (f[2]); p.dim2 = (int) ToD (f[3]);
			if (!f[4].empty ()) for (const auto& v : Split (f[4], L';')) p.arr.push_back (ToD (v));
			res.back ().pars.push_back (p);
		} else if (warnings)
			warnings->push_back (L"Файл параметров зон, строка " + std::to_wstring (lineNo) + L" не понята — пропущена.");
	}
	return res;
}

bool Skip (const std::wstring& n)
{
	std::wstring l;
	for (wchar_t c : n) l += (c >= L'A' && c <= L'Z') ? (wchar_t) (c - L'A' + L'a') : c;
	return l == L"a" || l == L"b" || l == L"asaddon_calcarea" || l == L"asaddon_floorarea" || l == L"asaddon_fillarea" ||
		   l.compare (0, 5, L"room_") == 0 || l.compare (0, 5, L"glob_") == 0;
}

int FindRec (const std::vector<ZoneRec>& recs, const std::wstring& guid, int story, const std::wstring& number,
			 const std::wstring& name, bool* byGuid)
{
	if (byGuid) *byGuid = false;
	for (size_t i = 0; i < recs.size (); ++i)
		if (recs[i].guid == guid) { if (byGuid) *byGuid = true; return (int) i; }
	int found = -1;
	for (size_t i = 0; i < recs.size (); ++i) {
		const auto& r = recs[i];
		if (r.story == story && r.number == number && r.name == name && !number.empty ()) {
			if (found >= 0) return -1;		// несколько одинаковых — не угадываем
			found = (int) i;
		}
	}
	return found;
}

static std::wstring Low (const std::wstring& s)
{
	std::wstring r;
	size_t b = 0, e = s.size ();
	while (b < e && (s[b] == L' ' || s[b] == L'\t')) ++b;
	while (e > b && (s[e - 1] == L' ' || s[e - 1] == L'\t')) --e;
	for (size_t i = b; i < e; ++i) {
		wchar_t c = s[i];
		if (c >= L'A' && c <= L'Z') c = (wchar_t) (c - L'A' + L'a');
		else if (c >= 0x410 && c <= 0x42F) c = (wchar_t) (c + 0x20);
		else if (c == 0x401) c = 0x451;
		r += c;
	}
	return r;
}

int FindCat (const std::vector<Cat>& cats, const std::wstring& code, const std::wstring& name)
{
	auto unique = [&cats] (auto same) {
		int found = -1;
		for (size_t i = 0; i < cats.size (); ++i)
			if (same (cats[i])) {
				if (found >= 0) return -2;
				found = (int) i;
			}
		return found;
	};
	if (!Low (name).empty ()) {
		const int i = unique ([&] (const Cat& c) { return Low (c.name) == Low (name); });
		if (i >= 0) return i;
	}
	if (!Low (code).empty ()) {
		const int i = unique ([&] (const Cat& c) { return Low (c.code) == Low (code); });
		if (i >= 0) return i;
	}
	return -1;
}

}	// namespace zp
