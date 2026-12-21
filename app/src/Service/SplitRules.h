// The user's split rules as the service enforces them (owner decisions,
// 2026-12-21), and the questions the service asks of them that need no Windows
// API:
//   * which programs go out directly, and which are meant for the VPN;
//   * which programs the rules reach through a parent the user named, as the
//     split-tunnel driver excludes a program's children with it;
//   * which open connections a change of the rules must reset, so that they
//     reconnect on their new path instead of keeping the old one (the driver
//     moves only new sockets, and the firewall would otherwise hold an old
//     connection silently until it timed out).
// Pure: the process and connection tables, the reset and the timer that reads
// them are SplitConnections.cpp's. Spec: app/tools/split-rules-tests.cpp.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace urnw::split {

// The rules, as the app derives them from its sdk rules and sends them
// (proto::SetSplitTunnel, proto::StartTunnel), and as the service keeps them
// across its own restarts: the kill switch holds the machine with no session,
// so the firewall has to know which programs and hosts it lets out before the
// app is back.
struct Rules {
  // Include mode: only `app_paths` are meant for the VPN, and every other
  // program goes out directly. Exclude mode: `app_paths` go out directly. An
  // empty Include list is no rule at all (IncludesNothing).
  bool include_mode = false;
  // Full image paths, UTF-8.
  std::vector<std::string> app_paths;
  // The hosts routed locally, as the rules give them: addresses, networks and
  // names. The firewall reads the addresses and networks.
  std::vector<std::string> bypass_routes;

  bool operator==(const Rules&) const = default;
};

// Include mode with no app: read as no rule, never as "every program goes out
// directly" (WfpPolicy.cpp, 4d).
inline bool IncludesNothing(const Rules& rules) {
  return rules.include_mode && rules.app_paths.empty();
}

// A path folded for comparison. Windows compares paths without case, and the
// driver matches its set the same way; ASCII is folded, which covers the
// drive, the directories Windows names and almost every program's own.
inline std::string FoldPath(std::string_view path) {
  std::string out(path);
  for (char& c : out) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    if (c == '/') c = '\\';
  }
  return out;
}

// Whether `rules` name the program at `imagePath` (folded comparison).
inline bool Names(const Rules& rules, std::string_view imagePath) {
  const std::string folded = FoldPath(imagePath);
  for (const auto& path : rules.app_paths) {
    if (FoldPath(path) == folded) return true;
  }
  return false;
}

// Whether the program at `imagePath` goes out directly under `rules`: named in
// Exclude mode, or not named in Include mode.
inline bool GoesDirect(const Rules& rules, std::string_view imagePath) {
  if (rules.app_paths.empty()) return false;
  return rules.include_mode ? !Names(rules, imagePath) : Names(rules, imagePath);
}

// ---------------------------------------------------------------------------
// Children of a named program (the driver's inheritance).
//
// The driver excludes a process when its image is named OR it descends from
// one that is (tracked at launch), so a launcher's helpers bypass with it.
// The firewall matches images, not process trees, so the service names the
// images of the running descendants too: without them the driver would move a
// helper with an image of its own (a game launcher's web helper) to the
// physical interface and the firewall would then block it.
// ---------------------------------------------------------------------------

// One running process, as the process table reads it.
struct Process {
  uint32_t pid = 0;
  uint32_t parent_pid = 0;
  std::string image_path;
  // Creation time in any monotonic unit; 0 when unknown. A parent must be
  // older than its child, which guards against a reused parent id.
  uint64_t created = 0;
};

// The most descendant images added to one rule set: one filter per image and
// layer, so the policy stays a bounded size whatever a named program starts.
inline constexpr size_t kMaxDescendantImages = 64;

