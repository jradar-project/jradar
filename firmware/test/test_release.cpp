// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// PC test for the signed list of a version. The folder in the first argument is made by
// firmware/test/release_files.sh with a key only for the test.
#include <cstdio>
#include <fstream>
#include <iterator>

#include "public_key.hpp"
#include "update/release.hpp"

#define CHECK(x) \
  do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); return 1; } } while (0)

using namespace update;

static std::string load(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), {}};
}
static Result readList(const std::string& s, Release& r) { return read(s.data(), s.size(), kPublicKeys, 1, r); }

int main(int, char** argv) {
  const std::string folder = argv[1];
  Release r;
  const std::string first = load(folder + "/release/v1/release.json"), second = load(folder + "/release/v2/release.json");
  CHECK(readList(first, r) == Result::Ok && r.version == 1 && r.name == "1.0.0" && r.files.size() == 2);
  CHECK(r.program.path == "v1/firmware.bin" && r.files[0].name == "a.bin" && r.files[0].path == "v1/a.bin" && r.files[0].size == 5);
  // sha256 of "aaaaa"
  CHECK(r.files[0].sha256[0] == 0xed && r.files[0].sha256[31] == 0xe2);
  // The second version refers to the file that did not change.
  CHECK(readList(second, r) == Result::Ok && r.version == 2 && r.files[0].path == "v1/a.bin" && r.files[1].path == "v2/b.bin");
  CHECK(r.changes.size() == 2 && r.changes[0].version == 2 && r.changes[0].text.size() == 2 && r.changes[1].text[0] == "First version.");
  // It was only for test devices.
  CHECK(load(folder + "/release/test.json") == second && load(folder + "/release/stable.json") == first);

  CHECK(cardName(r.files[0]) == "ED968E84.BIN" && cardName(r.files[0], "TMP") == "ED968E84.TMP" && listName(13) == "V0000013.JSN");
  CHECK(ownName("ED968E84.BIN") && ownName("ED968E84.TMP") && ownName("V0000013.JSN"));
  for (const char* s : {"routes.bin", "ROUTES.BIN", "PICTURES.BIN", "ED968E84.JPG", "V00000X3.JSN", "", "ED968E8.BIN", "aircraft.bin"}) CHECK(!ownName(s));

  // Every changed byte is noticed, in the signature as well as in the text.
  for (size_t i = 0; i < second.size(); i += i < 100 ? 1 : 37) {
    std::string bad = second;
    bad[i] ^= 1;
    CHECK(readList(bad, r) == Result::Signature && r.version == 0);
  }
  CHECK(readList("", r) == Result::Signature && readList(second.substr(0, 88), r) == Result::Signature);
  CHECK(readList(second.substr(0, second.size() - 1), r) == Result::Signature && readList(second + " ", r) == Result::Signature);
  CHECK(readList(second.substr(0, 89) + first.substr(89), r) == Result::Signature);
  // Another key.
  PublicKey other[1];
  memcpy(other, kPublicKeys, sizeof(other));
  other[0][64] ^= 1;
  CHECK(read(second.data(), second.size(), other, 1, r) == Result::Signature);

  // Signed, but not to be accepted.
  for (const char* name : {"newer", "board", "path", "slash", "big", "hash", "twice", "zero", "json"}) {
    const std::string s = load(folder + "/bad_" + name + ".json");
    CHECK(s.size() > 100);
    const Result want = !strcmp(name, "newer") ? Result::TooNew : !strcmp(name, "board") ? Result::Board : Result::Format;
    const Result got = readList(s, r);
    if (got != want) printf("%s: %d\n", name, int(got));
    CHECK(got == want);
  }
  printf("release tests passed\n");
}
