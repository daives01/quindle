#include "Xml.h"

#include <Memory.h>
#include <expat.h>

#include <algorithm>
#include <cstring>

namespace libby::xml {

namespace {

constexpr size_t MAX_ATTRIBUTES = 32;

const char* localName(const std::string& name) {
  const size_t colon = name.find(':');
  return name.c_str() + (colon == std::string::npos ? 0 : colon + 1);
}

std::string trim(const std::string& text) {
  constexpr char SPACES[] = " \t\r\n\f\v";
  const size_t first = text.find_first_not_of(SPACES);
  if (first == std::string::npos) return {};
  return text.substr(first, text.find_last_not_of(SPACES) - first + 1);
}

struct Builder {
  XML_Parser parser = nullptr;
  Node top;
  std::vector<Node*> open;
  size_t nodes = 0;
  bool failed = false;

  void fail() {
    failed = true;
    XML_StopParser(parser, XML_FALSE);
  }

  static void XMLCALL start(void* user, const XML_Char* name, const XML_Char** attributes) {
    auto& self = *static_cast<Builder*>(user);
    if (self.failed) return;
    if (self.open.size() > MAX_DEPTH || ++self.nodes > MAX_NODES) return self.fail();
    // The parent's vector may move, but only its finished children are in it:
    // `open` points at the parents of this node, never at its siblings.
    Node& node = self.open.back()->children.emplace_back(std::string(name));
    for (size_t i = 0; attributes[i]; i += 2) {
      if (i / 2 >= MAX_ATTRIBUTES) return self.fail();
      node.attributes.emplace_back(attributes[i], attributes[i + 1]);
    }
    self.open.push_back(&node);
  }

  static void XMLCALL end(void* user, const XML_Char*) {
    auto& self = *static_cast<Builder*>(user);
    if (!self.failed) self.open.pop_back();
  }

  static void XMLCALL characters(void* user, const XML_Char* text, const int length) {
    auto& self = *static_cast<Builder*>(user);
    if (self.failed) return;
    auto& siblings = self.open.back()->children;
    if (siblings.empty() || !siblings.back().isText()) {
      if (++self.nodes > MAX_NODES) return self.fail();
      siblings.emplace_back();
    }
    siblings.back().text.append(text, static_cast<size_t>(length));
  }

