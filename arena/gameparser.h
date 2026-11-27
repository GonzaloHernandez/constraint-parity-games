#include <algorithm>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <sstream>
#include <vector>

#include "game.h"

//-----------------------------------------------------------------------------

void parseline_dzn(const std::string& line, Vec<int8_t>& myvec) {
    size_t start = line.find('[');
    size_t end = line.find(']');
    
    if (start != std::string::npos && end != std::string::npos && end > start){
        std::string values = line.substr(start + 1, end - start - 1);
        std::stringstream ss(values);
        std::string value;

        while (std::getline(ss, value, ',')) {
            try {
                if (!value.empty()) {
                    myvec.push(std::stoi(value));
                }
            } catch (...) {
                // Skip values that aren't numbers (like extra spaces)
            }
        }
    }
}

//-----------------------------------------------------------------------------

void parseline_dzn(const std::string& line, Vec<int32_t>& myvec) {
    size_t start = line.find('[');
    size_t end = line.find(']');
    
    if (start != std::string::npos && end != std::string::npos && end > start) {
        std::string values = line.substr(start + 1, end - start - 1);
        std::stringstream ss(values);
        std::string value;

        while (std::getline(ss, value, ',')) {
            try {
                if (!value.empty()) {
                    myvec.push(std::stoi(value));
                }
            } catch (...) {
                // Skip values that aren't numbers (like extra spaces)
            }
        }
    }
}

//-----------------------------------------------------------------------------

void parseline_dzn(const std::string& line, Vec<int64_t>& myvec) {
    size_t start = line.find('[');
    size_t end = line.find(']');
    
    if (start != std::string::npos && end != std::string::npos && end > start) {
        std::string values = line.substr(start + 1, end - start - 1);
        std::stringstream ss(values);
        std::string value;

        while (std::getline(ss, value, ',')) {
            try {
                if (!value.empty()) {
                    myvec.push(std::stoll(value));
                }
            } catch (...) {
                // Skip values that aren't numbers (like extra spaces)
            }
        }
    }
}

//---------------------------------------------------------------------------

void parseline_dzn(const std::string& line, Vec<float>& myvec) {
    size_t start = line.find('[');
    size_t end = line.find(']');
    
    if (start != std::string::npos && end != std::string::npos && end > start) {
        std::string values = line.substr(start + 1, end - start - 1);
        std::stringstream ss(values);
        std::string segment;

        while (std::getline(ss, segment, ',')) {
            try {
                segment.erase(0, segment.find_first_not_of(" \t\r\n"));
                segment.erase(segment.find_last_not_of(" \t\r\n") + 1);

                if (segment.empty()) continue;

                size_t slashPos = segment.find('/');
                if (slashPos != std::string::npos) {
                    // It's a fraction: split into numerator and denominator
                    float num = std::stof(segment.substr(0, slashPos));
                    float den = std::stof(segment.substr(slashPos + 1));
                    
                    if (den != 0.0f) {
                        myvec.push(num / den);
                    } else {
                        // Handle division by zero if necessary
                    }
                } else {
                    // It's a standard float
                    myvec.push(std::stof(segment));
                }
            } catch (...) {
                // Skip values that aren't numbers (like extra spaces)
            }
        }
    }
}

//---------------------------------------------------------------------------

// GM tokenizer: works in place on [p, end) of one line, no allocation.

inline bool gm_isspace(char c) { return c == ' ' || c == '\t' || c == '\r'; }

inline void gm_skipspace(const char*& p, const char* end) {
    while (p < end && gm_isspace(*p)) p++;
}

// Reads an optionally signed decimal integer at p; false (p unchanged) if none.
inline bool gm_readint(const char*& p, const char* end, int64_t& out) {
    const char* q = p;
    bool neg = false;
    if (q < end && (*q == '-' || *q == '+')) neg = (*q++ == '-');
    if (q >= end || *q < '0' || *q > '9') return false;
    int64_t v = 0;
    while (q < end && *q >= '0' && *q <= '9') v = v * 10 + (*q++ - '0');
    out = neg ? -v : v;
    p = q;
    return true;
}

