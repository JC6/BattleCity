// MAME supplies interleaved stereo PCM on the emulation thread. Schedule each
// block on the audio clock so a late display callback cannot interrupt playback.
const playingAudio = new Set();
let nextAudioTime = 0;
let averageLead = 0.08;
Module.clearGameAudio = function () {
    for (const source of playingAudio) {
        source.onended = null;
        source.stop();
        source.disconnect();
    }
    playingAudio.clear();
    nextAudioTime = 0;
};

window.jsmame_stream_sink_update = function (address, frames) {
    const context = Module.gameAudioContext;
    if (!frames || !context || context.state !== 'running' || Module.hostHold || document.hidden ||
        document.getElementById('display').dataset.menu === '1') return;

    const now = context.currentTime;
    // A catch-up burst must not cancel PCM already queued for the speakers.
    if (nextAudioTime - now > 0.16) return;
    // At an exact block boundary the next sample is due now. Refill the
    // lookahead only after a real interruption, or on first playback.
    if (!nextAudioTime || now - nextAudioTime > frames / context.sampleRate) {
        averageLead = 0.08;
        nextAudioTime = now + averageLead;
    } else
        nextAudioTime = Math.max(now, nextAudioTime);
    const buffer = context.createBuffer(2, frames, context.sampleRate);
    const left = buffer.getChannelData(0);
    const right = buffer.getChannelData(1);
    let index = address >>> 1;
    for (let i = 0; i < frames; i++) {
        left[i] = HEAP16[index++] / 32768;
        right[i] = HEAP16[index++] / 32768;
    }
    const source = context.createBufferSource();
    source.buffer = buffer;
    source.connect(context.destination);
    playingAudio.add(source);
    source.onended = () => {
        playingAudio.delete(source);
        source.disconnect();
    };
    // The device clock and the display clock can drift apart. Ignore short
    // bursts and keep normal playback at 1x. Correct sustained drift by at most 1%.
    averageLead += (nextAudioTime - now - averageLead) / 32;
    const excess = averageLead - Math.max(0.05, Math.min(0.11, averageLead));
    const rate = 1 + Math.max(-0.01, Math.min(0.01, excess / 2));
    if (rate !== 1) source.playbackRate.value = rate;
    source.start(nextAudioTime);
    nextAudioTime += buffer.duration / source.playbackRate.value;
};
