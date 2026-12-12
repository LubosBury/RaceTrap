#pragma once
// Racers and their recorded runs. Pure C++ so it can be unit-tested on the host.
// The camera can't tell cars apart, so racers take turns: pick who drives,
// drive, the finished run is stored under that racer.
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

struct Run {
  uint8_t racer;
  std::vector<uint32_t> laps;  // ms
  uint32_t total() const {
    uint32_t t = 0;
    for (uint32_t l : laps) t += l;
    return t;
  }
};

class Standings {
 public:
  static constexpr size_t kMaxRacers = 16, kMaxRuns = 200, kMaxName = 24;

  std::vector<std::string> racers;
  std::vector<Run> runs;
  int current = -1;  // racer driving now, -1 = nobody (runs are not recorded)

  bool add(std::string name) {
    while (!name.empty() && name.back() == ' ') name.pop_back();
    while (!name.empty() && name.front() == ' ') name.erase(0, 1);
    if (name.empty() || racers.size() >= kMaxRacers) return false;
    if (name.size() > kMaxName) name.resize(kMaxName);
    for (char& c : name)
      if (c == '\n' || c == ';' || c == ':' || c == ',') c = ' ';  // keep serialization simple
    racers.push_back(name);
    if (current < 0) current = (int)racers.size() - 1;
    return true;
  }

  // Removes the racer and all their runs.
  void remove(int i) {
    if (i < 0 || i >= (int)racers.size()) return;
    racers.erase(racers.begin() + i);
    std::vector<Run> keep;
    for (Run& r : runs) {
      if (r.racer == i) continue;
      if (r.racer > i) r.racer--;
      keep.push_back(r);
    }
    runs.swap(keep);
    if (current == i) current = racers.empty() ? -1 : i % (int)racers.size();
    else if (current > i) current--;
  }

  void select(int i) { current = (i >= 0 && i < (int)racers.size()) ? i : -1; }
  int next() const { return racers.empty() ? -1 : (current + 1) % (int)racers.size(); }

  bool record(const std::vector<uint32_t>& laps) {
    if (current < 0 || laps.empty()) return false;
    if (runs.size() >= kMaxRuns) runs.erase(runs.begin());
    runs.push_back({(uint8_t)current, laps});
    return true;
  }

  void clearRuns() { runs.clear(); }
  void undoLast() { if (!runs.empty()) runs.pop_back(); }

  // Leader = racer with the fastest single lap (-1 if no runs).
  int leader() const {
    int who = -1;
    uint32_t best = 0;
    for (const Run& r : runs)
      for (uint32_t l : r.laps)
        if (!best || l < best) { best = l; who = r.racer; }
    return who;
  }

  // --- persistence: "name\nname" and "racer:lap,lap;racer:lap" ---
  std::string racersStr() const {
    std::string s;
    for (size_t i = 0; i < racers.size(); i++) { if (i) s += '\n'; s += racers[i]; }
    return s;
  }
  std::string runsStr() const {
    std::string s;
    for (size_t i = 0; i < runs.size(); i++) {
      if (i) s += ';';
      s += std::to_string(runs[i].racer) + ':';
      for (size_t j = 0; j < runs[i].laps.size(); j++) { if (j) s += ','; s += std::to_string(runs[i].laps[j]); }
    }
    return s;
  }
  void load(const std::string& rs, const std::string& us, int cur) {
    racers.clear();
    runs.clear();
    size_t p = 0;
    while (p < rs.size()) {
      size_t e = rs.find('\n', p);
      if (e == std::string::npos) e = rs.size();
      if (e > p && racers.size() < kMaxRacers) racers.push_back(rs.substr(p, e - p));
      p = e + 1;
    }
    p = 0;
    while (p < us.size()) {
      size_t e = us.find(';', p);
      if (e == std::string::npos) e = us.size();
      const std::string item = us.substr(p, e - p);
      const size_t c = item.find(':');
      if (c != std::string::npos) {
        Run r{(uint8_t)atoi(item.c_str()), {}};
        size_t q = c + 1;
        while (q < item.size()) {
          size_t k = item.find(',', q);
          if (k == std::string::npos) k = item.size();
          r.laps.push_back((uint32_t)strtoul(item.substr(q, k - q).c_str(), nullptr, 10));
          q = k + 1;
        }
        if (r.racer < racers.size() && !r.laps.empty() && runs.size() < kMaxRuns) runs.push_back(r);
      }
      p = e + 1;
    }
    select(cur);
  }
};
