// The skin of a combined rack, put together on the device for a set of installed modules: the C++ twin of core/tools/compose_skin.py
// (which is the reference, and what tests/compose_test.cpp checks this against, byte for byte). Input: the store the build writes
// (store/store.json: the template TUI.json with markers, each module's widgets per screen column, the paged picker's parts) and
// the module types to install in order; output: TUI.json, cells.png (the rack bar's frames) and rackset.txt.
// Files are written as x.new and renamed, TUI.json last, so an interrupted install leaves the old skin whole.
#pragma once

#include <cstdint>
#include <cstdio>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <sys/stat.h>
#include <unistd.h>

namespace skin {

// ---- a small JSON value: ordered objects (key order matters to MPC), UTF-8 strings, integers ----------------------------------
struct J {
	enum Type { Null, Bool, Int, Real, Str, Arr, Obj } t = Null;
	bool b = false;
	long long i = 0;
	double d = 0;
	std::string s;
	std::vector<J> a;
	std::vector<std::pair<std::string, J>> o;

	J() = default;
	J(bool v) : t(Bool), b(v) {}
	J(int v) : t(Int), i(v) {}
	J(long long v) : t(Int), i(v) {}
	J(const char *v) : t(Str), s(v) {}
	J(const std::string &v) : t(Str), s(v) {}
	static J arr() { J j; j.t = Arr; return j; }
	static J obj() { J j; j.t = Obj; return j; }