// The images of the running processes that descend from a process whose image
// the rules name, not already named, in the order found, at most
// kMaxDescendantImages. Never an image under `systemRoot` (the Windows
// directory, folded comparison; empty to allow all): a shell or system tool a
// named program starts would otherwise carry every other copy of that tool
// with it, the shared DNS Client's svchost included.
inline std::vector<std::string> DescendantImages(const Rules& rules,
                                                 const std::vector<Process>& processes,
                                                 std::string_view systemRoot) {
  std::vector<std::string> out;
  if (rules.app_paths.empty() || IncludesNothing(rules)) return out;
  std::string root = FoldPath(systemRoot);
  if (!root.empty() && root.back() != '\\') root.push_back('\\');
  std::set<uint32_t> inTree;
  std::vector<const Process*> frontier;
  for (const auto& p : processes) {
    if (Names(rules, p.image_path)) {
      inTree.insert(p.pid);
      frontier.push_back(&p);
    }
  }
  std::set<std::string> seen;
  for (const auto& path : rules.app_paths) seen.insert(FoldPath(path));
  while (!frontier.empty()) {
    const Process* parent = frontier.back();
    frontier.pop_back();
    for (const auto& child : processes) {
      if (child.parent_pid != parent->pid || child.pid == parent->pid || inTree.contains(child.pid))
        continue;
      if (parent->created != 0 && child.created != 0 && child.created < parent->created) continue;
      inTree.insert(child.pid);
      frontier.push_back(&child);
      const std::string folded = FoldPath(child.image_path);
      if (child.image_path.empty() || (!root.empty() && folded.starts_with(root))) continue;
      if (seen.insert(folded).second && out.size() < kMaxDescendantImages)
        out.push_back(child.image_path);
    }
  }
  return out;
}

// `rules` with the descendant images added to the named apps, so the firewall
// treats each as its parent's rule does.
inline Rules WithDescendants(Rules rules, const std::vector<std::string>& descendants) {
  for (const auto& image : descendants) {
    if (!Names(rules, image)) rules.app_paths.push_back(image);
  }
  return rules;
}

// ---------------------------------------------------------------------------
// The hosts routed locally, as networks.
// ---------------------------------------------------------------------------

// One IPv4 network, host order.
struct V4Network {
  uint32_t network = 0;
  uint8_t prefix = 32;
  bool Contains(uint32_t addr) const {
    const uint32_t mask = prefix == 0 ? 0u : (0xFFFFFFFFu << (32 - prefix));
    return (addr & mask) == (network & mask);
  }
};

// An IPv4 address or network ("192.0.2.7", "198.51.100.0/24"); nothing for a
// name, an IPv6 one or anything that does not parse.
inline std::optional<V4Network> ParseV4Network(std::string_view text) {
  std::string_view addr = text;
  int prefix = 32;
  if (const size_t slash = text.find('/'); slash != std::string_view::npos) {
    addr = text.substr(0, slash);
    const std::string_view length = text.substr(slash + 1);
    if (length.empty() || length.size() > 2) return std::nullopt;
    prefix = 0;
    for (char c : length) {
      if (c < '0' || c > '9') return std::nullopt;
      prefix = prefix * 10 + (c - '0');
    }
    if (prefix > 32) return std::nullopt;
  }
  uint32_t value = 0;
  int octets = 0;
  int octet = -1;
  for (size_t i = 0; i <= addr.size(); ++i) {
    if (i == addr.size() || addr[i] == '.') {
      if (octet < 0 || octet > 255) return std::nullopt;
      value = (value << 8) | static_cast<uint32_t>(octet);
      ++octets;
      octet = -1;
      continue;
    }
    if (addr[i] < '0' || addr[i] > '9') return std::nullopt;
    octet = (octet < 0 ? 0 : octet * 10) + (addr[i] - '0');
    if (octet > 255) return std::nullopt;
  }
  if (octets != 4) return std::nullopt;
  return V4Network{value, static_cast<uint8_t>(prefix)};
}

// Whether `rules` route the IPv4 host `addr` (host order) locally.
inline bool RoutesLocally(const Rules& rules, uint32_t addr) {
  for (const auto& route : rules.bypass_routes) {
    if (const auto network = ParseV4Network(route); network && network->Contains(addr)) return true;
  }
  return false;
}

// ---------------------------------------------------------------------------
// The open connections a change of the rules must reset.
// ---------------------------------------------------------------------------

