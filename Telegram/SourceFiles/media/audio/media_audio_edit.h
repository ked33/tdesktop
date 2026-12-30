#pragma once

#include "media/audio/media_audio.h"

namespace Media {

struct AudioEditResult {
	QByteArray content;
	VoiceWaveform waveform;
	crl::time duration = 0;
};

[[nodiscard]] AudioEditResult TrimAudioToRange(
	const QByteArray &content,
	crl::time from,
	crl::time till);

// Leaves the waveform empty: callers merge the parts' waveforms.
[[nodiscard]] AudioEditResult ConcatAudio(
	const QByteArray &first,
	const QByteArray &second);

} // namespace Media