// Reads a comma-separated list of integers, calling f for each one. Spaces
// around the commas are allowed ("3,7,12" and "3, 7 ,12"); the list ends at
// the first number not followed by a comma.
template <typename F>
inline void gm_readlist(const char*& p, const char* end, F f) {
    int64_t v;
    while (p < end) {
        if (*p == ',') { p++; gm_skipspace(p, end); continue; }
        if (!gm_readint(p, end, v)) break;
        f(v);
        const char* q = p;
        gm_skipspace(q, end);
        if (q < end && *q == ',') p = q;
    }
}

inline bool gm_startswith(const char* p, const char* end, const char* word) {
    for (; *word; word++, p++) {
        if (p >= end || *p != *word) return false;
    }
    return true;
}

//-----------------------------------------------------------------------------
// parseDZN: reads a .dzn file that stores edges as sources/targets arrays.
// After reading we build outs/ins from those arrays, then discard them.

void parseDZN(Game& g, std::ifstream& file) {
    std::string line;

    // Temporary storage for the flat edge lists in the DZN format
    int32_t dzn_nedges = 0;
    Vec<int32_t> dzn_sources, dzn_targets;

    while (getline(file, line)) {
        if (line.find("nvertices") != std::string::npos) {
            g.nvertices = stoi(line.substr(line.find("=") + 1));
        } else if (line.find("nedges") != std::string::npos) {
            dzn_nedges = stoi(line.substr(line.find("=") + 1));
        } else if (line.find("owners") != std::string::npos) {
            parseline_dzn(line, g.owners);
        } else if (line.find("priors") != std::string::npos) {
            parseline_dzn(line, g.priors);
        } else if (line.find("sources") != std::string::npos) {
            parseline_dzn(line, dzn_sources);
        } else if (line.find("targets") != std::string::npos) {
            parseline_dzn(line, dzn_targets);
        }
    }
    file.close();

    // Arenas for non-parity conditions may omit priors: default to zeros.
    if (g.priors.size() == 0 && g.nvertices > 0) {
        g.priors.growTo(g.nvertices, 0);
    }

    if (g.nvertices < 1 || dzn_nedges < 1 ||
        static_cast<int32_t>(g.owners.size()) < g.nvertices || 
        static_cast<int32_t>(g.priors.size()) < g.nvertices ||
        static_cast<int32_t>(dzn_sources.size()) < dzn_nedges || 
        static_cast<int32_t>(dzn_targets.size()) < dzn_nedges)
    {
        throw std::invalid_argument("");
    }

    // DZN files may use 1-based vertex ids — detect and fix.
    bool hasZeros = false;
    for (int32_t e=0; e<dzn_nedges; e++) {
        if (dzn_sources[e]==0) { hasZeros = true; break; }
    }
    if (!hasZeros) {
        for (int32_t e=0; e<dzn_nedges; e++) {
            dzn_sources[e]--;
            dzn_targets[e]--;
        }
    }

    g.outs.growTo(g.nvertices);
    g.ins .growTo(g.nvertices);
    for (int32_t i=0; i<dzn_nedges; i++) {
        g.outs[dzn_sources[i]].push(dzn_targets[i]);
        g.ins [dzn_targets[i]].push(dzn_sources[i]);
    }
}

//-----------------------------------------------------------------------------

// parseGM: reads a PGSolver file: a header "parity <max id>;", then one line
// "<id> <prio>[,<prio>...] <owner> <succ>[,<succ>...] ["<comment>"];" per
// vertex. Vertices are numbered in file order and successor ids are mapped
// to those numbers once the whole file is read.
// The file is read in large blocks and every line is tokenised in place; the
// edges go to one flat array, so outs/ins are allocated once at their size.

