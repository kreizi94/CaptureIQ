#pragma once
#include <QImage>
#include <string>
#include <vector>
#include "../src/highlight_detection.hpp"
namespace captureiq {
struct OcrResult { bool ok{}; std::vector<std::string> lines; std::string error; std::vector<clipcore::OcrBox> boxes; };
#ifdef __APPLE__
OcrResult recognizeHud(const QImage& image);
#else
inline OcrResult recognizeHud(const QImage&){return {};}
#endif
}
