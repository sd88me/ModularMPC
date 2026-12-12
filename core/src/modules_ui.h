// The MODULES tab's logic (the skin side is core/tools/modules_page.py): filters, pages, the selected module, the queue and its apply,
// and the texts the page's labels show. A model: it knows nothing of the plugin's parameters; the plugin feeds it taps and reads
// text() and the small integers (frames, selection, bar) after takeChanged().
//   Owned by the plugin's worker thread; text() and the getters are safe from any thread.
#pragma once

#include <sys/statvfs.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <sys/stat.h>

#include "module_manager.h"

namespace cm {

class ModulesUi {
public:
	static constexpr int kRows = 7, kFam = 9, kFam0 = 5, kType = 9, kShow = 5, kList = 20;
	enum Text { kAllow, kNote, kApplyTxt, kActTxt, kPage, kTitle, kTitle2, kSub, kText0, kText1, kText2, kText3, kCtl, kIn, kOut, kRack, kCost, kState, kTexts };
	static constexpr size_t kMaxText = 31;   // the SDK passes the host at most 31 characters of a parameter's display string
	enum Button { kPrev, kNext, kAct, kApply, kClear, kButtons };
	enum Show { kAll, kInstalled, kAvailable, kInRack, kQueued };

	std::function<int(const std::string &id)> inRack;   // how many of this module the rack holds
	std::function<std::map<std::string, std::string>()> refused; // packs that did not load, and why (cm::Packs::refused)
	std::function<void()> loadNew;                       // loads what a download brought (the plugin's packs)
	std::function<void(const std::string &)> say;        // the plugin's log

	void init(const std::string &folder)
	{
		m_folder = folder;
		m_mgr = std::make_unique<mm::Manager>(folder);
		m_dl.init(folder);
		m_mgr->setCatalog(m_dl.packs());
		m_mgr->load();
		m_loaded = m_mgr->loaded();
		if (!m_loaded) m_note = "Module store not found";
		refresh();
	}

	// ---- the page's inputs (worker thread) ------------------------------------------------------------------------------------
	void pickRow(int row) // 1..kRows on this page; 0: nothing
	{
		if (row >= 1 && row <= int(m_page_ids.size())) { m_selected = m_page_ids[size_t(row - 1)]; look(); }
		m_listPage = 0;
		refresh();
	}
	// the full list over the detail pane: 0 closed, 1 controls, 2 inputs, 3 outputs; more() turns its page
	void setList(int v) { m_listKind = std::clamp(v, 0, 3); m_listPage = 0; refresh(); }
	void more() { ++m_listPage; refresh(); }
	int listKind() const { return m_listKind; }
	void setShow(int v) { m_show = std::clamp(v, 0, kShow - 1); m_pageNo = 0; if (m_show == kAvailable) look(); refresh(); }
	void setFamily(int row) // a row of the series list: 0 All, then this page's series (kFam: no row, nothing to do)
	{
		if (row < 0 || row >= kFam) return;
		m_fam = row ? m_famPage * (kFam - 1) + row : 0;
		m_pageNo = 0;
		refresh();
	}
	void familyPage(int by) { m_famPage += by; refresh(); } // the series list's Prev / Next: the filter stays
	void setType(int v) { m_type = std::clamp(v, 0, kType - 1); m_pageNo = 0; refresh(); }
	// call often: takes in what the downloader has done
	void tick()
	{
		if (!m_loaded || m_dl.generation() == m_dlSeen) return;
		m_dlSeen = m_dl.generation();
		switch (m_dl.state()) {
		case dl::Downloader::kDone: {
			const std::string pack = m_dl.current();
			if (loadNew) loadNew();
			m_mgr->load();
			int here = 0, queued = 0;
			for (const dl::Pack &p : m_dl.packs())
				if (p.pack == pack)
					for (const dl::Remote &r : p.modules) {
						for (const mm::Module &m : m_mgr->modules()) here += m.id == r.id && !m.remote();
						queued += m_mgr->queueInstall(r.id);
					}
			m_note = !here ? "Downloaded but not accepted" : queued < here ? "Downloaded; not all will fit" : "Downloaded: tap Apply";
			if (say) say("download " + pack + ": " + std::to_string(here) + " module(s)");
			m_dl.acknowledge();
			break;
		}
		case dl::Downloader::kFailed:
			// a look in the background that failed is said only to someone looking for downloads
			m_note = m_dl.current().empty() && m_show != kAvailable ? std::string() : m_dl.message();
			if (say) say("download: " + m_dl.message());
			m_dl.acknowledge();
			break;
		case dl::Downloader::kIdle:
			m_mgr->setCatalog(m_dl.packs());
			m_mgr->load();
			if (m_note == kLookingNote) m_note.clear();
			break;
		default: break;
		}
		refresh();
	}
	const dl::Downloader &downloads() const { return m_dl; }

