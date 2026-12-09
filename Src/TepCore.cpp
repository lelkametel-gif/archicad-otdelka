// Паспорта квартир и ТЭП жилого дома по зонам HimeraZone
#include "TepCore.hpp"
#include "FinishCore.hpp"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <initializer_list>
#include <set>
#include <sstream>
#include <utility>

namespace tep {

using otd::Trim;
using otd::SameText;
using otd::FormatNum;

// ----------------------------------------------------------------------------- коды категорий
static std::vector<std::wstring> SplitList (const std::wstring& s, wchar_t sep)
{
	std::vector<std::wstring> res;
	std::wstring cur;
	for (wchar_t ch : s) {
		if (ch == sep) { res.push_back (Trim (cur)); cur.clear (); }
		else cur += ch;
	}
	res.push_back (Trim (cur));
	return res;
}

static bool StartsWith (const std::wstring& s, const std::wstring& p)
{
	return !p.empty () && s.size () >= p.size () && s.compare (0, p.size (), p) == 0;
}

bool CodeSet::Has (const std::wstring& code) const
{
	const std::wstring c = Trim (code);
	if (c.empty ()) return false;
	bool in = false;
	for (const auto& p : inc) if (StartsWith (c, p)) { in = true; break; }
	if (!in) return false;
	for (const auto& p : exc) if (StartsWith (c, p)) return false;
	return true;
}

CodeSet ParseCodes (const std::wstring& text)
{
	CodeSet s;
	std::wstring t = text;
	for (wchar_t& ch : t) if (ch == L';' || ch == L' ') ch = L',';
	for (const auto& item : SplitList (t, L',')) {
		if (item.empty ()) continue;
		if (item[0] == L'-' || item[0] == 0x2212) {
			const std::wstring v = Trim (item.substr (1));
			if (!v.empty ()) s.exc.push_back (v);
		} else
			s.inc.push_back (item);
	}
	return s;
}

std::wstring CodesText (const CodeSet& s)
{
	std::wstring r;
	for (const auto& p : s.inc) r += (r.empty () ? L"" : L", ") + p;
	for (const auto& p : s.exc) r += (r.empty () ? L"-" : L", -") + p;
	return r;
}

// ----------------------------------------------------------------------------- файл данных
std::wstring DefaultConfigText ()
{
	return
		L"# ТЭП и паспорта квартир — данные проекта (надстройка «Ведомость отделки»)\n"
		L"# Версия: 6\n"
		L"# Коды категорий зон: «1010, 1011» — точно; «5» — все категории 5xxx; «-5020» — кроме 5020.\n"
		L"# Подземные этажи — этажи с отрицательным индексом (подвал = -1).\n"
		L"\n"
		L"[Площади]\n"
		L"Знаков после запятой = 1\n"
		L"# площадь каждого помещения округляется, затем складывается (как в паспортах на плане)\n"
		L"Разделитель в паспортах = ,\n"
		L"Коэффициент балконов и террас = 0,3\n"
		L"Коэффициент лоджий = 0,5\n"
		L"Площадь на жителя = 30\n"
		L"Обозначение студии = С\n"
		L"Обозначение встроенных помещений = АП\n"
		L"Разделитель в паспортах помещений = ,\n"
		L"\n"
		L"[Категории]\n"
		L"Помещения квартир = 1\n"
		L"Жилые комнаты = 1010, 1011\n"
		L"Кухня-столовая = 1022\n"
		L"Кухня = 1020\n"
		L"Балконы и террасы = 1060, 1061\n"
		L"Лоджии = 1070\n"
		L"Площадь застройки = 8020\n"
		L"Строительный объём = 8010\n"
		L"Площадь жилого здания = 8030\n"
		L"Подвальные помещения = 3\n"
		L"Техпомещения подвала = 3, -3030, -3070\n"
		L"Подвальное помещение и ЛК = 3030, 3070\n"
		L"Встроенные помещения = 5\n"
		L"Индивидуальные кладовые = 4010\n"
		L"Нежилые помещения = 6010\n"
		L"Общедомовые помещения = 2\n"
		L"Не входят в площади = 8, 9\n"
		L"\n"
		L"[Вручную]\n"
		L"# Номер строки ТЭП = секция: значение; секция: значение; всего: значение\n"
		L"# Заменяет посчитанное. Пустая строка «18 =» ничего не меняет. Пример:\n"
		L"#   18 = 1: 22; 2: 22; 3: 13; 4: 22; 5: 28\n"
		L"#   2 = 1: 15; 2: 10; всего: перем.\n"
		L"18 =\n";
}

static bool ReplaceLine (std::wstring& text, const std::wstring& oldLine, const std::wstring& newLines)
{
	const size_t p = text.find (oldLine);
	if (p == std::wstring::npos) return false;
	size_t e = p + oldLine.size ();
	while (e < text.size () && (text[e] == L' ' || text[e] == L'\t')) ++e;
	if (e < text.size () && text[e] != L'\r' && text[e] != L'\n') return false;		// значение изменено вручную — не трогаем
	const bool crlf = e < text.size () && text[e] == L'\r';
	std::wstring nl = newLines;
	if (crlf) {
		std::wstring t;
		for (wchar_t c : nl) { if (c == L'\n') t += L'\r'; t += c; }
		nl = t;
	}
	text.replace (p, e - p, nl);
	return true;
}

// строка уже в новом виде (или заменена). false — её меняли вручную под другое значение:
// тогда версию файла не поднимаем, иначе миграция больше никогда не выполнится
static bool ReplaceOrPresent (std::wstring& text, const wchar_t* oldLine, const wchar_t* newLines)
{
	if (ReplaceLine (text, oldLine, newLines)) return true;
	const std::wstring nl = newLines;
	const size_t e = nl.find (L'\n');
	const std::wstring first = nl.substr (0, e == std::wstring::npos ? nl.size () : e);
	if (first.empty ()) return true;
	return text.find (first) != std::wstring::npos;
}

bool MigrateConfigText (std::wstring& text, std::vector<std::wstring>* warnings)
{
	bool changed = false;
	// one step: поднять версию, только если все строки этого шага на месте (заменены или уже новые)
	auto step = [&] (const wchar_t* from, const wchar_t* to,
					 std::initializer_list<std::pair<const wchar_t*, const wchar_t*>> lines) {
		const std::wstring marker = std::wstring (L"# Версия: ") + from;
		const size_t v = text.find (marker);
		if (v == std::wstring::npos) return;
		bool ok = true;
		for (const auto& l : lines) ok = ReplaceOrPresent (text, l.first, l.second) && ok;
		text.replace (v, marker.size (), std::wstring (L"# Версия: ") + to);
		changed = true;
		if (!ok && warnings != nullptr)
			warnings->push_back (std::wstring (L"Файл данных ТЭП обновлён до версии ") + to +
								 L", но часть строк не заменилась — они изменены вручную. Проверьте [Категории] "
								 L"в окне «Данные ТЭП и паспортов (файл)…»: могли остаться старые коды.");
	};

	// версия 1: подвал — все зоны подземных этажей, техпомещения — 4xxx; версия 2: подвал — 3xxx
	step (L"1", L"2", { { L"Техпомещения подвала = 4", L"Подвальные помещения = 3\nТехпомещения подвала = 3, -3030, -3070\n"
													 L"Подвальное помещение и ЛК = 3030, 3070" } });
	// версия 3: в паспортах квартир — запятая, как в исходных паспортах
	step (L"2", L"3", { { L"Разделитель в паспортах = .", L"Разделитель в паспортах = ," } });
	// версия 4: коды категорий — 2xxx общедомовые (+ бывшие 6xxx), 3xxx подвал (+ бывшие 4xxx),
	// 4010 индивидуальные кладовые (1 этаж), 6010 нежилое помещение (типовой этаж)
	step (L"3", L"4", { { L"Встроенные помещения = 5, -5020", L"Встроенные помещения = 5" },
					   { L"Индивидуальные кладовые = 5020", L"Индивидуальные кладовые = 4" },
					   { L"Нежилые помещения = 3060, 3061", L"Нежилые помещения = 6" },
					   { L"Общедомовые помещения = 2, 6", L"Общедомовые помещения = 2" } });
	// версия 5: п.11 — только категория 4010, п.12–13 — только 6010 (площадь и количество зон)
	step (L"4", L"5", { { L"Индивидуальные кладовые = 4", L"Индивидуальные кладовые = 4010" },
					   { L"Нежилые помещения = 6", L"Нежилые помещения = 6010" } });
	// версия 6: студия в паспорте — «С» (не «1С»)
	step (L"5", L"6", { { L"Обозначение студии = 1С", L"Обозначение студии = С" },
					   { L"Обозначение студии = 1C", L"Обозначение студии = С" } });
	return changed;
}

static double ToNum (const std::wstring& s, double def)
{
	// число из файла: «1 080,8» — пробелы (в т.ч. неразрывные) убираем, запятую меняем на точку,
	// после числа ничего не допускаем: иначе std::stod («1 080.8») вернул бы 1
	wchar_t buf[64];
	size_t n = 0;
	for (wchar_t ch : Trim (s)) {
		if (ch == L',') ch = L'.';
		else if (ch == L' ' || ch == 0xA0 || ch == 0x202F || ch == 0x2009 || ch == L'\'') continue;
		if (n + 1 >= sizeof (buf) / sizeof (buf[0])) return def;
		buf[n++] = ch;
	}
	buf[n] = 0;
	if (n == 0) return def;
	wchar_t* end = nullptr;
	const double v = std::wcstod (buf, &end);
	if (end == nullptr || end == buf || *end != 0) return def;		// мусор после числа — не угадываем
	return v;
}

Config ParseConfig (const std::wstring& text, std::vector<std::wstring>* warnings)
{
	Config c;
	const Config def0 = Config ();
	// значения по умолчанию — из текста по умолчанию (рекурсия один раз)
	static bool inDefault = false;
	if (!inDefault) {
		inDefault = true;
		c = ParseConfig (DefaultConfigText (), nullptr);
		inDefault = false;
	}
	std::wistringstream in (text);
	std::wstring line, section;
	int lineNo = 0;
	auto warn = [&] (const std::wstring& w) { if (warnings) warnings->push_back (L"ТЭП, строка " + std::to_wstring (lineNo) + L": " + w); };
	while (std::getline (in, line)) {
		++lineNo;
		if (!line.empty () && line.back () == L'\r') line.pop_back ();
		if (!line.empty () && line[0] == 0xFEFF) line.erase (0, 1);
		const size_t hash = line.find (L'#');		// комментарий в конце строки не должен попадать в значение
		if (hash != std::wstring::npos) line.erase (hash);
		const std::wstring t = Trim (line);
		if (t.empty ()) continue;
		if (t.front () == L'[' && t.back () == L']') { section = Trim (t.substr (1, t.size () - 2)); continue; }
		const size_t eq = t.find (L'=');
		if (eq == std::wstring::npos) { warn (L"нет «=» — пропущено"); continue; }
		const std::wstring k = Trim (t.substr (0, eq)), v = Trim (t.substr (eq + 1));
		if (SameText (section, L"Площади")) {
			if (SameText (k, L"Знаков после запятой")) c.dec = std::max (0, std::min (3, (int) std::lround (ToNum (v, 1))));
			else if (SameText (k, L"Разделитель в паспортах")) c.passportSep = v.empty () ? std::wstring (L".") : v.substr (0, 1);
			else if (SameText (k, L"Коэффициент балконов и террас")) c.coefBalcony = ToNum (v, def0.coefBalcony);
			else if (SameText (k, L"Коэффициент лоджий")) c.coefLoggia = ToNum (v, def0.coefLoggia);
			else if (SameText (k, L"Площадь на жителя")) c.perResident = std::max (1.0, ToNum (v, def0.perResident));
			else if (SameText (k, L"Обозначение студии")) c.studioLabel = v;
			else if (SameText (k, L"Обозначение встроенных помещений")) c.officeLabel = v;
			else if (SameText (k, L"Разделитель в паспортах помещений")) c.officeSep = v.empty () ? std::wstring (L",") : v.substr (0, 1);
			else warn (L"неизвестный параметр «" + k + L"»");
		} else if (SameText (section, L"Категории")) {
			const CodeSet s = ParseCodes (v);
			struct { const wchar_t* key; CodeSet* dst; } map[] = {
				{ L"Помещения квартир", &c.apartment }, { L"Жилые комнаты", &c.living }, { L"Кухня-столовая", &c.kitchenDining },
				{ L"Кухня", &c.kitchen }, { L"Балконы и террасы", &c.balcony }, { L"Лоджии", &c.loggia },
				{ L"Площадь застройки", &c.building }, { L"Строительный объём", &c.volume }, { L"Строительный объем", &c.volume },
				{ L"Площадь жилого здания", &c.houseArea }, { L"Подвальные помещения", &c.basement },
				{ L"Техпомещения подвала", &c.tech }, { L"Подвальное помещение и ЛК", &c.basementRest }, { L"Встроенные помещения", &c.builtIn },
				{ L"Индивидуальные кладовые", &c.storage }, { L"Нежилые помещения", &c.nonResidential },
				{ L"Общедомовые помещения", &c.common }, { L"Не входят в площади", &c.excluded } };
			bool found = false;
			for (auto& m : map)
				if (SameText (k, m.key)) { *m.dst = s; found = true; break; }
			if (!found) warn (L"неизвестная категория «" + k + L"»");
		} else if (SameText (section, L"Вручную")) {
			if (v.empty ()) continue;
			for (const auto& part : SplitList (v, L';')) {
				if (part.empty ()) continue;
				const size_t col = part.find (L':');
				if (col == std::wstring::npos) { warn (L"«" + part + L"» — нужно «секция: значение»"); continue; }
				std::wstring sec = Trim (part.substr (0, col));
				if (SameText (sec, L"всего")) sec = L"всего";
				c.manual[k][sec] = Trim (part.substr (col + 1));
			}
		} else
			warn (L"строка вне раздела [Площади] / [Категории] / [Вручную]");
	}
	return c;
}

// ----------------------------------------------------------------------------- квартиры
double RoundTo (double v, int dec)
{
	const double k = std::pow (10.0, dec);
	return std::floor (v * k + 0.5 + 1e-9) / k;
}

std::wstring CodeOf (const std::wstring& catCode, const std::wstring& catName)
{
	const std::wstring c = Trim (catCode);
	if (!c.empty ()) return c;
	std::wstring d;
	for (wchar_t ch : Trim (catName)) {
		if (ch >= L'0' && ch <= L'9') d += ch;
		else if (!d.empty ()) break;
		else if (ch != L' ') break;
	}
	return d;
}

std::wstring StoryKey (int story) { return std::to_wstring (story); }

static std::wstring TypeName (int n, bool kd, bool studio)
{
	if (studio) return L"1-комнатных (студий)";
	std::wstring s = n == 1 ? std::wstring (L"1-комнатных") : std::to_wstring (n) + L"-х комнатных";
	if (n <= 0) s = L"без жилых комнат";
	if (kd) s += L" с кухней-столовой";
	return s;
}

std::vector<std::wstring> NotApartmentRooms (const std::vector<Room>& rooms, const Config& c)
{
	std::map<int, std::pair<std::wstring, std::vector<std::wstring>>> bySt;
	for (const Room& r : rooms) {
		const std::wstring code = Trim (r.apartment);
		if (code.empty () || c.apartment.Has (r.catCode) || c.builtIn.Has (r.catCode)) continue;
		std::wstring cat = Trim (r.catName);
		if (!r.catCode.empty ()) cat += (cat.empty () ? L"" : L", ") + r.catCode;
		auto& e = bySt[r.story];
		e.first = r.storyName;
		e.second.push_back (L"кв. " + code + L" — " + (r.number.empty () ? std::wstring () : r.number + L" ") + r.name +
							(cat.empty () ? std::wstring () : L" (" + cat + L")"));
	}
	std::vector<std::wstring> res;
	for (auto& kv : bySt) {
		auto& v = kv.second.second;
		std::sort (v.begin (), v.end ());
		std::wstring s;
		for (size_t i = 0; i < v.size () && i < 30; ++i) s += (i ? L"; " : L"") + v[i];
		if (v.size () > 30) s += L" и ещё " + std::to_wstring (v.size () - 30);
		res.push_back (kv.second.first + L" (" + std::to_wstring (v.size ()) + L"): " + s + L".");
	}
	return res;
}


const std::vector<PsoRule>& PsoRules ()
{
	static const std::vector<PsoRule> r = {
		{ L"ПСО - студии",			L"Студия",			142 },
		{ L"ПСО - 1-комнатные (вариант 2)",	L"1-комнатная",	143, L"2" },
		{ L"ПСО - 1-комнатные",		L"1-комнатная",		144 },
		{ L"ПСО - 2-комнатные",		L"2-комнатная",		141 },
		{ L"ПСО - 3-комнатные",		L"3-комнатная",		116 },
		{ L"ПСО - кладовые",		L"Кладовая",		148, L"", true },
		{ L"ПСО - общедомовые",		L"Общедомовое",		149, L"", true },
		{ L"ПСО - тех.подполье",	L"Тех.подполье",	150, L"", true },
	};
	return r;
}


std::vector<std::wstring> PsoCodes (const Config& c, const std::vector<std::wstring>& codes, const std::wstring& kind)
{
	std::vector<std::wstring> res;
	for (const auto& code0 : codes) {
		const std::wstring code = Trim (code0);
		if (code.empty () || c.excluded.Has (code)) continue;
		std::wstring k;
		if (c.storage.Has (code)) k = L"Кладовая";
		else if (c.common.Has (code)) k = L"Общедомовое";
		else if (c.basement.Has (code)) k = L"Тех.подполье";
		if (k == kind && std::find (res.begin (), res.end (), code) == res.end ()) res.push_back (code);
	}
	std::sort (res.begin (), res.end ());
	return res;
}


std::vector<std::wstring> PsoPrefixes (const Config& c, const std::wstring& kind)
{
	const CodeSet* s = kind == L"Кладовая" ? &c.storage : kind == L"Общедомовое" ? &c.common : kind == L"Тех.подполье" ? &c.basement : nullptr;
	if (s == nullptr || !s->exc.empty () || !c.excluded.exc.empty ()) return {};
	// начало не должно задевать наборы, которые в PsoKinds проверяются раньше (excluded, storage перед common/basement)
	std::vector<const CodeSet*> before = { &c.excluded };
	if (kind != L"Кладовая") before.push_back (&c.storage);
	if (kind == L"Тех.подполье") before.push_back (&c.common);
	for (const auto& p : s->inc)
		for (const CodeSet* b : before)
			for (const auto& q : b->inc)
				if (q.compare (0, p.size (), p) == 0 || p.compare (0, q.size (), q) == 0) return {};
	return s->inc;
}


std::wstring PsoVariant2 (const std::wstring& kind)
{
	return kind == L"1-комнатная" ? kind + L" (вариант 2)" : kind;
}


std::vector<std::wstring> PsoKinds (const std::vector<Room>& rooms, const std::vector<Apartment>& apts, const Config& c)
{
	std::vector<std::wstring> res (rooms.size ());
	for (size_t i = 0; i < rooms.size (); ++i) {
		const Room& r = rooms[i];
		if (c.excluded.Has (r.catCode)) continue;
		if (c.storage.Has (r.catCode)) res[i] = L"Кладовая";
		else if (c.common.Has (r.catCode)) res[i] = L"Общедомовое";
		else if (c.basement.Has (r.catCode)) res[i] = L"Тех.подполье";
	}
	for (const Apartment& a : apts) {
		std::wstring v;
		if (a.label == c.studioLabel) v = L"Студия";
		else {
			int n = 0;
			for (wchar_t ch : a.label) { if (ch >= L'0' && ch <= L'9') n = n * 10 + (ch - L'0'); else if (n > 0) break; }
			if (n > 0) v = std::to_wstring (n) + L"-комнатная";
		}
		for (size_t i : a.rooms)
			if (i < res.size ()) res[i] = v;
	}
	return res;
}


StampLayout LayoutStamp (const otd::Polys& polys, double angle, double basis, double areaHalfW)
{
	StampLayout L;
	if (polys.empty () || basis <= 0) return L;
	const double c = std::cos (angle), s = std::sin (angle);
	otd::Polys fr;			// контур в осях здания
	double x1 = 1e30, y1 = 1e30, x2 = -1e30, y2 = -1e30;
	for (const auto& poly : polys) {
		std::vector<otd::Pt> q;
		for (const auto& p : poly) {
			const double x = p.first * c + p.second * s, y = -p.first * s + p.second * c;
			q.push_back ({ x, y });
			x1 = std::min (x1, x); y1 = std::min (y1, y); x2 = std::max (x2, x); y2 = std::max (y2, y);
		}
		fr.push_back (q);
	}
	if (x2 - x1 < 4 * basis || y2 - y1 < 4 * basis) return L;
	// отрезок внутри зоны на высоте y: ближайший к xc (или самый широкий)
	auto span = [&] (double y, double xc, double& a, double& b) {
		const int n = 200;
		const double step = (x2 - x1) / n;
		double bestA = 0, bestB = -1, bestScore = -1e30;
		for (int i = 0; i <= n; ) {
			const double x = x1 + i * step;
			if (!otd::PointInPolys (fr, x, y)) { ++i; continue; }
			int j = i;
			while (j + 1 <= n && otd::PointInPolys (fr, x1 + (j + 1) * step, y)) ++j;
			const double sa = x1 + i * step, sb = x1 + j * step;
			const double score = (xc >= sa && xc <= sb ? 1e6 : 0) + (sb - sa);
			if (score > bestScore) { bestScore = score; bestA = sa; bestB = sb; }
			i = j + 1;
		}
		a = bestA; b = bestB;
		return bestB > bestA;
	};
	const double yName = y2 - 2.5 * basis;
	double a = 0, b = 0;
	if (!span (yName, (x1 + x2) / 2, a, b)) return L;
	double nx = (a + b) / 2;
	const double yArea = y1 + 1.3 * basis;
	double aa = 0, ab = 0;
	double ax = nx, ay = yArea;
	if (span (yArea, x2, aa, ab))
		ax = std::max (aa + areaHalfW, ab - 0.8 * basis - areaHalfW);
	// назад в оси модели
	L.px = nx * c - yName * s;
	L.py = nx * s + yName * c;
	auto rot = [&] (double dx, double dy, double& ox, double& oy) { ox = dx * c - dy * s; oy = dx * s + dy * c; };
	rot (0, -2.1 * basis, L.triDx, L.triDy);
	rot (ax - nx, ay - yName, L.areaDx, L.areaDy);
	L.ok = true;
	return L;
}


double BuildingAngle (const std::vector<Room>& rooms)
{
	// усреднение 4φ: стороны под 0° и 90° (и 180°, 270°) дают одно направление
	double sx = 0, sy = 0;
	for (const Room& r : rooms)
		for (const auto& poly : r.polys)
			for (size_t i = 0; i < poly.size (); ++i) {
				const auto& a = poly[i];
				const auto& b = poly[(i + 1) % poly.size ()];
				const double dx = b.first - a.first, dy = b.second - a.second, l = std::hypot (dx, dy);
				if (l < 1e-6) continue;
				const double f = 4 * std::atan2 (dy, dx);
				sx += l * std::cos (f); sy += l * std::sin (f);
			}
	if (std::hypot (sx, sy) < 1e-9) return 0;
	return std::atan2 (sy, sx) / 4;
}


void RotateRooms (std::vector<Room>& rooms, double ang)
{
	const double c = std::cos (ang), s = std::sin (ang);
	for (Room& r : rooms) {
		bool any = false;
		r.x1 = r.y1 = 1e30; r.x2 = r.y2 = -1e30;
		for (auto& poly : r.polys)
			for (auto& p : poly) {
				const double x = p.first * c - p.second * s, y = p.first * s + p.second * c;
				p = { x, y };
				r.x1 = std::min (r.x1, x); r.y1 = std::min (r.y1, y);
				r.x2 = std::max (r.x2, x); r.y2 = std::max (r.y2, y);
				any = true;
			}
		if (!any) r.x1 = r.y1 = r.x2 = r.y2 = 0;
	}
}


std::vector<Apartment> BuildApartments (const std::vector<Room>& rooms, const Config& c, std::vector<std::wstring>* warnings)
{
	std::map<std::wstring, Apartment> byKey;
	std::vector<std::wstring> order;
	std::map<std::wstring, std::vector<std::wstring>> noCode;	// этаж -> зоны квартир без номера
	std::map<std::wstring, double> bestLiving;
	for (size_t i = 0; i < rooms.size (); ++i) {
		const Room& r = rooms[i];
		if (c.excluded.Has (r.catCode)) continue;
		const bool aptCat = c.apartment.Has (r.catCode);
		const std::wstring code = Trim (r.apartment);
		if (!aptCat) {
			continue;
		}
		if (code.empty ()) {
			noCode[r.storyName + L", секция " + r.section].push_back ((r.number.empty () ? std::wstring () : r.number + L" ") + r.name);
			continue;
		}
		const std::wstring key = r.section + L"|" + StoryKey (r.story) + L"|" + code;
		auto it = byKey.find (key);
		if (it == byKey.end ()) {
			Apartment a;
			a.section = r.section; a.code = code; a.story = r.story; a.storyName = r.storyName;
			it = byKey.emplace (key, a).first;
			order.push_back (key);
		}
		Apartment& a = it->second;
		a.rooms.push_back (i);
		a.x1 = std::min (a.x1, r.x1); a.y1 = std::min (a.y1, r.y1);
		a.x2 = std::max (a.x2, r.x2); a.y2 = std::max (a.y2, r.y2);
		const double ar = RoundTo (r.area, c.dec);
		// «летняя» — по категории, а не по коэффициенту: при коэффициенте ровно 1,0 балкон не должен
		// попадать в площадь квартир (п. 8) и наоборот
		const bool summer = c.balcony.Has (r.catCode) || c.loggia.Has (r.catCode);
		double k = 1;
		if (c.balcony.Has (r.catCode)) k = c.coefBalcony;
		else if (c.loggia.Has (r.catCode)) k = c.coefLoggia;
		if (summer) {
			a.total += ar;
			a.reduced += RoundTo (r.area * k, c.dec);	// как в штампе зоны: «1,4 (2,9)» — от точной площади, не от 2,9
		} else {
			a.area += ar;
			a.total += ar;
			a.reduced += ar;
		}
		if (c.living.Has (r.catCode)) {
			a.living += ar;
			++a.livingRooms;
			if (ar > bestLiving[key]) {		// самая большая жилая комната — у неё паспорт
				bestLiving[key] = ar;
				a.ax1 = r.x1; a.ay1 = r.y1; a.ax2 = r.x2; a.ay2 = r.y2;
			}
		}
		if (c.kitchenDining.Has (r.catCode)) a.hasKitchenDining = true;
		if (c.kitchen.Has (r.catCode)) a.hasKitchen = true;
	}
	std::vector<Apartment> res;
	for (const auto& key : order) {
		Apartment a = byKey[key];
		if (bestLiving.count (key) == 0) a.AnchorAll ();
		const bool studio = a.livingRooms == 1 && !a.hasKitchenDining && !a.hasKitchen;
		a.label = studio ? c.studioLabel : (a.livingRooms > 0 ? std::to_wstring (a.livingRooms) + L"К" : std::wstring (L"?"));
		a.typeName = TypeName (a.livingRooms, a.hasKitchenDining, studio);
		a.typeOrder = studio ? 0 : (a.livingRooms <= 0 ? 999 : a.livingRooms * 10 + (a.hasKitchenDining ? 2 : 1));
		// суммы — с тем же округлением (убрать хвосты сложения)
		a.living = RoundTo (a.living, c.dec); a.area = RoundTo (a.area, c.dec);
		a.total = RoundTo (a.total, c.dec); a.reduced = RoundTo (a.reduced, c.dec);
		if (a.livingRooms == 0 && warnings)
			warnings->push_back (L"Квартира «" + a.code + L"» (" + a.storyName + L", секция " + a.section + L") — нет жилых комнат (категории " +
								 CodesText (c.living) + L").");
		res.push_back (a);
	}
	std::stable_sort (res.begin (), res.end (), [] (const Apartment& p, const Apartment& q) {
		if (p.section != q.section) return SortSections ({ p.section, q.section }).front () == p.section;
		if (p.story != q.story) return p.story < q.story;
		return p.code < q.code;
	});
	if (warnings) {
		for (const auto& kv : noCode) {
			std::wstring s;
			for (size_t i = 0; i < kv.second.size () && i < 12; ++i) s += (i ? L", " : L"") + kv.second[i];
			if (kv.second.size () > 12) s += L" и ещё " + std::to_wstring (kv.second.size () - 12);
			warnings->push_back (L"Зоны квартир без параметра «Квартира» (не вошли в паспорта и ТЭП), " + kv.first + L": " + s + L".");
		}
	}
	return res;
}

std::vector<Apartment> BuildPremises (const std::vector<Room>& rooms, const Config& c)
{
	std::map<std::wstring, Apartment> byKey;
	std::map<std::wstring, double> best;
	std::vector<std::wstring> order;
	for (size_t ri = 0; ri < rooms.size (); ++ri) {
		const Room& r = rooms[ri];
		const std::wstring code = Trim (r.apartment);
		if (code.empty () || !c.builtIn.Has (r.catCode) || c.apartment.Has (r.catCode)) continue;
		const std::wstring key = r.section + L"|" + StoryKey (r.story) + L"|" + code;
		auto it = byKey.find (key);
		if (it == byKey.end ()) {
			Apartment a;
			a.office = true;
			a.section = r.section; a.code = code; a.story = r.story; a.storyName = r.storyName;
			a.label = c.officeLabel;
			a.typeName = L"встроенное помещение";
			it = byKey.emplace (key, a).first;
			order.push_back (key);
		}
		Apartment& a = it->second;
		a.rooms.push_back (ri);
		const double ar = RoundTo (r.area, c.dec);
		a.area += ar; a.total += ar; a.reduced += ar;
		a.x1 = std::min (a.x1, r.x1); a.y1 = std::min (a.y1, r.y1);
		a.x2 = std::max (a.x2, r.x2); a.y2 = std::max (a.y2, r.y2);
		if (ar > best[key]) {
			best[key] = ar;
			a.height = r.height;
			a.ax1 = r.x1; a.ay1 = r.y1; a.ax2 = r.x2; a.ay2 = r.y2;
		}
	}
	std::vector<Apartment> res;
	for (const auto& key : order) {
		Apartment a = byKey[key];
		a.area = RoundTo (a.area, c.dec); a.total = a.reduced = a.area;
		res.push_back (a);
	}
	return res;
}

static std::wstring WithSep (const std::wstring& s, const std::wstring& sep)
{
	std::wstring r;
	for (wchar_t ch : s) {
		if (ch == L' ' || ch == 0xA0) continue;
		r += ch == L',' ? sep[0] : ch;
	}
	return r;
}

std::wstring OfficeArea (double v, const Config& c) { return WithSep (FormatNum (RoundTo (v, c.dec), c.dec), c.officeSep) + L" м²"; }
std::wstring OfficeHeight (double v, const Config& c) { return L"h=" + WithSep (FormatNum (RoundTo (v, 2), 2), c.officeSep) + L"м"; }

std::wstring PassportNum (double v, const Config& c)
{
	std::wstring s = FormatNum (RoundTo (v, c.dec), c.dec);
	std::wstring r;
	for (wchar_t ch : s) {
		if (ch == L' ' || ch == 0xA0) continue;
		r += ch == L',' ? c.passportSep[0] : ch;
	}
	return r;
}

void PassportPlace (const Apartment& a, double bx1, double by1, double bx2, double by2, double w, double h, double gap, double& x, double& y)
{
	const double dTop = by2 - a.ay2, dBot = a.ay1 - by1, dLeft = a.ax1 - bx1, dRight = bx2 - a.ax2;
	const double cx = (a.ax1 + a.ax2) / 2, cy = (a.ay1 + a.ay2) / 2;
	const double vMin = std::min (dTop, dBot), hMin = std::min (dLeft, dRight);
	if (vMin <= hMin + 2.0) {		// сверху / снизу (продольный фасад; лоджии отодвигают край этажа)
		x = cx - w / 2;
		y = dTop <= dBot ? a.ay2 + gap : a.ay1 - gap - h;
	} else {
		y = cy - h / 2;
		x = dLeft <= dRight ? a.ax1 - gap - w : a.ax2 + gap;
	}
}

// ----------------------------------------------------------------------------- свободное место
static bool Overlap (const Rect& a, const Rect& b)
{
	return a.x1 < b.x2 && b.x1 < a.x2 && a.y1 < b.y2 && b.y1 < a.y2;
}

static bool InPoly (const std::vector<otd::Pt>& p, double x, double y)
{
	bool in = false;
	for (size_t i = 0, j = p.size () - 1; i < p.size (); j = i++) {
		if (((p[i].second > y) != (p[j].second > y)) &&
			x < (p[j].first - p[i].first) * (y - p[i].second) / (p[j].second - p[i].second) + p[i].first)
			in = !in;
	}
	return in;
}

static bool SegHitsRect (double ax, double ay, double bx, double by, const Rect& r)
{
	// отсечение отрезка прямоугольником (Лян — Барски)
	double t0 = 0, t1 = 1;
	const double dx = bx - ax, dy = by - ay;
	const double p[4] = { -dx, dx, -dy, dy };
	const double q[4] = { ax - r.x1, r.x2 - ax, ay - r.y1, r.y2 - ay };
	for (int i = 0; i < 4; ++i) {
		if (std::fabs (p[i]) < 1e-12) { if (q[i] < 0) return false; continue; }
		const double t = q[i] / p[i];
		if (p[i] < 0) { if (t > t1) return false; if (t > t0) t0 = t; }
		else { if (t < t0) return false; if (t < t1) t1 = t; }
	}
	return t1 - t0 > 1e-9;
}

void FreeSpace::AddShape (const std::vector<otd::Pt>& poly)
{
	if (poly.size () < 3) return;
	Rect b { 1e30, 1e30, -1e30, -1e30 };
	for (const auto& p : poly) {
		b.x1 = std::min (b.x1, p.first); b.y1 = std::min (b.y1, p.second);
		b.x2 = std::max (b.x2, p.first); b.y2 = std::max (b.y2, p.second);
	}
	shapes.push_back (poly);
	shapeBox.push_back (b);
}

void FreeSpace::AddRect (const Rect& r) { rects.push_back (r); }

bool FreeSpace::IsFree (const Rect& r) const
{
	for (const Rect& q : rects)
		if (Overlap (r, q)) return false;
	for (size_t i = 0; i < shapes.size (); ++i) {
		if (!Overlap (r, shapeBox[i])) continue;
		const auto& p = shapes[i];
		if (InPoly (p, (r.x1 + r.x2) / 2, (r.y1 + r.y2) / 2)) return false;		// паспорт внутри зоны / стены
		for (size_t k = 0; k < p.size (); ++k) {
			const auto& a = p[k];
			const auto& b = p[(k + 1) % p.size ()];
			if (SegHitsRect (a.first, a.second, b.first, b.second, r)) return false;
		}
	}
	return true;
}

bool PlaceFree (const Apartment& a, double bx1, double by1, double bx2, double by2, double w, double h,
				double minGap, double maxGap, double step, double margin, const FreeSpace& fs, double& x, double& y)
{
	PassportPlace (a, bx1, by1, bx2, by2, w, h, minGap, x, y);
	step = std::max (step, 0.01);
	// стороны по близости к краю этажа: 0 верх, 1 низ, 2 лево, 3 право
	// продольные фасады (верх / низ) предпочтительнее торцов: лоджии и балконы отодвигают край этажа до ~2 м
	const double kLongBias = 2.0;
	std::vector<std::pair<double, int>> sides = { { by2 - a.ay2 - kLongBias, 0 }, { a.ay1 - by1 - kLongBias, 1 },
												  { a.ax1 - bx1, 2 }, { bx2 - a.ax2, 3 } };
	std::stable_sort (sides.begin (), sides.end ());
	const double cx = (a.ax1 + a.ax2) / 2, cy = (a.ay1 + a.ay2) / 2;
	const double sidePenalty = 4 * step + (w + h) / 2;		// другая сторона «дороже» небольшого отступа
	bool found = false;
	double best = 1e30;
	for (size_t rank = 0; rank < sides.size (); ++rank) {
		const int side = sides[rank].second;
		const bool horiz = side <= 1;
		const double span = horiz ? a.ax2 - a.ax1 : a.ay2 - a.ay1;
		const double size = horiz ? w : h;
		const double maxOff = std::max (0.0, span / 2 - size / 2) + size / 2;		// паспорт — в пределах стороны квартиры
		for (double d = minGap; d <= maxGap + 1e-9; d += step) {
			const double base = d + rank * sidePenalty;
			if (base >= best) break;
			bool hit = false;
			for (int k = 0; ; ++k) {
				const double off = ((k + 1) / 2) * step * (k % 2 == 1 ? 1 : -1);
				if (std::fabs (off) > maxOff + 1e-9) break;
				const double score = base + 0.5 * std::fabs (off);
				if (score >= best) break;
				double px, py;
				if (side == 0) { px = cx - w / 2 + off; py = a.ay2 + d; }
				else if (side == 1) { px = cx - w / 2 + off; py = a.ay1 - d - h; }
				else if (side == 2) { px = a.ax1 - d - w; py = cy - h / 2 + off; }
				else { px = a.ax2 + d; py = cy - h / 2 + off; }
				const Rect r { px - margin, py - margin, px + w + margin, py + h + margin };
				if (fs.IsFree (r)) {
					best = score; x = px; y = py; found = true; hit = true;
					break;
				}
			}
			if (hit) break;
		}
	}
	return found;
}

// ----------------------------------------------------------------------------- ТЭП
bool IsUnderground (int index, double level, const std::wstring& name)
{
	if (index < 0 || level < -0.5) return true;
	const std::wstring n = otd::Lower (name);
	return n.find (L"подвал") != std::wstring::npos || n.find (L"подполь") != std::wstring::npos || n.find (L"подзем") != std::wstring::npos;
}

std::vector<std::wstring> SortSections (std::vector<std::wstring> s)
{
	std::sort (s.begin (), s.end (), [] (const std::wstring& a, const std::wstring& b) {
		const double na = ToNum (a, 1e18), nb = ToNum (b, 1e18);
		if (na != nb) return na < nb;
		return a < b;
	});
	s.erase (std::unique (s.begin (), s.end ()), s.end ());
	return s;
}

namespace {

struct Acc {
	std::map<std::wstring, double> v;
	double Total () const { double t = 0; for (const auto& kv : v) t += kv.second; return t; }
};

std::wstring Area (double v, int dec) { return std::fabs (v) < 0.5 * std::pow (10.0, -dec) ? std::wstring (L"-") : FormatNum (v, dec); }
std::wstring Count (double v) { return std::lround (v) == 0 ? std::wstring (L"-") : std::to_wstring (std::lround (v)); }

}	// namespace

Tep BuildTep (const std::vector<Room>& rooms, const std::vector<Apartment>& apts, const Config& c)
{
	Tep t;
	std::vector<std::wstring> secs;
	for (const Room& r : rooms) if (!c.excluded.Has (r.catCode) || c.building.Has (r.catCode) || c.volume.Has (r.catCode) || c.houseArea.Has (r.catCode)) secs.push_back (r.section);
	t.sections = SortSections (secs);

	// этажи: Above — надземные с зонами; Under — подземные с зонами; Living — надземные с помещениями квартир.
	// Этажность — надземные этажи с первого до последнего этажа с квартирами; количество этажей = этажность + подземные.
	std::map<std::wstring, std::set<int>> storiesAbove, storiesUnder, storiesLiving;
	std::map<int, std::wstring> names;
	Acc build, vol, volUnder, house, houseUnder, base, baseTech, baseRest, builtIn, living, aptArea, aptTotal, aptReduced, storage, nonRes, nonResN, common;
	// для таблицы проверки: строка -> секция -> «код имя» -> (кол-во, сумма)
	std::map<std::wstring, std::map<std::wstring, std::map<std::wstring, std::pair<int, double>>>> contrib;
	std::map<std::wstring, std::map<std::wstring, std::vector<std::wstring>>> notes;
	std::map<std::wstring, std::map<std::wstring, std::set<std::wstring>>> zoneSeen;
	auto addZone = [&t, &zoneSeen] (const std::wstring& key, const Room& r) {
		if (!r.guid.empty () && zoneSeen[key][r.section].insert (r.guid).second)
			t.zones[key][r.section].push_back (r.guid);
	};
	auto add = [&contrib, &addZone] (const std::wstring& key, const Room& r, double v, const std::wstring& suffix = std::wstring ()) {
		auto& e = contrib[key][r.section][r.catCode + L" " + r.name + suffix];
		e.first += 1;
		e.second += v;
		addZone (key, r);
	};
	const std::wstring kVolU = L"3/в т.ч. подземная часть:", kVolA = L"3/в т.ч. надземная часть:", kHouseU = L"4/в т.ч. подземная часть:";
	const std::wstring kTech = L"5/в т.ч. площадь тех. помещений:", kBaseRest = L"5/в т.ч. площадь подвального помещения и ЛК:";
	for (const Room& r : rooms) {
		const std::wstring& s = r.section;
		const std::wstring& k = r.catCode;
		if (c.building.Has (k)) { build.v[s] += r.area; add (L"1", r, r.area); }
		if (c.volume.Has (k)) {
			vol.v[s] += r.volume; add (L"3", r, r.volume);
			if (r.underground) { volUnder.v[s] += r.volume; add (kVolU, r, r.volume); }
			else add (kVolA, r, r.volume);
		}
		if (c.houseArea.Has (k)) {
			house.v[s] += r.area; add (L"4", r, r.area);
			if (r.underground) { houseUnder.v[s] += r.area; add (kHouseU, r, r.area); }
		}
		if (c.excluded.Has (k)) continue;
		names[r.story] = r.storyName;
		if (r.underground) storiesUnder[s].insert (r.story);
		else storiesAbove[s].insert (r.story);
		if (c.apartment.Has (k) && !r.underground) storiesLiving[s].insert (r.story);
		const double a = RoundTo (r.area, c.dec);
		if (c.basement.Has (k)) {		// подвал — зоны подвальных помещений (3xxx)
			base.v[s] += a; add (L"5", r, a);
			if (c.basementRest.Has (k)) { baseRest.v[s] += a; add (kBaseRest, r, a); }
			else if (c.tech.Has (k)) { baseTech.v[s] += a; add (kTech, r, a); }
		}
		if (c.builtIn.Has (k)) { builtIn.v[s] += a; add (L"6", r, a); }
		if (c.storage.Has (k)) { storage.v[s] += a; add (L"11", r, a); }
		if (c.nonResidential.Has (k)) { nonRes.v[s] += a; nonResN.v[s] += 1; add (L"12", r, a); add (L"13", r, 1); }
		if (c.common.Has (k) && !r.underground) { common.v[s] += a; add (L"14", r, a); }
	}
	std::map<std::wstring, std::map<int, int>> types;		// секция -> порядок типа -> количество
	std::map<int, std::wstring> typeNames;
	// как в томе АР: студии, 1-комнатные с кухней-столовой, 2-комнатные с кухней и с кухней-столовой — всегда;
	// 1-комнатные с отдельной кухней — только если такие квартиры есть
	for (int o : { 0, 12, 21, 22 })
		typeNames[o] = o == 0 ? TypeName (1, false, true) : TypeName (o / 10, o % 10 == 2, false);
	std::map<std::wstring, std::map<int, std::vector<std::wstring>>> typeApts;	// секция -> тип -> номера квартир
	Acc aptN;
	for (const Apartment& a : apts) {
		typeApts[a.section][a.typeOrder].push_back (a.code);
		for (size_t i : a.rooms) {
			if (i >= rooms.size ()) continue;
			const Room& r = rooms[i];
			addZone (L"16", r);
			if (!a.typeName.empty ()) addZone (L"16/" + a.typeName, r);
			const bool summer = c.balcony.Has (r.catCode) || c.loggia.Has (r.catCode);
			const double ar = RoundTo (r.area, c.dec);
			double kf = 1;
			if (c.balcony.Has (r.catCode)) kf = c.coefBalcony;
			else if (c.loggia.Has (r.catCode)) kf = c.coefLoggia;
			if (c.living.Has (r.catCode)) add (L"7", r, ar);
			if (summer) {
				add (L"9", r, ar);
				// как в п. 10 (BuildApartments): от точной площади, а не от уже округлённой
				add (L"10", r, RoundTo (r.area * kf, c.dec), L" × " + FormatNum (kf, 1));
			} else {
				add (L"8", r, ar); add (L"9", r, ar); add (L"10", r, ar);
			}
		}
		living.v[a.section] += a.living;
		aptArea.v[a.section] += a.area;
		aptTotal.v[a.section] += a.total;
		aptReduced.v[a.section] += a.reduced;
		aptN.v[a.section] += 1;
		types[a.section][a.typeOrder] += 1;
		typeNames[a.typeOrder] = a.typeName;
	}

	const int d = c.dec;
	std::wstring lastNum;
	auto row = [&] (const std::wstring& num, const std::wstring& name, const std::wstring& unit, bool sub = false, bool bold = false) -> TepRow& {
		TepRow r; r.num = num; r.name = name; r.unit = unit; r.sub = sub; r.bold = bold;
		if (!num.empty ()) lastNum = num;
		r.key = num.empty () ? lastNum + L"/" + name : num;
		t.rows.push_back (r);
		return t.rows.back ();
	};
	auto areaRow = [&] (const std::wstring& num, const std::wstring& name, const Acc& acc, bool sub = false, bool bold = false, const wchar_t* unit = L"м²") {
		TepRow& r = row (num, name, unit, sub, bold);
		for (const auto& s : t.sections) r.cells.push_back (Area (acc.v.count (s) ? acc.v.at (s) : 0, d));
		r.total = Area (acc.Total (), d);
	};
	auto floorsAbove = [&] (const std::wstring& s) {
		if (!storiesLiving.count (s) || !storiesAbove.count (s)) return 0;
		const int top = *storiesLiving.at (s).rbegin ();
		int n = 0;
		for (int st : storiesAbove.at (s)) if (st <= top) ++n;		// с первого надземного до последнего с квартирами
		return n;
	};
	auto floorsRow = [&] (TepRow& r, int mode) {		// 0 этажность, 1 количество этажей, 2 подземных
		std::set<int> vals;
		for (const auto& s : t.sections) {
			const int un = storiesUnder.count (s) ? (int) storiesUnder.at (s).size () : 0;
			const int v = mode == 0 ? floorsAbove (s) : (mode == 1 ? floorsAbove (s) + un : un);
			r.cells.push_back (v == 0 ? std::wstring (L"-") : std::to_wstring (v));
			vals.insert (v);
		}
		r.total = vals.size () == 1 ? (*vals.begin () == 0 ? std::wstring (L"-") : std::to_wstring (*vals.begin ())) : std::wstring (L"перем.");
	};

	for (const auto& s : t.sections) {
		auto list = [&names] (const std::vector<int>& v) {
			std::wstring r;
			if (v.empty ()) return std::wstring (L"нет");
			if (v.size () <= 3) { for (int st : v) r += (r.empty () ? L"" : L", ") + names[st]; return r; }
			return names[v.front ()] + L" … " + names[v.back ()];
		};
		std::vector<int> above, under, over;
		const int top = storiesLiving.count (s) ? *storiesLiving.at (s).rbegin () : -100000;
		if (storiesAbove.count (s)) for (int st : storiesAbove.at (s)) (st <= top ? above : over).push_back (st);
		if (storiesUnder.count (s)) under.assign (storiesUnder.at (s).begin (), storiesUnder.at (s).end ());
		std::wstring txt = L"Секция " + s + L": этажность " + std::to_wstring (above.size ()) + L" (" + list (above) + L"), подземные " +
						   std::to_wstring (under.size ()) + L" (" + list (under) + L")";
		if (!over.empty ()) txt += L", выше последнего жилого — не считаются: " + list (over);
		t.floorsInfo.push_back (txt + L".");
		auto full = [&names] (const std::vector<int>& v) { std::wstring r; for (int st : v) r += (r.empty () ? L"" : L", ") + names[st]; return r; };
		if (!above.empty ()) notes[L"2"][s].push_back (L"этажи: " + full (above) + (top > -100000 ? L" (последний жилой — " + names[top] + L")" : L""));
		if (!above.empty () || !under.empty ()) notes[L"2.1"][s].push_back (L"этажность + подземные");
		if (!under.empty ()) notes[L"2.1/в т.ч. подземных:"][s].push_back (L"этажи: " + full (under));
		if (!over.empty ()) notes[L"2"][s].push_back (L"не считаются (выше последнего жилого): " + full (over));
	}

	areaRow (L"1", L"Площадь застройки", build);
	floorsRow (row (L"2", L"Этажность здания", L"эт."), 0);
	floorsRow (row (L"2.1", L"Количество этажей,", L"эт."), 1);
	floorsRow (row (L"", L"в т.ч. подземных:", L"эт.", true), 2);
	{
		Acc above;
		for (const auto& kv : vol.v) above.v[kv.first] = kv.second - (volUnder.v.count (kv.first) ? volUnder.v[kv.first] : 0);
		areaRow (L"3", L"Строительный объем,", vol, false, false, L"м³");
		areaRow (L"", L"в т.ч. подземная часть:", volUnder, true, false, L"м³");
		areaRow (L"", L"в т.ч. надземная часть:", above, true, false, L"м³");
	}
	areaRow (L"4", L"Площадь жилого здания", house);
	areaRow (L"", L"в т.ч. подземная часть:", houseUnder, true, false, L"");
	areaRow (L"5", L"Площадь подвала,", base);
	areaRow (L"", L"в т.ч. площадь тех. помещений:", baseTech, true);
	areaRow (L"", L"в т.ч. площадь подвального помещения и ЛК:", baseRest, true);
	areaRow (L"6", L"Общая площадь встроенных помещений (админ. помещ.)", builtIn);
	areaRow (L"7", L"Жилая площадь квартир", living);
	areaRow (L"8", L"Площадь квартир (без балконов и лоджий)", aptArea);
	areaRow (L"9", L"Общая площадь квартир (с балконами и лоджиями без понижающего коэффициента)", aptTotal, false, true);
	areaRow (L"10", L"Общая приведенная площадь квартир (с балконами с коэфф. " + FormatNum (c.coefBalcony, 1) + L" и лоджиями с коэфф. " +
				   FormatNum (c.coefLoggia, 1) + L")", aptReduced, false, true);
	areaRow (L"11", L"Площадь индивидуальных кладовых (1 этаж)", storage);
	areaRow (L"12", L"Площадь нежилых помещений (продаваемая)", nonRes);
	{
		TepRow& r = row (L"13", L"Количество нежилых помещений", L"шт.");
		for (const auto& s : t.sections) r.cells.push_back (Count (nonResN.v.count (s) ? nonResN.v.at (s) : 0));
		r.total = Count (nonResN.Total ());
	}
	areaRow (L"14", L"Площадь общедомовых помещений (без подвала)", common);
	{
		Acc sum;
		for (const auto& s : t.sections) {
			auto g = [&s] (const Acc& a) { return a.v.count (s) ? a.v.at (s) : 0.0; };
			sum.v[s] = g (aptReduced) + g (builtIn) + g (nonRes) + g (storage) + g (common);
			notes[L"15"][s].push_back (L"п.10 " + Area (g (aptReduced), d) + L" + п.6 " + Area (g (builtIn), d) + L" + п.12 " + Area (g (nonRes), d) +
									   L" + п.11 " + Area (g (storage), d) + L" + п.14 " + Area (g (common), d));
		}
		areaRow (L"15", L"Общая площадь помещений жилого дома: общая площадь квартир (приведенная) + общая площадь офисов + "
						L"площадь нежилых помещений + площадь индивидуальных кладовых + площадь общедомовых помещений", sum);
	}
	{
		const double all = aptN.Total ();
		TepRow& r = row (L"16", L"Количество квартир, в т.ч.:", L"шт.");
		for (const auto& s : t.sections) r.cells.push_back (Count (aptN.v.count (s) ? aptN.v.at (s) : 0));
		r.total = all > 0 ? std::to_wstring (std::lround (all)) + L" (100%)" : std::wstring (L"-");
		for (const auto& tn : typeNames) {
			TepRow& q = row (L"", tn.second, L"шт.", true);
			int sum = 0;
			for (const auto& s : t.sections) {
				const int n = types.count (s) && types.at (s).count (tn.first) ? types.at (s).at (tn.first) : 0;
				if (n > 0) {
					std::vector<std::wstring> codes = typeApts[s][tn.first];
					std::sort (codes.begin (), codes.end (), [] (const std::wstring& x, const std::wstring& y) {
						const double a = ToNum (x, 1e18), b = ToNum (y, 1e18);
						return a != b ? a < b : x < y;
					});
					std::wstring list;
					for (const auto& cd : codes) list += (list.empty () ? L"" : L", ") + cd;
					notes[q.key][s].push_back (L"кв. " + list);
				}
				sum += n;
				q.cells.push_back (n == 0 ? std::wstring (L"-") : std::to_wstring (n));
			}
			q.total = std::to_wstring (sum) + L" (" + std::to_wstring (all > 0 ? std::lround (sum * 100.0 / all) : 0) + L"%)";
		}
	}
	{
		TepRow& r = row (L"17", L"Количество жителей (" + FormatNum (c.perResident, 0) + L" м²/чел.), по СП 42.13330.2016 (табл. 5.1)", L"чел.");
		long sum = 0;
		for (const auto& s : t.sections) {
			const double red = aptReduced.v.count (s) ? aptReduced.v.at (s) : 0;
			const long n = std::lround (std::floor (red / c.perResident + 0.5));
			sum += n;
			if (red > 0) notes[L"17"][s].push_back (L"п.10 " + Area (red, d) + L" / " + FormatNum (c.perResident, 0) + L" м²");
			r.cells.push_back (Count ((double) n));
		}
		r.total = Count ((double) sum);
	}
	{
		TepRow& r = row (L"18", L"Количество работающих (офисы)", L"чел.");
		for (size_t i = 0; i < t.sections.size (); ++i) r.cells.push_back (L"-");
		r.total = L"-";
	}

	// значения вручную
	for (auto& r : t.rows) {
		if (r.num.empty ()) continue;
		const auto it = c.manual.find (r.num);
		if (it == c.manual.end ()) continue;
		bool anySec = false;
		double sum = 0;
		bool numeric = true;
		for (size_t i = 0; i < t.sections.size (); ++i) {
			const auto jt = it->second.find (t.sections[i]);
			if (jt == it->second.end ()) continue;
			r.cells[i] = jt->second;
			anySec = true;
			notes[r.key][t.sections[i]].push_back (L"задано вручную (файл данных, [Вручную])");
		}
		for (size_t i = 0; i < t.sections.size (); ++i) {
			if (r.cells[i] == L"-") continue;
			const double v = ToNum (r.cells[i], std::nan (""));
			if (std::isnan (v)) { numeric = false; break; }
			sum += v;
		}
		const auto tt = it->second.find (L"всего");
		if (tt != it->second.end ()) r.total = tt->second;
		else if (anySec && numeric)
			r.total = r.unit == L"чел." || r.unit == L"шт." || r.unit == L"эт." ? Count (sum) : Area (sum, d);
	}

	// таблица проверки
	for (const auto& r : t.rows) {
		const bool cnt = r.key == L"13";
		const bool vol3 = r.unit == L"м³";
		for (const auto& sec : t.sections) {
			std::vector<std::wstring> lines;
			const auto ci = contrib.find (r.key);
			if (ci != contrib.end () && ci->second.count (sec))
				for (const auto& kv : ci->second.at (sec))
					lines.push_back (kv.first + L" — " + std::to_wstring (kv.second.first) + L" шт." +
									 (cnt ? std::wstring () : L", " + Area (kv.second.second, d) + (vol3 ? L" м³" : L" м²")));
			const auto ni = notes.find (r.key);
			if (ni != notes.end () && ni->second.count (sec))
				for (const auto& n : ni->second.at (sec)) lines.push_back (n);
			if (!lines.empty ()) t.check[r.key][sec] = lines;
		}
	}
	return t;
}

std::wstring Tep::ZoneTag (const std::wstring& key, const std::wstring& section) const
{
	const auto it = zones.find (key);
	if (it == zones.end ()) return std::wstring ();
	if (!section.empty () && it->second.count (section) == 0) return std::wstring ();
	return L"T:" + key + L"|" + section;
}

std::wstring ZonesText (const Tep& t)
{
	std::wstring s;
	for (const auto& kv : t.zones)
		for (const auto& sv : kv.second) {
			s += kv.first + L"\t" + sv.first + L"\t";
			for (size_t i = 0; i < sv.second.size (); ++i) s += (i ? L";" : L"") + sv.second[i];
			s += L"\n";
		}
	return s;
}

std::vector<std::wstring> ZonesByTag (const std::wstring& zonesText, const std::wstring& tag)
{
	std::vector<std::wstring> res;
	if (tag.compare (0, 2, L"T:") != 0) return res;
	const size_t bar = tag.rfind (L'|');
	if (bar == std::wstring::npos) return res;
	const std::wstring key = tag.substr (2, bar - 2), sec = tag.substr (bar + 1);
	size_t p = 0;
	while (p < zonesText.size ()) {
		size_t e = zonesText.find (L'\n', p);
		if (e == std::wstring::npos) e = zonesText.size ();
		const std::wstring line = zonesText.substr (p, e - p);
		p = e + 1;
		const size_t t1 = line.find (L'\t'), t2 = t1 == std::wstring::npos ? t1 : line.find (L'\t', t1 + 1);
		if (t2 == std::wstring::npos) continue;
		if (line.substr (0, t1) != key) continue;
		if (!sec.empty () && line.substr (t1 + 1, t2 - t1 - 1) != sec) continue;
		size_t q = t2 + 1;
		while (q < line.size ()) {
			size_t f = line.find (L';', q);
			if (f == std::wstring::npos) f = line.size ();
			if (f > q) res.push_back (line.substr (q, f - q));
			q = f + 1;
		}
	}
	return res;
}

otd::TableLayout LayoutTep (const Tep& t, const std::wstring& title)
{
	std::vector<double> colW = { 14, 110, 16, 26 };
	for (size_t i = 0; i < t.sections.size (); ++i) colW.push_back (22);
	std::vector<otd::GridCell> cells;
	auto add = [&cells] (int r, int c, const std::wstring& s, bool bold = false, bool left = false, double indent = 0) {
		otd::GridCell g; g.r1 = g.r2 = r; g.c1 = g.c2 = c; g.text = s; g.bold = bold; g.left = left; g.indent = indent;
		cells.push_back (g);
	};
	add (0, 0, L"№ п/п", true); add (0, 1, L"Наименование показателя", true); add (0, 2, L"Ед. изм.", true); add (0, 3, L"ВСЕГО", true);
	for (size_t i = 0; i < t.sections.size (); ++i) add (0, 4 + (int) i, L"Секция " + t.sections[i], true);
	int r = 1;
	for (const auto& row : t.rows) {
		const size_t c0 = cells.size ();
		const std::wstring all = t.ZoneTag (row.key);
		add (r, 0, row.num);
		add (r, 1, row.name, row.bold, true, row.sub ? 8.0 : 0.0);
		add (r, 2, row.unit);
		add (r, 3, row.total, row.bold);
		for (size_t k = c0; k < cells.size (); ++k) cells[k].tag = all;		// номер, название, всего — зоны всех секций
		for (size_t i = 0; i < row.cells.size (); ++i) {
			add (r, 4 + (int) i, row.cells[i]);
			if (i < t.sections.size ()) cells.back ().tag = t.ZoneTag (row.key, t.sections[i]);
		}
		++r;
	}
	otd::TableStyle st;
	st.minRow = 6;
	return otd::RenderGrid (cells, r, 1, colW, st, title);
}

otd::TableLayout LayoutTepCheck (const Tep& t, const std::wstring& title)
{
	const std::vector<double> colW = { 12, 72, 16, 150, 24 };
	std::vector<otd::GridCell> cells;
	auto add = [&cells] (int r1, int r2, int c, const std::wstring& s, bool bold = false, bool left = false, double indent = 0) {
		otd::GridCell g; g.r1 = r1; g.r2 = r2; g.c1 = g.c2 = c; g.text = s; g.bold = bold; g.left = left; g.indent = indent;
		cells.push_back (g);
	};
	add (0, 0, 0, L"№ п/п", true); add (0, 0, 1, L"Показатель", true); add (0, 0, 2, L"Секция", true);
	add (0, 0, 3, L"Что учтено: код и имя зоны — количество, сумма; этажи; квартиры", true); add (0, 0, 4, L"Значение", true);
	int r = 1;
	for (const auto& row : t.rows) {
		const auto it = t.check.find (row.key);
		if (it == t.check.end ()) continue;
		const int r0 = r;
		for (size_t i = 0; i < t.sections.size (); ++i) {
			const auto jt = it->second.find (t.sections[i]);
			if (jt == it->second.end ()) continue;
			std::wstring txt;
			for (const auto& l : jt->second) txt += (txt.empty () ? L"" : L"\n") + l;
			const size_t c0 = cells.size ();
			add (r, r, 2, t.sections[i]);
			add (r, r, 3, txt, false, true);
			add (r, r, 4, i < row.cells.size () ? row.cells[i] : std::wstring ());
			const std::wstring tag = t.ZoneTag (row.key, t.sections[i]);
			for (size_t k = c0; k < cells.size (); ++k) cells[k].tag = tag;
			++r;
		}
		const std::wstring all = t.ZoneTag (row.key);
		add (r0, r - 1, 0, row.num);
		cells.back ().tag = all;
		add (r0, r - 1, 1, row.name, false, true, row.sub ? 4.0 : 0.0);
		cells.back ().tag = all;
	}
	otd::TableStyle st;
	st.minRow = 6;
	return otd::RenderGrid (cells, r, 1, colW, st, title);
}

xlsx::Sheet TepCheckSheet (const Tep& t)
{
	xlsx::Sheet sh;
	sh.name = L"Проверка ТЭП";
	const wchar_t* head[] = { L"№ п/п", L"Показатель", L"Секция", L"Что учтено", L"Значение" };
	const double w[] = { 7, 45, 9, 100, 12 };
	for (int i = 0; i < 5; ++i) { sh.Set (0, i, head[i], xlsx::Head); sh.colWidth[i] = w[i]; }
	int r = 1;
	for (const auto& row : t.rows) {
		const auto it = t.check.find (row.key);
		if (it == t.check.end ()) continue;
		for (size_t i = 0; i < t.sections.size (); ++i) {
			const auto jt = it->second.find (t.sections[i]);
			if (jt == it->second.end ()) continue;
			for (const auto& l : jt->second) {
				sh.Set (r, 0, row.num, xlsx::Text);
				sh.Set (r, 1, (row.sub ? L"      " : L"") + row.name, xlsx::TextLeft);
				sh.Set (r, 2, t.sections[i], xlsx::Text);
				sh.Set (r, 3, l, xlsx::TextLeft);
				sh.Set (r, 4, i < row.cells.size () ? row.cells[i] : std::wstring (), xlsx::Text);
				++r;
			}
		}
	}
	return sh;
}

xlsx::Sheet TepSheet (const Tep& t, const std::wstring& title)
{
	xlsx::Sheet sh;
	sh.name = L"ТЭП";
	sh.landscape = false;
	const int nc = 4 + (int) t.sections.size ();
	sh.Set (0, 0, title, xlsx::Title);
	sh.Merge (0, 0, 0, nc - 1);
	sh.Set (2, 0, L"№ п/п", xlsx::Head); sh.Set (2, 1, L"Наименование показателя", xlsx::Head);
	sh.Set (2, 2, L"Ед. изм.", xlsx::Head); sh.Set (2, 3, L"ВСЕГО", xlsx::Head);
	for (size_t i = 0; i < t.sections.size (); ++i) sh.Set (2, 4 + (int) i, L"Секция " + t.sections[i], xlsx::Head);
	sh.colWidth[0] = 7; sh.colWidth[1] = 55; sh.colWidth[2] = 8; sh.colWidth[3] = 13;
	for (int c = 4; c < nc; ++c) sh.colWidth[c] = 11;
	int r = 3;
	for (const auto& row : t.rows) {
		sh.Set (r, 0, row.num, xlsx::Text);
		sh.Set (r, 1, (row.sub ? L"      " : L"") + row.name, xlsx::TextLeft);
		sh.Set (r, 2, row.unit, xlsx::Text);
		sh.Set (r, 3, row.total, xlsx::Text);
		for (size_t i = 0; i < row.cells.size (); ++i) sh.Set (r, 4 + (int) i, row.cells[i], xlsx::Text);
		++r;
	}
	return sh;
}

xlsx::Sheet ApartmentsSheet (const std::vector<Room>& rooms, const std::vector<Apartment>& apts, const Config& c)
{
	xlsx::Sheet sh;
	sh.name = L"Квартиры";
	const wchar_t* head[] = { L"Секция", L"Этаж", L"Квартира", L"Тип", L"Вид квартиры", L"Жилая, м²", L"Площадь квартиры, м²",
							  L"Общая (без коэф.), м²", L"Приведённая, м²", L"Помещения (площадь округлённая; летние — × коэф.)" };
	for (int i = 0; i < 10; ++i) sh.Set (0, i, head[i], xlsx::Head);
	const double w[] = { 8, 14, 10, 6, 30, 10, 12, 12, 12, 90 };
	for (int i = 0; i < 10; ++i) sh.colWidth[i] = w[i];
	int r = 1;
	for (const auto& a : apts) {
		sh.Set (r, 0, a.section, xlsx::Text);
		sh.Set (r, 1, a.storyName, xlsx::Text);
		sh.Set (r, 2, a.code, xlsx::Text);
		sh.Set (r, 3, a.label, xlsx::Text);
		sh.Set (r, 4, a.typeName, xlsx::TextLeft);
		sh.SetNum (r, 5, a.living); sh.SetNum (r, 6, a.area); sh.SetNum (r, 7, a.total); sh.SetNum (r, 8, a.reduced);
		std::wstring list;
		for (size_t i : a.rooms) {
			const Room& q = rooms[i];
			std::wstring s = (q.number.empty () ? std::wstring () : q.number + L" ") + q.name + L" " + FormatNum (RoundTo (q.area, c.dec), c.dec);
			if (c.balcony.Has (q.catCode)) s += L" × " + FormatNum (c.coefBalcony, 1);
			else if (c.loggia.Has (q.catCode)) s += L" × " + FormatNum (c.coefLoggia, 1);
			list += (list.empty () ? L"" : L"; ") + s;
		}
		sh.Set (r, 9, list, xlsx::TextLeft);
		++r;
	}
	return sh;
}

}	// namespace tep