	J &add(const std::string &k, J v) { o.emplace_back(k, std::move(v)); return *this; }
	J &push(J v) { a.push_back(std::move(v)); return *this; }
	const J &at(const std::string &k) const
	{
		for (const auto &kv : o)
			if (kv.first == k) return kv.second;
		throw std::runtime_error("no key " + k);
	}
	bool has(const std::string &k) const
	{
		for (const auto &kv : o)
			if (kv.first == k) return true;
		return false;
	}
	const J &at(size_t n) const { return a.at(n); }
	size_t size() const { return t == Arr ? a.size() : o.size(); }
	int num() const { return int(i); }
};

class Parser {
public:
	explicit Parser(const std::string &text) : p_(text.data()), end_(text.data() + text.size()) {}
	J parse() { J v = value(); ws(); return v; }

private:
	const char *p_, *end_;
	int depth_ = 0; // a damaged or hostile file must not run the stack out
	struct Deeper { int &d; explicit Deeper(int &n) : d(n) { ++d; } ~Deeper() { --d; } };
	void ws() { while (p_ < end_ && (*p_ == ' ' || *p_ == '\n' || *p_ == '\r' || *p_ == '\t')) ++p_; }
	[[noreturn]] void fail(const char *m) const { throw std::runtime_error(std::string("json: ") + m); }
	static void utf8(std::string &s, unsigned c)
	{
		if (c < 0x80) s += char(c);
		else if (c < 0x800) { s += char(0xC0 | (c >> 6)); s += char(0x80 | (c & 63)); }
		else if (c < 0x10000) { s += char(0xE0 | (c >> 12)); s += char(0x80 | ((c >> 6) & 63)); s += char(0x80 | (c & 63)); }
		else { s += char(0xF0 | (c >> 18)); s += char(0x80 | ((c >> 12) & 63)); s += char(0x80 | ((c >> 6) & 63)); s += char(0x80 | (c & 63)); }
	}
	unsigned hex4()
	{
		unsigned c = 0;
		for (int k = 0; k < 4; ++k) {
			if (p_ >= end_) fail("short \\u");
			const char h = *p_++;
			c = c * 16 + unsigned(h >= 'a' ? h - 'a' + 10 : h >= 'A' ? h - 'A' + 10 : h - '0');
		}
		return c;
	}
	std::string str()
	{
		std::string s;
		++p_; // the opening quote
		while (p_ < end_ && *p_ != '"') {
			if (*p_ != '\\') { s += *p_++; continue; }
			++p_;
			if (p_ >= end_) fail("short escape");
			const char e = *p_++;
			switch (e) {
			case 'n': s += '\n'; break;
			case 'r': s += '\r'; break;
			case 't': s += '\t'; break;
			case 'b': s += '\b'; break;
			case 'f': s += '\f'; break;
			case 'u': {
				unsigned c = hex4();
				if (c >= 0xD800 && c < 0xDC00 && p_ + 1 < end_ && p_[0] == '\\' && p_[1] == 'u') {
					p_ += 2;
					const unsigned lo = hex4();
					c = 0x10000 + ((c - 0xD800) << 10) + (lo - 0xDC00);
				}
				utf8(s, c);
				break;
			}
			default: s += e; // " \ /
			}
		}
		if (p_ >= end_) fail("unterminated string");
		++p_;
		return s;
	}
	J value()
	{
		const Deeper deeper(depth_);
		if (depth_ > 64) fail("nested too deep");
		ws();
		if (p_ >= end_) fail("end of input");
		const char c = *p_;
		if (c == '{') {
			J v = J::obj();
			++p_; ws();
			if (*p_ == '}') { ++p_; return v; }
			for (;;) {
				ws();
				std::string k = str();
				ws();
				if (*p_++ != ':') fail("expected :");
				v.o.emplace_back(std::move(k), value());
				ws();
				if (*p_ == ',') { ++p_; continue; }
				if (*p_++ != '}') fail("expected }");
				return v;
			}
		}
		if (c == '[') {
			J v = J::arr();
			++p_; ws();
			if (*p_ == ']') { ++p_; return v; }
			for (;;) {
				v.a.push_back(value());
				ws();
				if (*p_ == ',') { ++p_; continue; }
				if (*p_++ != ']') fail("expected ]");
				return v;
			}
		}
		if (c == '"') { J v; v.t = J::Str; v.s = str(); return v; }
		if (!std::string(p_, size_t(std::min<long>(4, end_ - p_))).compare(0, 4, "true")) { p_ += 4; return J(true); }
		if (!std::string(p_, size_t(std::min<long>(5, end_ - p_))).compare(0, 5, "false")) { p_ += 5; return J(false); }
		if (!std::string(p_, size_t(std::min<long>(4, end_ - p_))).compare(0, 4, "null")) { p_ += 4; return J(); }
		char *q = nullptr;
		const long long iv = std::strtoll(p_, &q, 10);
		if (q == p_) fail("unexpected character");
		if (*q == '.' || *q == 'e' || *q == 'E') {
			J v; v.t = J::Real; v.d = std::strtod(p_, &q); p_ = q; return v;
		}
		p_ = q;
		return J(iv);
	}
};

// Python's json.dumps(separators=(",", ":")): ASCII only (other characters as \uXXXX)
inline void dump(const J &v, std::string &out)
{
	switch (v.t) {
	case J::Null: out += "null"; break;
	case J::Bool: out += v.b ? "true" : "false"; break;
	case J::Int: out += std::to_string(v.i); break;
	case J::Real: { char b[40]; std::snprintf(b, sizeof b, "%.17g", v.d); out += b; break; }
	case J::Str: {
		out += '"';
		const unsigned char *p = reinterpret_cast<const unsigned char *>(v.s.data()), *e = p + v.s.size();
		while (p < e) {
			const unsigned char c = *p++;
			if (c == '"') out += "\\\"";
			else if (c == '\\') out += "\\\\";
			else if (c == '\n') out += "\\n";
			else if (c == '\r') out += "\\r";
			else if (c == '\t') out += "\\t";
			else if (c == '\b') out += "\\b";
			else if (c == '\f') out += "\\f";
			else if (c < 0x20 || c == 0x7F) { char b[8]; std::snprintf(b, sizeof b, c == 0x7F ? "%c" : "\\u%04x", c); out += b; }
			else if (c < 0x80) out += char(c);
			else {
				unsigned cp = 0;
				int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
				cp = c & (0x3F >> more);
				while (more-- && p < e) cp = (cp << 6) | (*p++ & 63);
				char b[16];
				if (cp >= 0x10000) {
					cp -= 0x10000;
					std::snprintf(b, sizeof b, "\\u%04x\\u%04x", 0xD800 + (cp >> 10), 0xDC00 + (cp & 0x3FF));
				} else std::snprintf(b, sizeof b, "\\u%04x", cp);
				out += b;
			}
		}
		out += '"';
		break;
	}
	case J::Arr:
		out += '[';
		for (size_t n = 0; n < v.a.size(); ++n) { if (n) out += ','; dump(v.a[n], out); }
		out += ']';
		break;
	case J::Obj:
		out += '{';
		for (size_t n = 0; n < v.o.size(); ++n) {
			if (n) out += ',';
			dump(J(v.o[n].first), out);
			out += ':';
			dump(v.o[n].second, out);
		}
		out += '}';
		break;
	}
}
inline std::string dumps(const J &v) { std::string s; dump(v, s); return s; }

// ---- TUI.json helpers (as compose_skin.py) -----------------------------------------------------------------------------------------
inline std::string bounds(int x, int y, int w, int h)
{
	char b[80];
	std::snprintf(b, sizeof b, "%d %d %d %d", x, y, w, h);
	return b;
}
inline J strs(const std::vector<std::string> &v) { J a = J::arr(); for (const auto &s : v) a.push(J(s)); return a; }

inline J entry(const std::string &name, const char *type, J data, const std::string &b, const std::vector<std::string> &ind = {})
{
	J bd = J::obj();
	bd.add("version", ind.empty() ? 1 : 2).add("acceptsHWFocus", "No").add("showWhenDataModelInvalid", "Show").add("whenVisible", "Always")
	    .add("boundsType", "Absolute").add("bounds", b);
	if (!ind.empty()) bd.add("additionalInvalidatingHandles", strs(ind));
	J cd = J::obj();
	cd.add("version", 1).add("name", name).add("type", type).add("data", std::move(data));
	J remap = J::obj();
	remap.add("version", 1).add("map", J::arr());
	J e = J::obj();
	e.add("version", 2).add("componentData", std::move(cd)).add("handle remapping", std::move(remap)).add("bounds", std::move(bd));
	return e;
}
inline J image(const std::string &name, const std::string &file, const std::string &b, const std::vector<std::string> &ind = {})
{
	J d = J::obj();
	d.add("version", 2).add("imageType", "Regular").add("colour", "0").add("image", file);
	return entry(name, "Image", std::move(d), b, ind);
}
inline J button(const std::string &name, const std::string &on, const std::string &off, const std::string &handle, const std::string &b,
                int bid, int n, const std::vector<std::string> &ind = {})
{
	J d = J::obj();
	d.add("version", 2).add("onImage", on).add("offImage", off).add("buttonId", bid).add("numButtonsInGroup", n).add("handleName", handle)
	    .add("gestureBehaviour", "Instant");
	return entry(name, "Button", std::move(d), b, ind);
}

// ---- the store and the picker ---------------------------------------------------------------------------------------------------------
struct Store {
	J s;
	std::string dir;
};

inline std::string readFile(const std::string &path)
{
	std::string out;
	FILE *f = std::fopen(path.c_str(), "rb");
	if (!f) throw std::runtime_error("cannot read " + path);
	char buf[1 << 16];
	size_t n;
	while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
	std::fclose(f);
	return out;
}
inline Store loadStore(const std::string &dir)
{
	Store st;
	st.dir = dir;
	st.s = Parser(readFile(dir + "/store.json")).parse();
	return st;
}

inline bool has(const std::vector<std::string> &v, const std::string &x)
{
	for (const auto &y : v)
		if (y == x) return true;
	return false;
}
inline int indexOf(const std::vector<std::string> &v, const std::string &x)
{
	for (size_t n = 0; n < v.size(); ++n)
		if (v[n] == x) return int(n);
	throw std::runtime_error("not in list: " + x);
}
inline std::vector<std::string> strList(const J &a)
{
	std::vector<std::string> v;
	for (const J &x : a.a) v.push_back(x.s);
	return v;
}

// The paged picker's widgets for the places `types` ("" for a free place): filters (all, each family, each type), pages of tiles.
inline std::vector<J> picker(const std::vector<std::string> &types, const J &S)
{
	const J &g = S.at("geom"), &im = S.at("images"), &P = S.at("handles"), &mods = S.at("modules");
	std::vector<std::string> installed;
	for (const auto &t : types)
		if (!t.empty()) installed.push_back(t);
	std::vector<std::string> opts = {"Empty"};
	opts.insert(opts.end(), types.begin(), types.end());
	// the menu: a single version shares its dual's tile if both are installed
	std::vector<std::string> menu = {"Empty"};
	for (const auto &t : installed) {
		const std::string &sh = mods.at(t).at("shown").s;
		if (sh == t || !has(installed, sh)) menu.push_back(t);
	}
	std::vector<std::string> families;
	for (const auto &t : installed) {
		const std::string &f = mods.at(t).at("family").s;
		if (!has(families, f)) families.push_back(f);
	}
	using Row = std::vector<std::pair<std::string, std::vector<std::string>>>;
	Row row1 = {{"ALL", menu}};
	for (const auto &f : families) {
		std::vector<std::string> items;
		for (const auto &t : menu)
			if (t != "Empty" && mods.at(t).at("family").s == f) items.push_back(t);
		row1.push_back({f, items});
	}
	Row row2;
	for (const J &c : S.at("categories").a) {
		std::vector<std::string> items;
		for (const auto &t : menu)
			if (t != "Empty" && has(strList(mods.at(t).at("categories")), c.s)) items.push_back(t);
		std::string up = c.s;
		for (char &ch : up) ch = char(std::toupper(static_cast<unsigned char>(ch)));
		if (!items.empty()) row2.push_back({up, items});
	}
	const int per = g.at("cols").num() * g.at("rows").num();
	struct Page { std::string name; std::vector<std::string> items; int i, n; };
	std::vector<Page> pages;
	std::map<std::string, int> first;
	for (const Row *row : {&row1, &row2})
		for (const auto &nm : *row) {
			const int n = (int(nm.second.size()) + per - 1) / per;
			first[nm.first] = int(pages.size());
			for (int i = 0; i < n; ++i) {
				std::vector<std::string> part(nm.second.begin() + i * per, nm.second.begin() + std::min<int>(int(nm.second.size()), (i + 1) * per));
				pages.push_back({nm.first, part, i, n});
			}
		}
	const int nv = S.at("views").num();
	if (int(pages.size()) >= nv) throw std::runtime_error("too many picker pages");
	const int pw = g.at("pw").num(), ph = g.at("ph").num(), px0 = g.at("px0").num(), py0 = g.at("py0").num(), sw = g.at("sw").num(),
	          sh = g.at("sh").num(), tw = g.at("tw").num(), th = g.at("th").num(), gap = g.at("gap").num(), top = g.at("top").num(),
	          cols = g.at("cols").num();
	const int group = int(types.size()) + 2;
	const std::vector<std::string> singles = strList(S.at("singles"));
	auto tiles = [&](const std::string &name, int x, int y, const std::vector<std::string> &ind, const std::string &key) {
		std::vector<J> out;
		if (has(singles, name) && has(opts, name + "S")) {
			out.push_back(image("pick " + key + " " + name, im.at("plate").at(name).s, bounds(x, y, tw, th), ind));
			int m = 0;
			for (const std::string &t : {name, name + "S"}) {
				const J &pr = im.at("sub").at(t);
				out.push_back(button("pick " + key + " " + t, pr.at(0).s, pr.at(1).s, P.at("pk_pick").s,
				                     bounds(x + 6 + m * (sw + 2), y + th - sh - 6, sw, sh), indexOf(opts, t) + 1, group, ind));
				++m;
			}
			return out;
		}
		const J &pr = im.at("tile").at(name);
		out.push_back(button("pick " + key + " " + name, pr.at(0).s, pr.at(1).s, P.at("pk_pick").s, bounds(x, y, tw, th),
		                     indexOf(opts, name) + 1, group, ind));
		return out;
	};
	// the series chips: all of them if they fit the row; else ALL, then a run of them between < and >, which go to the next run's first series
	const int slots = (pw - 40 + 4) / (sw + 4), nf = int(families.size()), run = int(row1.size()) <= slots ? nf : slots - 3;
	using Chips = std::vector<std::pair<std::string, std::string>>; // (chip name, the filter it sets)
	auto chipsOf = [&](int r, const std::string &name) {
		Chips c;
		if (r || run == nf) {
			for (const auto &other : r ? row2 : row1) c.push_back({other.first, other.first});
			return c;
		}
		const int at = has(families, name) ? indexOf(families, name) / run * run : 0;
		c.push_back({"ALL", "ALL"});
		if (at) c.push_back({"<", families[size_t(at - run)]});
		for (int f = at; f < std::min(nf, at + run); ++f) c.push_back({families[size_t(f)], families[size_t(f)]});
		if (at + run < nf) c.push_back({">", families[size_t(at + run)]});
		return c;
	};
	std::vector<J> out;
	const std::string &view = P.at("pk_view").s;
	for (size_t v = 0; v < pages.size(); ++v) {
		const Page &pg = pages[v];
		const std::vector<std::string> ind = {"IndexedEnabling/" + std::to_string(v + 1) + "/" + std::to_string(nv) + "/" + view};
		out.push_back(image("picker page " + std::to_string(v), im.at("panel").s, bounds(px0, py0, pw, ph), ind));
		for (int r = 0; r < 2; ++r) {
			int x = px0 + 20;
			for (const auto &other : chipsOf(r, pg.name)) {
				const std::string box = bounds(x, py0 + 58 + r * (sh + 6), sw, sh);
				const std::string picture = other.first == "<" ? im.at("less").at(1).s : other.first == ">" ? im.at("more").at(1).s
				                            : im.at("chip").at(other.first).at(other.first == pg.name ? 0 : 1).s;
				out.push_back(image("chip " + std::to_string(v) + " " + other.first, picture, box, ind));
				out.push_back(button("filter " + std::to_string(v) + " " + other.first, im.at("clear").s, im.at("clear").s, view, box,
				                     first[other.second] + 1, nv, ind));
				x += sw + 4;
			}
		}
		for (size_t m = 0; m < pg.items.size(); ++m) {
			const int x = px0 + 12 + gap + int(m % size_t(cols)) * (tw + gap), y = py0 + top + int(m / size_t(cols)) * (th + gap);
			for (J &w : tiles(pg.items[m], x, y, ind, "page " + std::to_string(v))) out.push_back(std::move(w));
		}
		const int yb = py0 + ph - 54;
		const std::string vs = std::to_string(v);
		if (pg.i)
			out.push_back(button("pk prev " + vs, im.at("prev").at(0).s, im.at("prev").at(1).s, view, bounds(px0 + 20, yb, sw, sh), int(v), nv, ind));
		if (pg.i < pg.n - 1)
			out.push_back(button("pk next " + vs, im.at("next").at(0).s, im.at("next").at(1).s, view, bounds(px0 + pw - 20 - sw, yb, sw, sh),
			                     int(v) + 2, nv, ind));
		out.push_back(button("pick close " + vs, im.at("x").at(0).s, im.at("x").at(1).s, view, bounds(px0 + pw - 104, py0 + 9, 60, 40), 0, nv, ind));
	}
	return out;
}

// ---- putting it together ---------------------------------------------------------------------------------------------------------------
inline void replaceOnce(std::string &txt, const std::string &from, const std::string &to)
{
	const size_t at = txt.find(from);
	if (at != std::string::npos) txt.replace(at, from.size(), to);
}
inline void replaceAll(std::string &txt, const std::string &from, const std::string &to)
{
	for (size_t at = txt.find(from); at != std::string::npos; at = txt.find(from, at + to.size())) txt.replace(at, from.size(), to);
}
inline std::string join(const std::vector<std::string> &v, const char *sep)
{
	std::string s;
	for (size_t n = 0; n < v.size(); ++n) { if (n) s += sep; s += v[n]; }
	return s;
}
// The marker `key` in a list in txt, replaced by the pieces, with the commas right however many there are.
inline void put(std::string &txt, const std::string &key, const std::vector<std::string> &pieces)
{
	J m = J::obj();
	m.add("@@", key);
	const std::string mk = dumps(m);
	if (txt.find(mk + ",") != std::string::npos) {
		std::string rep;
		for (const auto &p : pieces) rep += p + ",";
		replaceOnce(txt, mk + ",", rep);
		return;
	}
	if (txt.find("," + mk) != std::string::npos) {
		std::string rep;
		for (const auto &p : pieces) rep += "," + p;
		replaceOnce(txt, "," + mk, rep);
		return;
	}
	if (txt.find(mk) == std::string::npos) throw std::runtime_error("no marker " + key);
	replaceOnce(txt, mk, join(pieces, ","));
}

// The places' module types for a set of ids (in the order given; all of the store's when empty), padded with "".
inline std::vector<std::string> places(const J &S, const std::vector<std::string> &ids)
{
	std::vector<std::string> types;
	if (ids.empty()) {
		for (const J &t : S.at("order").a) types.push_back(t.s);
	} else {
		for (const auto &id : ids) {
			bool found = false;
			for (const auto &kv : S.at("modules").o)
				if (kv.second.at("id").s == id) { types.push_back(kv.first); found = true; break; }
			if (!found) throw std::runtime_error("no module " + id);
		}
	}
	if (int(types.size()) > S.at("places").num()) throw std::runtime_error("more modules than places");
	types.resize(size_t(S.at("places").num()));
	return types;
}

// TUI.json's text for the places `types`.
inline std::string compose(const J &S, const std::vector<std::string> &types)
{
	std::string txt = S.at("template").s;
	for (const char *layer : {"art", "lamp", "jack", "ctl", "focus", "dim"})
		for (int k = 0; k < S.at("cols").num(); ++k) {
			std::vector<std::string> pieces;
			for (size_t ti = 0; ti < types.size(); ++ti) {
				if (types[ti].empty()) continue;
				std::string piece = S.at("frags").at(types[ti]).at(layer).at(size_t(k)).s;
				if (piece.empty()) continue;
				const std::string from = "{TI}", to = std::to_string(ti + 1);
				for (size_t at = piece.find(from); at != std::string::npos; at = piece.find(from, at + to.size())) piece.replace(at, from.size(), to);
				pieces.push_back(piece);
			}
			put(txt, layer + std::to_string(k), pieces);
		}
	if (S.has("thumbs")) { // the Modules page's card pictures: one for every module there is, picked by its position in the list
		std::vector<std::string> thumbs;
		const J &order = S.at("order");
		for (size_t k = 0; k < order.size(); ++k) {
			std::string piece = S.at("thumbs").at(order.at(k).s).s;
			const std::string from = "{TI}", to = std::to_string(k + 1);
			for (size_t at = piece.find(from); at != std::string::npos; at = piece.find(from, at + to.size())) piece.replace(at, from.size(), to);
			thumbs.push_back(piece);
		}
		put(txt, "thumbs", thumbs);
	}
	std::vector<std::string> pk;
	for (const J &w : picker(types, S.at("picker"))) pk.push_back(dumps(w));
	put(txt, "picker", pk);
	std::vector<std::string> slot = {"Empty"};
	for (size_t n = 0; n < types.size(); ++n) slot.push_back(types[n].empty() ? "-" + std::to_string(n + 1) : types[n]);
	slot.push_back("Missing");
	std::vector<std::string> view = slot;
	if (S.at("whole_wide").b) view.push_back("Gap");
	view.push_back("Covered");
	replaceAll(txt, "\"@@SLOTMENU\"", dumps(strs(slot)));
	replaceAll(txt, "\"@@VIEWMENU\"", dumps(strs(view)));
	return txt;
}

// ---- cells.png: the rack bar's frames (an uncompressed PNG: stored deflate blocks) ------------------------------------------
inline uint32_t crc32(const uint8_t *p, size_t n, uint32_t crc = 0)
{
	static uint32_t table[256];
	static bool made = false;
	if (!made) {
		for (uint32_t i = 0; i < 256; ++i) {
			uint32_t c = i;
			for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
			table[i] = c;
		}
		made = true;
	}
	crc = ~crc;
	for (size_t i = 0; i < n; ++i) crc = table[(crc ^ p[i]) & 255] ^ (crc >> 8);
	return ~crc;
}
inline void be32(std::string &s, uint32_t v) { for (int k = 3; k >= 0; --k) s += char((v >> (8 * k)) & 255); }
inline void chunk(std::string &png, const char *type, const std::string &data)
{
	be32(png, uint32_t(data.size()));
	std::string body = std::string(type, 4) + data;
	png += body;
	be32(png, crc32(reinterpret_cast<const uint8_t *>(body.data()), body.size()));
}
inline std::string pngRgba(int w, int h, const std::string &rgba)
{
	std::string raw;
	raw.reserve(size_t(h) * (size_t(w) * 4 + 1));
	for (int y = 0; y < h; ++y) {
		raw += '\0';
		raw.append(rgba, size_t(y) * size_t(w) * 4, size_t(w) * 4);
	}
	std::string z = "\x78\x01";
	for (size_t at = 0; at < raw.size() || raw.empty();) {
		const size_t n = std::min<size_t>(65535, raw.size() - at);
		const bool last = at + n >= raw.size();
		z += char(last ? 1 : 0);
		z += char(n & 255); z += char(n >> 8); z += char(~n & 255); z += char((~n >> 8) & 255);
		z.append(raw, at, n);
		at += n;
		if (last) break;
	}
	uint32_t a = 1, b = 0;
	for (unsigned char c : raw) { a = (a + c) % 65521; b = (b + a) % 65521; }
	be32(z, (b << 16) | a);
	std::string png = "\x89PNG\r\n\x1a\n";
	std::string ihdr;
	be32(ihdr, uint32_t(w)); be32(ihdr, uint32_t(h));
	ihdr += char(8); ihdr += char(6); ihdr += char(0); ihdr += char(0); ihdr += char(0);
	chunk(png, "IHDR", ihdr);
	chunk(png, "IDAT", z);
	chunk(png, "IEND", "");
	return png;
}
// The rack bar's film strip: two frames (off screen, on screen) each for empty, the places, missing.
inline std::string cellsPng(const Store &st, const std::vector<std::string> &types)
{
	const int w = st.s.at("cell").at(0).num(), h = st.s.at("cell").at(1).num();
	std::string strip;
	std::vector<std::string> names = {""};
	names.insert(names.end(), types.begin(), types.end());
	names.push_back("?");
	for (const auto &n : names) {
		const std::string raw = readFile(st.dir + "/cells/" + st.s.at("cells").at(n).s + ".rgba");
		if (raw.size() != size_t(w) * size_t(2 * h) * 4) throw std::runtime_error("cell frame size: " + n);
		strip += raw;
	}
	return pngRgba(w, h * int(names.size()) * 2, strip);
}

// ---- writing it: x.new, then rename, TUI.json last -----------------------------------------------------------------------------------
inline void writeAtomic(const std::string &path, const std::string &data)
{
	const std::string tmp = path + ".new";
	FILE *f = std::fopen(tmp.c_str(), "wb");
	if (!f) throw std::runtime_error("cannot write " + tmp);
	const bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
	std::fclose(f);
	if (!ok || std::rename(tmp.c_str(), path.c_str()) != 0) { std::remove(tmp.c_str()); throw std::runtime_error("cannot write " + path); }
}
// Composes the skin for the installed ids into `skinDir` (the plugin's "Plugin Skins" folder); rackset.txt goes beside it in its parent.
inline int write(const Store &st, const std::vector<std::string> &ids, const std::string &skinDir, const std::string &rackset)
{
	const std::vector<std::string> types = places(st.s, ids);
	const std::string tui = compose(st.s, types), cells = cellsPng(st, types);
	std::string set;
	int count = 0;
	for (const auto &t : types)
		if (!t.empty()) { set += st.s.at("modules").at(t).at("id").s + "\n"; ++count; }
	writeAtomic(skinDir + "/cells.png", cells);
	writeAtomic(rackset, set);
	writeAtomic(skinDir + "/TUI.json", tui); // last: MPC reads the skin from it
	return count;
}

} // namespace skin
