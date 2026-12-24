// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// The signed list that describes one version: the program and the card files it was
// tested with. Made by firmware/tools/release.py, described in docs/UPDATES.md.
// No Arduino code, tested on the PC with the same crypto library.
#pragma once

#include <ArduinoJson.h>
#include <psa/crypto.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace update {

constexpr int kFormat = 1;
constexpr const char* kBoard = "JC2432W328C";
constexpr size_t kMaxListSize = 12000;
constexpr uint32_t kMaxProgram = 0x1F0000;  // firmware/partitions.csv
constexpr uint32_t kMaxFile = 64u << 20;
constexpr size_t kMaxFiles = 16;

using PublicKey = uint8_t[65];  // point on P-256: 4, x, y

struct Item {
  std::string name;  // "routes.bin"
  std::string path;  // below the base address: "v12/routes.bin"
  uint32_t size = 0;
  uint8_t sha256[32] = {};
};
struct Change {
  int version = 0;
  std::string name;               // "1.3.0"
  std::vector<std::string> text;  // short sentences
};
struct Release {
  int version = 0;  // counts up by one
  std::string name, date;
  Item program;
  std::vector<Item> files;
  std::vector<Change> changes;  // newest first
};

enum class Result {
  Ok,
  Signature,  // not from us, or damaged
  Format,     // signed, but not understood
  TooNew,     // made for a program that knows more
  Board
};

// "text": 88 characters of base64 with the signature, a line feed, then the JSON
// that was signed.
inline bool verify(const char* text, size_t size, const PublicKey* keys, size_t keyCount) {
  constexpr size_t kLine = 88;
  if (size < kLine + 2 || text[kLine] != '\n') return false;
  uint8_t raw[66];
  auto value = [](char c) {
    return c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52
           : c == '+' ? 62 : c == '/' ? 63 : -1;
  };
  for (size_t i = 0, out = 0; i < kLine; i += 4, out += 3) {
    uint32_t bits = 0;
    for (size_t k = 0; k < 4; ++k) {
      const bool padding = i + k >= kLine - 2;  // 64 bytes end with "=="
      const int v = value(text[i + k]);
      if (padding ? text[i + k] != '=' : v < 0) return false;
      bits = bits << 6 | uint32_t(padding ? 0 : v);
    }
    raw[out] = uint8_t(bits >> 16);
    raw[out + 1] = uint8_t(bits >> 8);
    raw[out + 2] = uint8_t(bits);
  }
  if (psa_crypto_init() != PSA_SUCCESS) return false;
  for (size_t i = 0; i < keyCount; ++i) {
    psa_key_attributes_t a = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&a, PSA_KEY_TYPE_ECC_PUBLIC_KEY(PSA_ECC_FAMILY_SECP_R1));
    psa_set_key_usage_flags(&a, PSA_KEY_USAGE_VERIFY_MESSAGE);
    psa_set_key_algorithm(&a, PSA_ALG_ECDSA(PSA_ALG_SHA_256));
    psa_key_id_t id;
    if (psa_import_key(&a, keys[i], sizeof(PublicKey), &id) != PSA_SUCCESS) continue;
    const auto ok = psa_verify_message(id, PSA_ALG_ECDSA(PSA_ALG_SHA_256),
                                       reinterpret_cast<const uint8_t*>(text) + kLine + 1, size - kLine - 1, raw, 64);
    psa_destroy_key(id);
    if (ok == PSA_SUCCESS) return true;
  }
  return false;
}

// Signed or not: nothing from the list may lead to a place outside of our own.
inline bool validPath(const std::string& s) {
  if (s.empty() || s.size() > 60 || s[0] == '/' || s.find("..") != std::string::npos) return false;
  return std::all_of(s.begin(), s.end(), [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '/' || c == '_' || c == '-';
  });
}

inline bool readItem(JsonObjectConst o, uint32_t limit, Item& item) {
  item.name = o["name"] | "";
  item.path = o["path"] | "";
  item.size = o["size"] | 0u;
  const char* hex = o["sha256"] | "";
  if (!validPath(item.path) || !validPath(item.name) || item.name.find('/') != std::string::npos ||
      item.name.size() > 24 || !item.size || item.size > limit || strlen(hex) != 64) {
    return false;
  }
  for (int i = 0; i < 64; ++i) {
    const char c = hex[i];
    const int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
    if (v < 0) return false;
    item.sha256[i / 2] = uint8_t(item.sha256[i / 2] << 4 | v);
  }
  return true;
}

// Name on the card, from the content: the same file in two versions exists only once, and
// files of an old and a new version can be there together.
inline std::string cardName(const Item& item, const char* extension = "BIN") {
  char s[13];
  snprintf(s, sizeof(s), "%02X%02X%02X%02X.%.3s", item.sha256[0], item.sha256[1], item.sha256[2], item.sha256[3], extension);
  return s;
}
// The list of a version on the card. Written last: everything in it is there and checked.
inline std::string listName(int version) {
  char s[24];
  snprintf(s, sizeof(s), "V%07d.JSN", version);
  return s;
}

// Files that updates have made; everything else on the card belongs to the user.
inline bool ownName(const char* s) {
  if (strlen(s) != 12 || s[8] != '.') return false;
  if (s[0] == 'V' && !strcmp(s + 9, "JSN")) return std::all_of(s + 1, s + 8, [](char c) { return c >= '0' && c <= '9'; });
  return (!strcmp(s + 9, "BIN") || !strcmp(s + 9, "TMP")) &&
         std::all_of(s, s + 8, [](char c) { return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'); });
}

// Without checking the signature: only for lists that were checked before.
inline Result parse(const char* text, size_t size, Release& r) {
  r = {};
  if (size < 90) return Result::Format;
  JsonDocument doc;
  if (deserializeJson(doc, text + 89, size - 89)) return Result::Format;
  const int format = doc["format"] | 0;
  if (format > kFormat) return Result::TooNew;
  if (format != kFormat) return Result::Format;
  if (strcmp(doc["board"] | "", kBoard)) return Result::Board;
  r.version = doc["version"] | 0;
  r.name = doc["name"] | "";
  r.date = doc["date"] | "";
  if (r.version < 1 || r.name.empty() || !readItem(doc["program"], kMaxProgram, r.program)) return Result::Format;
  for (JsonObjectConst o : doc["files"].as<JsonArrayConst>()) {
    Item item;
    if (r.files.size() >= kMaxFiles || !readItem(o, kMaxFile, item)) return Result::Format;
    for (const auto& other : r.files) {
      if (other.name == item.name) return Result::Format;
    }
    r.files.push_back(std::move(item));
  }
  for (JsonObjectConst o : doc["changes"].as<JsonArrayConst>()) {
    Change c;
    c.version = o["version"] | 0;
    c.name = o["name"] | "";
    for (JsonVariantConst t : o["text"].as<JsonArrayConst>()) c.text.push_back(t | "");
    r.changes.push_back(std::move(c));
  }
  return Result::Ok;
}

inline Result read(const char* text, size_t size, const PublicKey* keys, size_t keyCount, Release& r) {
  r = {};
  if (size > kMaxListSize || !verify(text, size, keys, keyCount)) return Result::Signature;
  return parse(text, size, r);
}

}  // namespace update
