#pragma once

#include <expat.h>

#include <cstring>

#include "htmlEntities.h"

template <XML_CharacterDataHandler characters>
void XMLCALL htmlEntity(void* data, const XML_Char* text, const int length) {
  if (length < 3 || text[0] != '&' || text[length - 1] != ';') return;
  const char* value = lookupHtmlEntity(text, static_cast<size_t>(length));
  characters(data, value ? value : text, value ? static_cast<int>(strlen(value)) : length);
}