	void button(int b)
	{
		if (!m_loaded) return;
		look();
		switch (b) {
		case kPrev: if (m_pageNo > 0) --m_pageNo; break;
		case kNext: ++m_pageNo; break;
		case kAct: act(); break;
		case kApply: apply(); break;
		case kClear: m_mgr->clearQueue(); m_note.clear(); break;
		}
		refresh();
	}

	// ---- the page's outputs ------------------------------------------------------------------------------------------------------
	std::string text(int kind, int index = 0) const
	{
		std::lock_guard<std::mutex> l(m_mu);
		switch (kind) {
		case 0: return m_t[size_t(index)];
		case 1: return m_name[size_t(index)];
		case 2: return m_meta[size_t(index)];
		case 3: return m_fname[size_t(index)];
		case 4: return m_fcnt[size_t(index)];
		case 6: return m_l[size_t(index)];
		case 7: return m_lpage;
		default: return m_tcnt[size_t(index)];
		}
	}
	bool takeChanged() { return m_changed.exchange(false); }
	int selRow() const { return m_selRow; }
	int state(int row) const { return m_state[size_t(row)]; }
	int typeColour(int row) const { return m_tcol[size_t(row)]; }
	int famColour(int i) const { return m_fcol[size_t(i)]; }
	int famRow() const { return m_famRow; }          // the lit row of the series list; kFam: the chosen series is on another page
	int famMany() const { return m_famMany; }        // more series than a page holds
	int filterOn(int tab) const { return (tab ? m_type : m_fam) > 0; }
	std::string famPageText() const { std::lock_guard<std::mutex> l(m_mu); return m_fpage; }
	int bar() const { return m_bar; }
	int thumb() const { return m_thumb; }
	int pending() const { return m_pending; }
	const mm::Manager *manager() const { return m_mgr.get(); }

	// the rack changed (modules added or removed): the "in my rack" counts
	void rackChanged() { refresh(); }

private:
	static constexpr const char *kTypes[8] = {"oscillators", "filters", "amplifiers", "envelopes", "modulators", "utilities", "sequencers", "effects"};
	static constexpr const char *kLookingNote = "Looking for new modules...";
	std::string m_folder;
	std::unique_ptr<mm::Manager> m_mgr;
	dl::Downloader m_dl;
	int m_dlSeen = 0;
	bool m_looked = false;
	void look() // the catalog is asked for once, when the page is first used
	{
		if (m_looked || !m_loaded) return;
		m_looked = true;
		m_dl.look();
		if (m_dl.busy()) m_note = kLookingNote;
	}
	bool m_loaded = false;
	int m_show = 0, m_fam = 0, m_type = 0, m_pageNo = 0, m_selRow = 0, m_famPage = 0, m_famRow = 0, m_famMany = 0, m_bar = 0, m_thumb = 0, m_pending = 0;
	std::string m_selected, m_note;
	std::vector<std::string> m_page_ids;
	std::vector<mm::Module> m_mods, m_bad; // m_bad: a row for each pack that did not load (id "pack:<name>", why in `sentence`)
	bool m_nothing = false;                // the filters match nothing: no module to act on
	std::string m_t[kTexts], m_name[kRows], m_meta[kRows], m_fname[kFam], m_fcnt[kFam], m_tcnt[kType];
	int m_state[kRows] = {}, m_tcol[kRows] = {}, m_fcol[kFam] = {};
	int m_listKind = 0, m_listPage = 0;
	std::string m_fpage;
	std::string m_l[kList], m_lpage;
	mutable std::mutex m_mu;
	std::atomic<bool> m_changed{false};

