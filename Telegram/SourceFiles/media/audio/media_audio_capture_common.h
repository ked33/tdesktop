#pragma once

namespace Media::Capture {

struct Result {
	QByteArray bytes;
	VoiceWaveform waveform;
	crl::time duration = 0;
	bool video = false;
};

} // namespace Media::Capture
