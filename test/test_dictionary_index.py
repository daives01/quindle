"""Exercise the production StarDict sidecar builder and lookup against the in-memory card."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "src/util/Dictionary.cpp").read_text()
header = (root / "src/util/Dictionary.h").read_text().removeprefix("#pragma once").replace(" private:", " public:")

harness = r"""
#include <cassert>
#include <Arduino.h>
#include <Logging.h>
#include <StringUtils.h>
namespace HalMemory {
struct Heap { size_t freeBytes, largestBlockBytes; };
Heap getDefaultHeap() { return {100000, 100000}; }
}
""" + header + source[source.index("constexpr uint32_t DEFINITION_HEAP"):source.index("// Word characters")] + \
    source[source.index("bool DictEntryList::appendUnique"):source.index("bool Dictionary::open(")] + \
    source[source.index("bool Dictionary::buildPath"):source.index("bool Dictionary::readDefinition")] + r"""
void add(std::string& data, const std::string& word, unsigned ordinal, bool synonym = false) {
  data += word;
  data += '\0';
  for (int shift = 24; shift >= 0; shift -= 8) data += char(ordinal >> shift);
  if (!synonym) data.append("\0\0\0\1", 4);
}

int main() {
  for (bool sorted : {true, false}) {
    std::string idx, syn;
    for (int i = 0; i < 768; ++i) {
      const bool match = sorted ? (i == 255 || i == 256) : (i == 3 || i == 767);
      add(idx, match ? "Alpha" : (i < 255 ? "aardvark" : "zulu"), i);
    }
    add(syn, "zulu", 0, true);
    add(syn, "alias", 512, true);
    fake::add("/d.idx", idx);
    fake::add("/d.syn", syn);
    Dictionary d;
    d.basePath = "/d";
    d.hasSyn = true;
    assert(d.buildIndex() && !d.needsIndex());
    Dictionary::LookupSession session;
    assert(d.openSession(session) && session.sorted == sorted);
    DictEntryList entries;
    bool error = false;
    d.locateAll(session, "alpha", entries, &error);
    assert(!error && entries.size() == 2);
    assert(entries.at(0).location.offset == (sorted ? 255 : 3));
    assert(entries.at(1).location.offset == (sorted ? 256 : 767));
    entries.clear();
    assert(d.locateSynonyms(session, "alias", entries, &error));
    assert(!error && entries.front().location.offset == 512);
  }
}
"""
with tempfile.TemporaryDirectory() as directory:
    binary = Path(directory) / "index"
    subprocess.run(["c++", "-std=c++20", "-Itest/library_builder/stubs", "-Ilib/Serialization",
                    "-Isrc/util", "-x", "c++", "-", "-o", binary], cwd=root, input=harness, text=True, check=True)
    subprocess.run([binary], check=True)
