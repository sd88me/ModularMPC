// The plugin's side of module packs (pack_abi.h): load <folder>/Packs/*.so, and make their modules. Called again after a download, it loads
// only what is new. Libraries are never unloaded: modules and the names they point at live in them. No Packs folder: nothing changes.
// A pack's module with the id of a built-in one takes its place.
#pragma once
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <dlfcn.h>
#include <elf.h>
#include <functional>
#include <link.h>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#include "pack_abi.h"

namespace cm {

struct Packs {
	std::mutex mu;                                // guards all of this
	std::set<std::string> seen;                   // library files already dealt with (by name, size and time)
	std::vector<const Entry *> modules;
	std::map<const Entry *, std::string> from;    // the library each came from
	std::vector<std::string> log;                 // what happened, for the plugin's log
	std::map<std::string, std::string> refused;   // packs left out (or partly), and why, in words for the Modules page
};
// "200-series-arm64.so" -> "200-series"
inline std::string packName(const std::string &library)
{
	const size_t at = library.rfind('-');
	return at == std::string::npos ? library : library.substr(0, at);
}
inline Packs &packs()
{
	static Packs &p = *new Packs();
	return p;
}

// A file as it is now: a download that replaces one is a file not seen yet.
inline std::string fileState(const std::string &path)
{
	struct stat st {};
	if (::stat(path.c_str(), &st) != 0) return path;
	return path + " " + std::to_string((long long)st.st_size) + " " + std::to_string((long long)st.st_mtime) + " " + std::to_string((long long)st.st_ino);
}

// True if the file is an ELF library for this processor with all the parts its headers name inside it.
inline bool intactLibrary(const std::string &path)
{
	FILE *f = std::fopen(path.c_str(), "rb");
	if (!f) return false;
	std::fseek(f, 0, SEEK_END);
	const long long size = std::ftell(f);
	ElfW(Ehdr) h {};
	std::fseek(f, 0, SEEK_SET);
	bool ok = size > (long long)sizeof h && std::fread(&h, sizeof h, 1, f) == 1 && !std::memcmp(h.e_ident, ELFMAG, SELFMAG)
	          && h.e_ident[EI_CLASS] == (sizeof(void *) == 8 ? ELFCLASS64 : ELFCLASS32) && h.e_type == ET_DYN && h.e_phentsize == sizeof(ElfW(Phdr));
#if defined(__aarch64__)
	ok = ok && h.e_machine == EM_AARCH64;
#elif defined(__arm__)
	ok = ok && h.e_machine == EM_ARM;
#elif defined(__x86_64__)
	ok = ok && h.e_machine == EM_X86_64;
#endif
	ok = ok && (long long)(h.e_shoff + (unsigned long long)h.e_shnum * h.e_shentsize) <= size && (long long)(h.e_phoff + (unsigned long long)h.e_phnum * h.e_phentsize) <= size;
	for (int i = 0; ok && i < h.e_phnum; ++i) {
		ElfW(Phdr) p {};
		ok = !std::fseek(f, long(h.e_phoff + (size_t)i * sizeof p), SEEK_SET) && std::fread(&p, sizeof p, 1, f) == 1 && (long long)(p.p_offset + p.p_filesz) <= size;
	}
	std::fclose(f);
	return ok;
}

// The bounds the rack was built to (lay::kJacks, kControls and the panel's lamps).
constexpr int kPackJacks = 48, kPackControls = 32, kPackLamps = 16, kPackModules = 64;

// Why a pack's module cannot be used, or "" if it can. `builtin` (may be empty) gives the module of this id already in the plugin: a
// replacement has to have the same jacks and controls in the same order, since patches and cables hold their numbers.
inline std::string packFault(const Module &m, const std::string &who, const std::function<std::unique_ptr<Module>(const std::string &)> &builtin)
{
	auto text = [](const char *s) { return s && s[0] && ::strnlen(s, 64) < 64; };
	if (m.oversample() < 0 || m.oversample() > 2) return who + ": rate " + std::to_string(m.oversample());
	if (int(m.jacks.size()) > kPackJacks) return who + ": " + std::to_string(m.jacks.size()) + " jacks";
	if (int(m.controls.size()) > kPackControls) return who + ": " + std::to_string(m.controls.size()) + " controls";
	if (int(m.lampNames.size()) > kPackLamps) return who + ": " + std::to_string(m.lampNames.size()) + " lamps";
	for (const Jack &j : m.jacks)
		if (!text(j.name)) return who + ": a jack with no name";
	for (const Control &c : m.controls)
		if (!text(c.name) || c.steps < 0 || c.steps > 64) return who + ": a bad control";
	for (const std::vector<int> &g : m.links)
		for (const int j : g)
			if (j < 0 || j >= int(m.jacks.size())) return who + ": bad internal wiring";
	for (const auto &r : m.bypassRoutes)
		if (r.first < 0 || r.second < 0 || r.first >= int(m.jacks.size()) || r.second >= int(m.jacks.size())) return who + ": bad bypass wiring";
	if (const std::unique_ptr<Module> own = builtin ? builtin(who) : nullptr) {
		bool same = own->jacks.size() == m.jacks.size() && own->controls.size() == m.controls.size() && own->lampNames.size() == m.lampNames.size();
		for (size_t i = 0; same && i < m.jacks.size(); ++i) same = !std::strcmp(own->jacks[i].name, m.jacks[i].name) && own->jacks[i].isOutput == m.jacks[i].isOutput;
		for (size_t i = 0; same && i < m.controls.size(); ++i) same = !std::strcmp(own->controls[i].name, m.controls[i].name) && own->controls[i].steps == m.controls[i].steps;
		if (!same) return who + ": jacks or controls differ from the module it replaces";
	}
	return "";
}

inline void loadPacks(const std::string &folder, const std::function<std::unique_ptr<Module>(const std::string &)> &builtin = {})
{
	std::lock_guard<std::mutex> lock(packs().mu);
	const std::string dir = folder + "/Packs";
	DIR *d = ::opendir(dir.c_str());
	if (!d) return;
#if defined(__aarch64__)
	const std::string suffix = "-arm64.so";
#elif defined(__arm__)
	const std::string suffix = "-arm32.so";
#else
	const std::string suffix = "-native.so";
#endif
	std::vector<std::string> files;
	while (const dirent *e = ::readdir(d)) {
		const std::string n = e->d_name;
		if (n.size() > suffix.size() && n.compare(n.size() - suffix.size(), suffix.size(), suffix) == 0) files.push_back(dir + "/" + n);
	}
	::closedir(d);
	std::sort(files.begin(), files.end());
	for (const std::string &f : files) {
		const std::string state = fileState(f);
		if (packs().seen.count(state)) continue;
		const std::string name = f.substr(dir.size() + 1);
		auto say = [&](const std::string &s) { packs().log.push_back("pack " + name + ": " + s); };
		// A pack that takes MPC down while loading would do so at every start. So a mark is left while it loads; a pack whose mark is
		// still there crashed last time and is left alone (delete the .failed file to try it again).
		const std::string mark = f + ".failed";
		packs().refused.erase(packName(name));
		auto refuse = [&](const char *why) { packs().refused[packName(name)] = why; };
		if (::access(mark.c_str(), F_OK) == 0) { say("skipped, it failed while loading before"); refuse("It crashed while loading before, so it is left out."); continue; }
		if (FILE *m = std::fopen(mark.c_str(), "w")) std::fclose(m);
		// A cut-off file (a download that stopped) can kill the process inside the system's loader, so its shape is checked first.
		if (!intactLibrary(f)) { say("not a whole library for this processor"); refuse("Its file is cut off or is for another processor."); std::remove(mark.c_str()); continue; }
		packs().seen.insert(state);
		void *h = ::dlopen(f.c_str(), RTLD_NOW | RTLD_LOCAL);
		MpkEntry entry = h ? reinterpret_cast<MpkEntry>(::dlsym(h, "mpk_pack")) : nullptr;
		const MpkPack *p = entry ? entry() : nullptr;
		std::string fault;
		if (!p) fault = std::string("not loaded (") + (h ? "no mpk_pack" : ::dlerror()) + ")";
		else if (p->magic != kPackMagic || !p->stamp || std::strcmp(p->stamp, abiStamp())) fault = "made for another version of the plugin";
		else if (!p->count || p->count > uint32_t(kPackModules) || !p->entries) fault = "an incomplete pack";
		if (!p) refuse("Its library could not be loaded.");
		else if (p->magic != kPackMagic || !p->stamp || std::strcmp(p->stamp, abiStamp())) refuse("Made for another version of ModularMPC.");
		else if (!fault.empty()) refuse("The pack is incomplete.");
		// nothing of a pack refused whole is in use: let go of it, or the file downloaded over it would be given this handle again
		if (!fault.empty() && h) ::dlclose(h);
		int added = 0;
		std::string firstId;
		for (uint32_t i = 0; fault.empty() && i < p->count; ++i) {
			const Entry &e = p->entries[i];
			auto text = [](const char *s) { return s && s[0] && ::strnlen(s, 128) < 128; };
			std::string bad;
			if (!text(e.id) || !text(e.type) || !e.categories || !e.description || !e.make) bad = "a module with no id or type";
			for (const Entry *o : packs().modules)
				if (bad.empty() && !std::strcmp(o->id, e.id) && packs().from[o] != name) bad = std::string(e.id) + ": already in another pack";
			if (bad.empty()) { // make one, run it a moment, throw it away: a pack that cannot do this must not get into a rack
				if (const std::unique_ptr<Module> live = e.make()) {
					bad = packFault(*live, e.id, builtin);
					if (bad.empty()) {
						const Bus nothing;
						live->prepare(96000.0);
						for (int n = 0; n < 64; ++n) live->tick(nothing);
					}
				} else {
					bad = std::string(e.id) + ": could not be made";
				}
			}
			if (bad.empty()) {
				auto &m = packs().modules;
				m.erase(std::remove_if(m.begin(), m.end(), [&](const Entry *o) { return !std::strcmp(o->id, e.id); }), m.end()); // (an older copy)
				m.push_back(&e);
				packs().from[&e] = name;
				if (!added++) firstId = e.id;
			}
			else { say(bad); refuse("It has a module the rack cannot use."); }
		}
		say(fault.empty() ? std::to_string(added) + " module(s)" + (added ? ", first " + firstId : "") : fault);
		std::remove(mark.c_str());
	}
}

// a module of a pack that loaded cannot be used after all (its screen files): the pack is listed as refused
inline void refuseModule(const std::string &id, const std::string &why)
{
	std::lock_guard<std::mutex> lock(packs().mu);
	for (const Entry *e : packs().modules)
		if (id == e->id) packs().refused[packName(packs().from[e])] = why;
}

// the pack's module of this id, if a pack has one
inline std::unique_ptr<Module> makeFromPack(const std::string &id)
{
	std::lock_guard<std::mutex> lock(packs().mu);
	for (const Entry *e : packs().modules)
		if (id == e->id) return e->make();
	return nullptr;
}

} // namespace cm
