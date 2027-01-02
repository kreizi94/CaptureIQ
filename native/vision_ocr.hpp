#pragma once
#include <QImage>
#include <string>
#include <vector>
namespace captureiq {
struct OcrResult { bool ok{}; std::vector<std::string> lines; std::string error; };
#ifdef __APPLE__
OcrResult recognizeHud(const QImage& image);
#else
inline OcrResult recognizeHud(const QImage&){return {};}
#endif
}
