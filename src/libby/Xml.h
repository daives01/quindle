#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

// A small XML tree for ADEPT messages. Names keep their prefix as written.
namespace libby::xml {

struct Node {
  std::string name;  // empty: a text node
  std::string text;
  std::vector<std::pair<std::string, std::string>> attributes;
  std::vector<Node> children;

  Node() = default;
  explicit Node(std::string elementName) : name(std::move(elementName)) {}
  Node(std::string elementName, const std::string& content);

  bool isText() const { return name.empty(); }
  Node& attribute(const std::string& key, const std::string& value);
  const std::string* findAttribute(const char* key) const;
  void add(const std::string& elementName, const std::string& content) { children.emplace_back(elementName, content); }
  // Trimmed text of this element and everything inside it.
  std::string content() const;
};

constexpr size_t MAX_BYTES = 256 * 1024;
constexpr size_t MAX_DEPTH = 32;
constexpr size_t MAX_NODES = 4000;

// Null for malformed or oversized input and for any document type declaration.
std::unique_ptr<Node> parse(const char* data, size_t size);
inline std::unique_ptr<Node> parse(const std::string& text) { return parse(text.data(), text.size()); }

// True when the name without its prefix is `local`.
bool isNamed(const Node& node, const char* local);
// Depth first, starting with `node` itself. The prefix is ignored.
Node* find(Node& node, const char* local);
const Node* find(const Node& node, const char* local);
const Node* child(const Node& node, const char* local);
// Removes the first match below `root` and returns its text.
bool take(Node& root, const char* local, std::string& text);

std::string serialize(const Node& root);

// The byte form that ADEPT signatures cover. False if a string is too long for it.
bool canonicalize(const Node& root, std::string& out);

}  // namespace libby::xml
