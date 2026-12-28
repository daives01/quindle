"""Extract a C++ definition without depending on what follows it."""
import re

_tokens = re.compile(r"""//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])'|[{}]""", re.S)


def block(source, signature, semicolon=False):
    start = source.index(signature)
    depth = 0
    for token in _tokens.finditer(source, start):
        if token[0] == "{":
            depth += 1
        elif token[0] == "}":
            depth -= 1
            if depth == 0:
                return source[start:token.end() + int(semicolon)]
    raise ValueError(f"Unclosed block for {signature}")