// One open TCP connection, IPv4 (the one family Windows can reset,
// SetTcpEntry), as the connection table reads it and the service places it.
struct Connection {
  uint32_t pid = 0;
  std::string image_path;
  uint32_t remote = 0;  // host order
  // The rest of the 4-tuple, host order, for the reset (SplitConnections.cpp).
  uint32_t local = 0;
  uint16_t local_port = 0;
  uint16_t remote_port = 0;
  // Its local address is the tun's: it runs through the tunnel. Otherwise it
  // runs on a physical interface.
  bool on_tun = false;
  // Loopback, or a local network the routes always leave to the LAN: on the
  // same path under every rule.
  bool local_destination = false;
};

// The connections, by index, that `before` -> `after` moves to a new path:
//   * a program now going out directly that runs through the tunnel, when the
//     driver moves its new sockets (`driverRedirects`): its reconnect leaves
//     the physical interface. Without the driver it would reconnect into the
//     tunnel, so it is left alone;
//   * a program now meant for the VPN that runs on a physical interface,
//     unless its host is routed locally under `after`: the firewall now holds
//     that path, and a reset turns a silent stall into a fast reconnect into
//     the tunnel (or, with no tunnel, the kill switch's refusal);
//   * the same for a host no longer routed locally.
// Our own images (`ownImages`, folded comparison) and local destinations are
// never reset.
inline std::vector<size_t> ConnectionsToReset(const Rules& before, const Rules& after,
                                              const std::vector<Connection>& connections,
                                              bool driverRedirects,
                                              const std::vector<std::string>& ownImages) {
  std::vector<size_t> out;
  if (before == after) return out;
  const auto own = [&](std::string_view image) {
    const std::string folded = FoldPath(image);
    for (const auto& path : ownImages) {
      if (FoldPath(path) == folded) return true;
    }
    return false;
  };
  for (size_t i = 0; i < connections.size(); ++i) {
    const Connection& c = connections[i];
    if (c.local_destination || c.image_path.empty() || own(c.image_path)) continue;
    const bool wasDirect = GoesDirect(before, c.image_path) || RoutesLocally(before, c.remote);
    const bool isDirect = GoesDirect(after, c.image_path) || RoutesLocally(after, c.remote);
    if (wasDirect == isDirect) continue;
    if (isDirect && c.on_tun && driverRedirects && GoesDirect(after, c.image_path)) out.push_back(i);
    if (!isDirect && !c.on_tun) out.push_back(i);
  }
  return out;
}

// ---------------------------------------------------------------------------
// The service's own copy: split_rules.json in its storage directory.
// ---------------------------------------------------------------------------

inline constexpr int kRulesFileVersion = 1;

inline std::string RulesToJson(const Rules& rules) {
  return nlohmann::json{{"version", kRulesFileVersion},
                        {"include_mode", rules.include_mode},
                        {"app_paths", rules.app_paths},
                        {"bypass_routes", rules.bypass_routes}}
      .dump();
}

// The rules a file holds; nothing for a file that does not parse or is of a
// version this build does not know, which the service reads as no rules.
inline std::optional<Rules> RulesFromJson(std::string_view text) {
  const nlohmann::json j = nlohmann::json::parse(text, nullptr, /*allow_exceptions=*/false);
  if (!j.is_object()) return std::nullopt;
  const auto version = j.find("version");
  if (version == j.end() || !version->is_number_integer() || version->get<int>() != kRulesFileVersion)
    return std::nullopt;
  Rules rules;
  try {
    if (auto it = j.find("include_mode"); it != j.end()) rules.include_mode = it->get<bool>();
    if (auto it = j.find("app_paths"); it != j.end()) rules.app_paths = it->get<std::vector<std::string>>();
    if (auto it = j.find("bypass_routes"); it != j.end())
      rules.bypass_routes = it->get<std::vector<std::string>>();
  } catch (const nlohmann::json::exception&) {
    return std::nullopt;
  }
  return rules;
}

}  // namespace urnw::split
