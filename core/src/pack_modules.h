// Reads the layouts of pack modules (Packs/*.module.json) into the rack's catalog (lay::extras), so that a module the plugin was not built
// with can be placed, patched and played. Include after layout.h; call after cm::loadPacks (the library must have the module).
#pragma once
#include <algorithm>
#include <cstring>
#include <deque>
#include <dirent.h>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "cm/pack_host.h"
#include "pack_store.h"

namespace cm {

// A module file's "layout" as the rack's catalog has it. `text` keeps a copy of a string for as long as the catalog lives.
inline lay::Type layoutOf(const skin::J &m, const char *name, const char *id, const std::function<const char *(const std::string &)> &text)
{
	const skin::J &l = m.at("layout");
	auto real = [](const skin::J &v) { return float(v.t == skin::J::Real ? v.d : double(v.i)); };
	lay::Type t{};
	t.name = name;
	t.id = id;
	t.halves = l.at("halves").num();
	t.numJacks = int(l.at("jacks").size());
	t.numControls = int(l.at("controls").size());
	t.numBanks = int(l.at("banks").size());
	if (t.numJacks > lay::kJacks || t.numControls > lay::kControls || t.numBanks > lay::kBanks) throw std::runtime_error("more than the rack holds");
	for (int i = 0; i < t.numJacks; ++i) t.jacks[i] = {real(l.at("jacks").at(size_t(i)).at(0)), real(l.at("jacks").at(size_t(i)).at(1))};
	for (int i = 0; i < t.numControls; ++i) {
		const skin::J &c = l.at("controls").at(size_t(i));
		t.controls[i] = {lay::CtlKind(std::clamp(c.at(0).num(), 0, 3)), {real(c.at(1)), real(c.at(2))}, text(c.at(3).s), text(c.at(4).s)};
	}
	for (int b = 0; b < t.numBanks; ++b) {
		const skin::J &bk = l.at("banks").at(size_t(b));
		t.banks[b] = {text(bk.at(0).s), real(bk.at(1)), real(bk.at(2)), int(std::min<size_t>(bk.at(3).size(), lay::kQ)), {}};
		for (int i = 0; i < t.banks[b].n; ++i) {
			t.banks[b].ctl[i] = bk.at(3).at(size_t(i)).num();
			if (t.banks[b].ctl[i] < -1 || t.banks[b].ctl[i] >= t.numControls) throw std::runtime_error("a Q-Link on a control that is not there");
		}
	}
	return t;
}

// Called again after a download, it reads only what is new.
inline void loadPackLayouts(const std::string &folder)
{
	static std::set<std::string> &seen = *new std::set<std::string>();
	const std::string dir = folder + "/Packs";
	std::string screen; // which skin build the plugin's store is: a pack's screen parts must be made for it
	try { screen = skin::readFile(folder + "/Store/screen.txt"); } catch (const std::exception &) { return; }
	std::vector<std::string> files;
	if (DIR *d = ::opendir(dir.c_str())) {
		while (const dirent *e = ::readdir(d)) {
			const std::string n = e->d_name;
			if (n.size() > 12 && n.compare(n.size() - 12, 12, ".module.json") == 0) files.push_back(dir + "/" + n);
		}
		::closedir(d);
	}
	std::sort(files.begin(), files.end());
	static std::deque<std::string> &keep = *new std::deque<std::string>(); // the strings lay::Type points at
	auto text = [&](const std::string &s) { keep.push_back(s); return keep.back().c_str(); };
	for (const std::string &file : files) {
		if (seen.count(file)) continue;
		const std::string name = file.substr(dir.size() + 1);
		try {
			const skin::J m = skin::Parser(skin::readFile(file)).parse();
			const std::string id = m.at("id").s, type = m.at("type").s;
			const std::unique_ptr<Module> dsp = makeFromPack(id);
			if (!dsp) { packs().log.push_back(name + ": no library has " + id); continue; }
			if (m.at("screen").s != screen) { packs().log.push_back(name + ": made for another version of the screen"); refuseModule(id, "Made for another version of ModularMPC."); continue; }
			bool taken = false;
			for (int c = 0; c < lay::kCatalogSize; ++c) taken = taken || id == lay::kCatalog[c].id || type == lay::kCatalog[c].name;
			for (const lay::Type &t : lay::extras()) taken = taken || id == t.id || type == t.name;
			if (taken) { packs().log.push_back(name + ": " + type + " is already there"); continue; }
			const lay::Type t = layoutOf(m, text(type), text(id), text);
			if (t.halves < 1 || t.halves > 16 || t.numJacks != int(dsp->jacks.size()) || t.numControls != int(dsp->controls.size())) { packs().log.push_back(name + ": the card does not match the module"); refuseModule(id, "Its card does not match its module."); continue; }
			lay::extras().push_back(t);
			packModuleFiles().push_back(file);
			seen.insert(file);
			packs().log.push_back(name + ": " + type + " added to the catalog");
		} catch (const std::exception &e) {
			packs().log.push_back(name + ": not read (" + e.what() + ")");
		}
	}
}

} // namespace cm