  static void XMLCALL doctype(void* user, const XML_Char*, const XML_Char*, const XML_Char*, int) {
    static_cast<Builder*>(user)->fail();
  }
};

void collect(const Node& node, std::string& out) {
  if (node.isText()) out += node.text;
  for (const Node& c : node.children) collect(c, out);
}

void escape(const std::string& text, const bool quoted, std::string& out) {
  for (const char c : text) {
    if (c == '&') {
      out += "&amp;";
    } else if (c == '<') {
      out += "&lt;";
    } else if (c == '>') {
      out += "&gt;";
    } else if (c == '"' && quoted) {
      out += "&quot;";
    } else if (c == '\r' || (quoted && (c == '\n' || c == '\t'))) {
      // A parser would otherwise fold these into spaces or line feeds.
      out += c == '\r' ? "&#13;" : c == '\n' ? "&#10;" : "&#9;";
    } else {
      out += c;
    }
  }
}

void write(const Node& node, std::string& out) {
  if (node.isText()) return escape(node.text, false, out);
  out.append("<").append(node.name);
  for (const auto& [key, value] : node.attributes) {
    out.append(" ").append(key).append("=\"");
    escape(value, true, out);
    out += '"';
  }
  if (node.children.empty()) {
    out += "/>";
    return;
  }
  out += '>';
  for (const Node& c : node.children) write(c, out);
  out.append("</").append(node.name).append(">");
}

enum Tag : char { NAMESPACE = 1, CHILDREN = 2, END = 3, TEXT = 4, ATTRIBUTE = 5 };

// Declarations in scope, innermost last. The default namespace has no prefix.
using Scope = std::vector<std::pair<std::string, const std::string*>>;

const std::string* resolve(const Scope& scope, const std::string& prefix) {
  const auto it = std::find_if(scope.rbegin(), scope.rend(), [&](const auto& entry) { return entry.first == prefix; });
  return it == scope.rend() ? nullptr : it->second;
}

bool put(const std::string& text, std::string& out) {
  if (text.size() > 0xFFFF) return false;
  out += static_cast<char>(text.size() >> 8);
  out += static_cast<char>(text.size() & 0xFF);
  out += text;
  return true;
}

bool canonicalize(const Node& node, Scope& scope, std::string& out) {
  if (node.isText()) {
    const std::string text = trim(node.text);
    if (text.empty()) return true;
    out += TEXT;
    return put(text, out);
  }

  const size_t outer = scope.size();
  std::vector<const std::pair<std::string, std::string>*> attributes;
  for (const auto& attribute : node.attributes) {
    if (attribute.first == "xmlns") {
      scope.emplace_back("", &attribute.second);
    } else if (attribute.first.rfind("xmlns:", 0) == 0) {
      scope.emplace_back(attribute.first.substr(6), &attribute.second);
    } else {
      attributes.push_back(&attribute);
    }
  }

  const size_t colon = node.name.find(':');
  const std::string prefix = colon == std::string::npos ? "" : node.name.substr(0, colon);
  const std::string* uri = resolve(scope, prefix);
  if (uri || !prefix.empty()) {
    out += NAMESPACE;
    if (!put(uri ? *uri : std::string(), out)) return false;
  }
  if (!put(localName(node.name), out)) return false;

  std::sort(attributes.begin(), attributes.end(), [](const auto* a, const auto* b) { return a->first < b->first; });
  for (const auto* attribute : attributes) {
    out += ATTRIBUTE;
    if (!put("", out) || !put(attribute->first, out) || !put(attribute->second, out)) return false;
  }
  out += CHILDREN;
  for (const Node& c : node.children) {
    if (!canonicalize(c, scope, out)) return false;
  }
  out += END;
  scope.resize(outer);
  return true;
}

bool takeBelow(Node& node, const char* local, std::string& text) {
  for (auto it = node.children.begin(); it != node.children.end(); ++it) {
    if (isNamed(*it, local)) {
      text = it->content();
      node.children.erase(it);
      return true;
    }
    if (takeBelow(*it, local, text)) return true;
  }
  return false;
}

}  // namespace

Node::Node(std::string elementName, const std::string& content) : name(std::move(elementName)) {
  if (content.empty()) return;
  children.emplace_back();
  children.back().text = content;
}

Node& Node::attribute(const std::string& key, const std::string& value) {
  attributes.emplace_back(key, value);
  return *this;
}

const std::string* Node::findAttribute(const char* key) const {
  for (const auto& attribute : attributes) {
    if (attribute.first == key) return &attribute.second;
  }
  return nullptr;
}

std::string Node::content() const {
  std::string all;
  collect(*this, all);
  return trim(all);
}

std::unique_ptr<Node> parse(const char* data, const size_t size) {
  if (size == 0 || size > MAX_BYTES) return nullptr;
  Builder builder;
  builder.parser = XML_ParserCreate(nullptr);
  if (!builder.parser) return nullptr;
  const ScopedCleanup release{[&builder] { XML_ParserFree(builder.parser); }};
  builder.open.push_back(&builder.top);
  XML_SetUserData(builder.parser, &builder);
  XML_SetElementHandler(builder.parser, Builder::start, Builder::end);
  XML_SetCharacterDataHandler(builder.parser, Builder::characters);
  XML_SetStartDoctypeDeclHandler(builder.parser, Builder::doctype);
  const XML_Status status = XML_Parse(builder.parser, data, static_cast<int>(size), XML_TRUE);
  if (status != XML_STATUS_OK || builder.failed || builder.top.children.size() != 1) return nullptr;
  return makeUniqueNoThrow<Node>(std::move(builder.top.children.front()));
}

bool isNamed(const Node& node, const char* local) { return !node.isText() && strcmp(localName(node.name), local) == 0; }

const Node* find(const Node& node, const char* local) {
  if (isNamed(node, local)) return &node;
  for (const Node& c : node.children) {
    if (const Node* match = find(c, local)) return match;
  }
  return nullptr;
}

Node* find(Node& node, const char* local) { return const_cast<Node*>(find(static_cast<const Node&>(node), local)); }

const Node* child(const Node& node, const char* local) {
  for (const Node& c : node.children) {
    if (isNamed(c, local)) return &c;
  }
  return nullptr;
}

bool take(Node& root, const char* local, std::string& text) { return takeBelow(root, local, text); }

std::string serialize(const Node& root) {
  std::string out = "<?xml version=\"1.0\"?>\n";
  write(root, out);
  return out;
}

bool canonicalize(const Node& root, std::string& out) {
  out.clear();
  Scope scope;
  return canonicalize(root, scope, out);
}

}  // namespace libby::xml