void parseGM(Game& g, std::ifstream& file) {
    Vec<int32_t>    tverts;     // tverts[file id] = internal index
    Vec<int32_t>    targets;    // successor file ids of every vertex, in order
    Vec<uint32_t>   degree;     // degree[v] = number of successors of v
    Vec<int64_t>    vPriors;
    int32_t         counter = 0;

    auto parseLine = [&](const char* p, const char* end) {
        gm_skipspace(p, end);
        if (p >= end) return;
        int64_t x;

        if (gm_startswith(p, end, "parity")) {
            p += 6;
            gm_skipspace(p, end);
            if (!gm_readint(p, end, x) || x < 0) throw std::invalid_argument("");
            tverts.growTo(static_cast<uint32_t>(x) + 1, 0);
            g.owners.reserve(static_cast<uint32_t>(x) + 1);
            g.priors.reserve(static_cast<uint32_t>(x) + 1);
            degree  .reserve(static_cast<uint32_t>(x) + 1);
            return;
        }
        if (gm_startswith(p, end, "start") || gm_startswith(p, end, "init")) {
            while (p < end && !gm_isspace(*p)) p++;
            gm_skipspace(p, end);
            if (gm_readint(p, end, x)) g.init = static_cast<int32_t>(x);
            return;
        }

        // Vertex line
        if (!gm_readint(p, end, x) || x < 0) throw std::invalid_argument("");
        int32_t vId = static_cast<int32_t>(x);

        gm_skipspace(p, end);
        vPriors.clear();
        gm_readlist(p, end, [&](int64_t v) { vPriors.push(v); });
        if (vPriors.size() == 0) return;

        gm_skipspace(p, end);
        if (!gm_readint(p, end, x)) return;
        int8_t vOwner = static_cast<int8_t>(x);

        gm_skipspace(p, end);
        uint32_t before = targets.size();
        gm_readlist(p, end, [&](int64_t w) { targets.push(static_cast<int32_t>(w)); });
        // The rest of the line (an optional "comment" and ';') is ignored

        // Every vertex must have as many priorities as the first one
        if (counter == 0) {
            g.extraPriors.growTo(vPriors.size() - 1);
        } else if (static_cast<int32_t>(vPriors.size()) != g.numPriorities()) {
            throw std::invalid_argument("");
        }
        g.owners.push(vOwner);
        g.priors.push(vPriors[0]);
        for (uint32_t d = 1; d < vPriors.size(); d++) {
            g.extraPriors[d-1].push(vPriors[d]);
        }
        if (static_cast<uint32_t>(vId) >= tverts.size()) tverts.growTo(vId + 1, 0);
        tverts[vId] = counter;
        degree.push(targets.size() - before);
        counter++;
    };

    // Read in blocks; a line cut at the end of a block is moved to the front.
    // The buffer is sized to the file (64 KB .. 4 MB) and not zero-filled: a
    // fixed, value-initialised 4 MB buffer cost ~3 ms per run on small games.
    size_t cap = size_t(1) << 22;
    file.seekg(0, std::ios::end);
    std::streamoff fileSize = file.tellg();
    file.seekg(0, std::ios::beg);
    if (fileSize >= 0) {
        cap = std::min(cap, std::max(size_t(1) << 16, static_cast<size_t>(fileSize) + 1));
    }
    std::unique_ptr<char[]> buf(new char[cap]);
    size_t filled = 0;
    while (true) {
        file.read(buf.get() + filled, cap - filled);
        size_t got = static_cast<size_t>(file.gcount());
        filled += got;
        bool eof = (got == 0);

        const char* begin = buf.get();
        const char* stop  = buf.get() + filled;
        const char* line  = begin;
        while (true) {
            const char* nl = static_cast<const char*>(memchr(line, '\n', stop - line));
            if (!nl) break;
            parseLine(line, nl);
            line = nl + 1;
        }
        if (eof) {
            if (line < stop) parseLine(line, stop);     // Last line without '\n'
            break;
        }
        size_t rest = stop - line;
        memmove(buf.get(), line, rest);
        filled = rest;
        if (filled == cap) {                                // Line longer than the buffer
            std::unique_ptr<char[]> bigger(new char[cap * 2]);
            memcpy(bigger.get(), buf.get(), filled);
            buf = std::move(bigger);
            cap *= 2;
        }
    }
    file.close();

    // Map successor file ids to internal indices; allocate outs/ins exactly
    g.nvertices = counter;
    for (int32_t& w : targets) {
        if (w < 0 || static_cast<uint32_t>(w) >= tverts.size()) throw std::invalid_argument("");
        w = tverts[w];
    }
    tverts.clear(true);

    Vec<uint32_t> indegree(g.nvertices, 0);
    for (int32_t w : targets) indegree[w]++;

    g.outs.growTo(g.nvertices);
    g.ins .growTo(g.nvertices);
    for (int32_t v = 0; v < g.nvertices; v++) {
        g.outs[v].reserve(degree[v]);
        g.ins [v].reserve(indegree[v]);
    }
    uint32_t e = 0;
    for (int32_t v = 0; v < g.nvertices; v++) {
        for (uint32_t i = 0; i < degree[v]; i++, e++) {
            int32_t w = targets[e];
            g.outs[v].push(w);
            g.ins [w].push(v);
        }
    }

    if (g.nvertices < 1 || g.numEdges() < 1 ||
        static_cast<int32_t>(g.owners.size()) < g.nvertices || static_cast<int32_t>(g.priors.size()) < g.nvertices)
    {
        throw std::invalid_argument("");
    }
}

