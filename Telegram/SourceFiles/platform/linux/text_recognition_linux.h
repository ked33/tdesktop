#pragma once

#include "platform/platform_text_recognition.h"

namespace Platform {
namespace TextRecognition {

inline bool IsAvailable() {
	return false;
}

inline Result RecognizeText(const QImage &image) {
	return {};
}

} // namespace TextRecognition
} // namespace Platform