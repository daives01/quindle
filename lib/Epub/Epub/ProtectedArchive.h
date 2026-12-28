#pragma once
#include <ContentProtection.h>

class ZipFile;
namespace freeink::content {
std::unique_ptr<ContentDecryptor> openProtectedBook(const std::string& epubPath, std::string& err, ZipFile& archive);
}