//-----------------------------------------------------------------------------

void parseHOA(Game& g, std::ifstream& file) {
    std::string line;

    int32_t current_vId = -1;
    int64_t current_priority = 0;
    bool inside_body = false;
    Vec<bool> is_controllable;

    while (getline(file, line)) {
        if (line.empty()) continue;
        size_t first_non_space = line.find_first_not_of(" \t\r\n");
        if (first_non_space == std::string::npos) continue;
        line = line.substr(first_non_space);

        if (!inside_body) {
            if (line.find("--BODY--") != std::string::npos) {
                inside_body = true;
                g.owners.growTo(g.nvertices);
                g.priors.growTo(g.nvertices);
                g.outs.growTo(g.nvertices);
                g.ins.growTo(g.nvertices);
            }
            else if (line.find("States:") != std::string::npos) {
                g.nvertices = stoi(line.substr(line.find(":") + 1));
            }
            else if (line.find("Start:") != std::string::npos) {
                g.init = stoi(line.substr(line.find(":") + 1));
            }
            else if (line.find("acc-name:") != std::string::npos) {
                if (line.find("parity") == std::string::npos ||
                    line.find("max") == std::string::npos ||
                    line.find("even") == std::string::npos) {
                    throw std::invalid_argument("Error: HOA file must be 'parity max even'.");
                }
            }
            else if (line.find("AP:") == 0) {
                int32_t total_aps = stoi(line.substr(line.find(":") + 1));
                is_controllable.growTo(total_aps);
                for (int32_t i = 0; i < total_aps; i++) is_controllable[i] = false;
            }
            else if (line.find("controllable-AP:") != std::string::npos) {
                std::stringstream ss(line.substr(line.find(":") + 1));
                int32_t ap_idx;
                while (ss >> ap_idx) {
                    if (ap_idx >= 0 && ap_idx < static_cast<int32_t>(is_controllable.size())) {
                        is_controllable[ap_idx] = true;
                    }
                }
            }
            else if (line.find("properties:") != std::string::npos) {
                if (line.find("deterministic") == std::string::npos ||
                    line.find("complete") == std::string::npos ||
                    line.find("colored") == std::string::npos) {
                    throw std::invalid_argument("Error: HOA file must be 'deterministic complete colored'.");
                }
            }
            continue;
        }

        if (line.find("--END--") != std::string::npos) break;

        if (line.find("State:") == 0) {
            std::stringstream ss(line);
            std::string dummy;
            ss >> dummy >> current_vId;

            size_t brace_open = line.find('{');
            size_t brace_close = line.find('}');
            if (brace_open != std::string::npos && brace_close != std::string::npos) {
                current_priority = stoll(line.substr(brace_open + 1, brace_close - brace_open - 1));
            } else {
                current_priority = 0;
            }
            g.priors[current_vId] = current_priority;
            continue;
        }

        size_t guard_close = line.find(']');
        if (guard_close != std::string::npos) {
            std::string guard_str = line.substr(0, guard_close + 1);
            int32_t target_vId = stoi(line.substr(guard_close + 1));

            if (guard_str != "[t]") {
                size_t first_digit_pos = guard_str.find_first_of("0123456789");
                if (first_digit_pos != std::string::npos) {
                    int32_t first_ap = stoi(guard_str.substr(first_digit_pos));

                    // Look up directly if Player 0 owns this AP
                    if (first_ap < static_cast<int32_t>(is_controllable.size()) && is_controllable[first_ap]) {
                        g.owners[current_vId] = 0; // Player 0
                    } else {
                        g.owners[current_vId] = 1; // Player 1
                    }
                }
            } else {
                g.owners[current_vId] = 0; 
            }

            g.outs[current_vId].push(target_vId);
            g.ins [target_vId].push(current_vId);
        }
    }
    file.close();

    if (g.nvertices < 1 || g.numEdges() < 1 || 
        static_cast<int32_t>(g.owners.size()) < g.nvertices || static_cast<int32_t>(g.priors.size()) < g.nvertices)
    {
        throw std::invalid_argument("");
    }
}