	// the frame of the series' colour dot (core/tools/modules_page.py SERIES_COLOURS, from 1)
	static int seriesColour(const std::string &series)
	{
		return series == "SYS-100M" ? 1 : series == "BASICS" ? 2 : series == "900 Series" ? 3 : 4;
	}
	static std::string sentenceCase(const std::string &s)
	{
		std::string out, word;
		bool first = true;
		auto flush = [&] {
			if (word.empty()) return;
			bool allCaps = true, anyLetter = false;
			for (char c : word) if (std::isalpha(static_cast<unsigned char>(c))) { anyLetter = true; allCaps = allCaps && std::isupper(static_cast<unsigned char>(c)); }
			std::string w = word;
			bool keep = anyLetter && allCaps && w.size() > 1;
			if (!keep) {
				for (char &c : w) c = char(std::tolower(static_cast<unsigned char>(c)));
				if (first) w[0] = char(std::toupper(static_cast<unsigned char>(w[0])));   // sentence case: only the first word; acronyms (all capitals) stay
			}
			if (!out.empty() && out.back() != ' ') out += ' ';
			out += w;
			word.clear();
			first = false;
		};
		for (char c : s) {
			if (c == ' ') flush();
			else word += c;
		}
		flush();
		return out;
	}
	// The common abbreviations, where they match, so a name fits the page (the store keeps the full words for the manual and the website).
	static std::string abbreviate(std::string s)
	{
		static const char *pairs[][2] = {
		    {"voltage controlled oscillator, filter and amplifier", "VCO, VCF and VCA"},
		    {"voltage controlled low pass filter", "low pass VCF"}, {"voltage controlled high pass filter", "high pass VCF"},
		    {"voltage controlled oscillator", "VCO"}, {"voltage controlled filter", "VCF"}, {"voltage controlled amplifier", "VCA"},
		    {"low frequency oscillator", "LFO"}, {"control voltage", "CV"}, {"sample and hold", "S&H"}, {"equalizer", "EQ"}, {"polyphonic", "poly"}};
		std::string low = s;
		for (char &c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
		for (const auto &p : pairs)
			for (size_t at = low.find(p[0]); at != std::string::npos; at = low.find(p[0], at)) {
				low.replace(at, std::strlen(p[0]), p[1]);
				s.replace(at, std::strlen(p[0]), p[1]); // (the same place in the original, so MIDI stays MIDI)
				at += std::strlen(p[1]);
			}
		return s;
	}
	// A control's or jack's name in the list: the card's capitals as sentence case, acronyms and single letters (halves A, B) kept
	static std::string listName(const std::string &s)
	{
		static const char *keep[] = {"VCO", "VCF", "VCA", "LFO", "CV", "EQ", "HPF", "LPF", "FM", "MIDI", "ADSR", "PW", "PWM", "MPC", "DC", "AC", "S&H"};
		std::string out, word;
		auto flush = [&] {
			if (word.empty()) return;
			bool as = word.size() == 1;
			for (const char *k : keep) as = as || word == k;
			if (!as) for (char &c : word) c = char(std::tolower(static_cast<unsigned char>(c)));
			if (!out.empty()) out += ' ';
			out += word;
			word.clear();
		};
		for (char c : s) {
			if (c == ' ') flush();
			else word += c;
		}
		flush();
		return capital(out);
	}
	static std::string capital(std::string s) { if (!s.empty()) s[0] = char(std::toupper(static_cast<unsigned char>(s[0]))); return s; }
	static std::string fit(const std::string &s, size_t n = kMaxText) // cut at a word if there is one near the end
	{
		if (s.size() <= n) return s;
		std::string cut = s.substr(0, n - 3);
		const size_t sp = cut.rfind(' ');
		if (sp != std::string::npos && sp > n / 2) cut.resize(sp);
		return cut + "...";
	}
	static std::string units(double u, bool wide = false)
	{
		char b[32];
		if (u == int(u)) std::snprintf(b, sizeof b, wide ? "%d unit%s wide" : "%d u", int(u), wide && u != 1 ? "s" : "");
		else std::snprintf(b, sizeof b, wide ? "%.1f units wide" : "%.1f u", u);
		return b;
	}
	static std::vector<std::string> wrap(const std::string &s, size_t width, size_t lines)
	{
		std::vector<std::string> out;
		size_t at = 0;
		while (at < s.size() && out.size() < lines) {
			size_t end = std::min(s.size(), at + width);
			if (end < s.size()) {
				const size_t sp = s.rfind(' ', end);
				if (sp != std::string::npos && sp > at) end = sp;
			}
			out.push_back(s.substr(at, end - at));
			at = end;
			while (at < s.size() && s[at] == ' ') ++at;
		}
		out.resize(lines);
		return out;
	}
	static std::string list(const std::vector<std::string> &v, size_t width)
	{
		if (v.empty()) return "none";
		std::string out = std::to_string(v.size()) + ": ";
		for (size_t i = 0; i < v.size(); ++i) {
			std::string n = v[i];
			for (char &c : n) c = char(std::tolower(static_cast<unsigned char>(c)));
			if (out.size() + n.size() + 5 > width) { out += "..."; break; }
			out += (i ? ", " : "") + n;
		}
		return out;
	}
	int rackCount(const mm::Module &m) const { return inRack ? inRack(m.id) : 0; }
	std::string typeName(const mm::Module &m) const { return m.categories.empty() ? "" : capital(m.categories[0]); }
	static int typeIndex(const std::string &c) { for (int i = 0; i < 8; ++i) if (c == kTypes[i]) return i; return -1; }
	std::string cardKb(const mm::Module &m) const
	{
		std::string slug;
		for (char c : m.type) if (c != '-' && c != ' ') slug += char(std::tolower(static_cast<unsigned char>(c)));
		struct stat st {};
		if (::stat((m_folder + "/Plugin Skins/card_" + slug + ".png").c_str(), &st) != 0) return "-";
		char b[32];
		std::snprintf(b, sizeof b, "picture %d KB", int((st.st_size + 512) / 1024));
		return b;
	}

	const mm::Module *find(const std::string &id) const
	{
		for (const std::vector<mm::Module> *v : {&m_mods, &m_bad})
			for (const mm::Module &m : *v) if (m.id == id) return &m;
		return nullptr;
	}
	static bool badRow(const mm::Module &m) { return m.id.compare(0, 5, "pack:") == 0; }

	void act()
	{
		const mm::Module *m = m_nothing ? nullptr : find(m_selected);
		if (!m || (badRow(*m) && !m->remote())) return;
		if (m->remote()) {
			if (m_dl.busy()) return;
			m_dl.download(m->pack);
			m_note = "Downloading " + m->family + "...";
			return;
		}
		if (m->installed) { if (m->queued) m_mgr->queueInstall(m->id); else m_mgr->queueRemove(m->id); }
		else if (m->queued) m_mgr->queueRemove(m->id);
		else if (!m_mgr->queueInstall(m->id)) { m_note = "No room: " + std::to_string(m_mgr->limit()) + " types installed"; return; }
		m_note.clear();
	}
	// How full the RAM disk is where MPC keeps its decoded skin images (0..1; -1: this system has none). Every add of a plugin to a track
	// decodes its skin there and nothing frees it until MPC restarts: a re-skin and a re-add on a full one froze a Live III (2026-12-07).
	std::function<double()> ramUse = [] {
		struct statvfs v {};
		if (::statvfs("/var/volatile", &v) != 0 || v.f_blocks == 0) return -1.0;
		return 1.0 - double(v.f_bavail) / double(v.f_blocks);
	};
	void apply()
	{
		if (m_mgr->pending() == 0) return;
		const double use = ramUse ? ramUse() : -1.0;
		if (use >= 0.85) { m_note = "RAM nearly full: restart MPC"; return; }   // (nothing is changed)
		if (m_mgr->apply()) m_note = use >= 0.5 ? "Re-add it. Restart MPC soon" : "Re-add the plugin on its track";
		else m_note = "Could not apply the changes";
	}

	bool shown(const mm::Module &m, const std::vector<std::string> &fams) const
	{
		switch (m_show) {
		case kInstalled: if (!m.installed) return false; break;
		case kAvailable: if (m.installed) return false; break;
		case kInRack: if (!m.installed || rackCount(m) == 0) return false; break;
		case kQueued: if (!m.queued) return false; break;
		}
		if (m_fam > 0 && (m_fam - 1 >= int(fams.size()) || m.family != fams[size_t(m_fam - 1)])) return false;
		if (m_type > 0 && std::find(m.categories.begin(), m.categories.end(), kTypes[m_type - 1]) == m.categories.end()) return false;
		return true;
	}

	void refresh()
	{
		std::lock_guard<std::mutex> l(m_mu);
		std::string t[kTexts];
		if (!m_loaded) {
			t[kNote] = m_note;
			for (int i = 0; i < kTexts; ++i) m_t[i] = t[i];
			signal();
			return;
		}
		m_mods = m_mgr->modules();
		std::vector<std::string> fams;
		for (const mm::Module &m : m_mods) if (std::find(fams.begin(), fams.end(), m.family) == fams.end()) fams.push_back(m.family);
		// a pack that did not load gets a row of its own at the top, while no filter would hide it
		m_bad.clear();
		if (refused)
			for (const auto &kv : refused()) {
				mm::Module b;
				b.id = "pack:" + kv.first;
				b.type = b.family = kv.first;
				b.sentence = kv.second;
				for (const mm::Module &m : m_mods)
					if (m.pack == kv.first) { b.pack = m.pack; b.packSize = m.packSize; } // (the site has a build for this plugin)
				m_bad.push_back(b);
			}
		std::vector<const mm::Module *> view;
		if (m_fam == 0 && m_type == 0)
			for (const mm::Module &b : m_bad)
				if (m_show == kAll || (m_show == kAvailable && b.remote())) view.push_back(&b);
		for (const mm::Module &m : m_mods) if (shown(m, fams)) view.push_back(&m);
		const int pages = std::max(1, (int(view.size()) + kRows - 1) / kRows);
		m_pageNo = std::clamp(m_pageNo, 0, pages - 1);
		if (!find(m_selected) || std::none_of(view.begin(), view.end(), [&](const mm::Module *m) { return m->id == m_selected; }))
			if (!view.empty()) m_selected = view[size_t(m_pageNo * kRows)]->id;
		m_page_ids.clear();
		m_selRow = 0;
		for (int r = 0; r < kRows; ++r) {
			const size_t k = size_t(m_pageNo * kRows + r);
			if (k >= view.size()) { m_name[r].clear(); m_meta[r].clear(); m_state[r] = 0; m_tcol[r] = 0; continue; }
			const mm::Module &m = *view[k];
			m_page_ids.push_back(m.id);
			if (m.id == m_selected) m_selRow = r + 1;
			if (badRow(m)) { m_name[r] = fit(m.type); m_meta[r] = "Pack not loaded"; m_state[r] = 0; m_tcol[r] = 0; continue; }
			m_name[r] = fit(m.type + " - " + sentenceCase(abbreviate(m.name.empty() ? m.type : m.name)));
			m_meta[r] = m.family + " / " + typeName(m) + " / " + units(m.units);
			m_state[r] = m.installed ? (m.queued ? 3 : 1) : (m.queued ? 2 : 0);
			const int ti = m.categories.empty() ? -1 : typeIndex(m.categories[0]);
			m_tcol[r] = ti < 0 ? 0 : ti + 1;
		}
		// the filter panel's counts
		for (int i = 0; i < kFam; ++i) { m_fname[i].clear(); m_fcnt[i].clear(); m_fcol[i] = 0; }
		m_fname[0] = "All series";
		m_fcnt[0] = std::to_string(m_mods.size());
		const int per = kFam - 1, famPages = std::max(1, (int(fams.size()) + per - 1) / per);
		m_famPage = std::clamp(m_famPage, 0, famPages - 1);
		for (int r = 1; r < kFam; ++r) {
			const size_t f = size_t(m_famPage * per + r - 1);
			if (f >= fams.size()) break;
			m_fname[r] = fams[f];
			m_fcnt[r] = std::to_string(std::count_if(m_mods.begin(), m_mods.end(), [&](const mm::Module &m) { return m.family == fams[f]; }));
			m_fcol[r] = seriesColour(fams[f]);
		}
		m_famRow = m_fam == 0 ? 0 : (m_fam - 1) / per == m_famPage ? (m_fam - 1) % per + 1 : kFam;
		m_famMany = famPages > 1;
		m_fpage = famPages > 1 ? std::to_string(m_famPage + 1) + " / " + std::to_string(famPages) : std::string();
		m_tcnt[0] = std::to_string(m_mods.size());
		for (int i = 0; i < 8; ++i)
			m_tcnt[i + 1] = std::to_string(std::count_if(m_mods.begin(), m_mods.end(), [&](const mm::Module &m) {
				return std::find(m.categories.begin(), m.categories.end(), kTypes[i]) != m.categories.end(); }));
		// the header
		const int after = m_mgr->afterCount(), left = m_mgr->limit() - after, pend = m_mgr->pending();
		t[kAllow] = std::to_string(after) + " of " + std::to_string(m_mgr->limit()) + " types - " + (left >= 0 ? std::to_string(left) + " free" : std::to_string(-left) + " over");
		m_bar = std::clamp(after, 0, m_mgr->limit());
		t[kNote] = !m_note.empty() ? m_note : pend ? std::to_string(pend) + (pend == 1 ? " change waiting" : " changes waiting")
		           : m_bad.empty() ? std::string() : std::to_string(m_bad.size()) + (m_bad.size() == 1 ? " pack not loaded" : " packs not loaded");
		t[kApplyTxt] = pend ? "Apply and re-skin   (" + std::to_string(pend) + ")" : "Apply and re-skin";
		m_pending = pend ? 1 : 0;
		t[kPage] = std::to_string(m_pageNo + 1) + " / " + std::to_string(pages);
		// the detail pane
		m_nothing = view.empty();
		const mm::Module *sel = m_nothing ? nullptr : find(m_selected);
		m_thumb = 0;
		if (m_nothing) {
			t[kTitle] = "Nothing matches";
			t[kText0] = "No module fits these filters.";
		} else if (sel && badRow(*sel)) {
			t[kTitle] = fit(sel->type);
			t[kSub] = "Pack not loaded";
			const auto why = wrap(sel->sentence + (sel->remote() ? " Download it again." : ""), 30, 4);
			t[kText0] = why[0]; t[kText1] = why[1]; t[kText2] = why[2]; t[kText3] = why[3];
			t[kState] = "Not loaded";
			if (sel->remote()) t[kActTxt] = m_dl.state() == dl::Downloader::kDownloading && m_dl.current() == sel->pack ? "Wait" : "Download";
			sel = nullptr; // (nothing more to say, and no lists)
		} else if (sel) {
			m_thumb = sel->picture;
			const auto title = wrap(sel->type + " - " + sentenceCase(abbreviate(sel->name.empty() ? sel->type : sel->name)), 30, 2);
			t[kTitle] = title[0];
			t[kTitle2] = title[1];
			t[kSub] = fit(sel->family + " / " + typeName(*sel));
			const auto txt = wrap(sel->sentence, 31, 4);
			t[kText0] = txt[0]; t[kText1] = txt[1]; t[kText2] = txt[2]; t[kText3] = txt[3];
			t[kCtl] = list(sel->controls, kMaxText);
			t[kIn] = list(sel->inputs, kMaxText);
			t[kOut] = list(sel->outputs, kMaxText);
			const int n = rackCount(*sel);
			t[kRack] = n ? std::to_string(n) + " in the rack" : "none in the rack";
			char mb[32];
			std::snprintf(mb, sizeof mb, "%.1f MB download", double(sel->packSize) / 1048576.0);
			t[kCost] = fit(units(sel->units, true) + ", " + (sel->remote() ? std::string(mb) : cardKb(*sel)));
			t[kState] = sel->installed ? (sel->queued ? "Installed, to be removed" : "Installed") : (sel->queued ? "To be installed" : "Not installed");
			t[kActTxt] = sel->installed ? (sel->queued ? "Keep" : "Remove") : (sel->queued ? "Cancel" : "Install");
			if (sel->remote()) {
				const bool coming = m_dl.state() == dl::Downloader::kDownloading && m_dl.current() == sel->pack;
				t[kState] = coming ? "Downloading..." : "Not downloaded";
				t[kActTxt] = coming ? "Wait" : "Download";
			}
		}
		for (int i = 0; i < kTexts; ++i) m_t[i] = t[i];
		for (auto &x : m_l) x.clear();
		m_lpage.clear();
		if (sel && m_listKind) {
			const std::vector<std::string> &v = m_listKind == 1 ? sel->controls : m_listKind == 2 ? sel->inputs : sel->outputs;
			const int pages = std::max(1, (int(v.size()) + kList - 1) / kList);
			m_listPage %= pages;
			for (int i = 0; i < kList && m_listPage * kList + i < int(v.size()); ++i) m_l[i] = fit(listName(v[size_t(m_listPage * kList + i)]), 24);
			if (v.empty()) m_l[0] = "None";
			if (pages > 1) m_lpage = std::to_string(m_listPage + 1) + " / " + std::to_string(pages);
		}
		signal();
	}
	void signal() // flags a change only if what the page shows is different from last time
	{
		std::string sig;
		auto add = [&](const std::string &x) { sig += x; sig += '\x1f'; };
		for (const auto &x : m_t) add(x);
		for (const auto &x : m_name) add(x);
		for (const auto &x : m_meta) add(x);
		for (const auto &x : m_fname) add(x);
		for (const auto &x : m_fcnt) add(x);
		for (const auto &x : m_tcnt) add(x);
		for (const auto &x : m_l) add(x);
		add(m_lpage);
		add(m_fpage);
		add(std::to_string(m_famRow) + "," + std::to_string(m_fam) + "," + std::to_string(m_type));
		for (int v : m_state) add(std::to_string(v));
		for (int v : m_tcol) add(std::to_string(v));
		for (int v : m_fcol) add(std::to_string(v));
		add(std::to_string(m_selRow) + "," + std::to_string(m_bar) + "," + std::to_string(m_thumb) + "," + std::to_string(m_pending));
		if (sig != m_sig) { m_sig = sig; m_changed.store(true); }
	}
	std::string m_sig;
};

} // namespace cm
