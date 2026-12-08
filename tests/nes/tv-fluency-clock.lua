-- Measure elapsed game time and pre-mixer PCM over three wall-clock windows.
local first, windows, frame = nil, 0, 0
local frequency = emu.osd_ticks_per_second()

fluency_clock = emu.add_machine_frame_notifier(function()
    frame = frame + 1
    if windows == 3 or frame < 600 or frame % 8 ~= 0 then return end
    if not first then
        local ready = io.open(directory .. "/tv-fluency-ready", "r")
        if not ready then return end
        ready:close()
    end
    -- The pinned Android libc++ high_resolution_clock uses CLOCK_MONOTONIC.
    local ticks = emu.osd_ticks()
    local wall = ticks / frequency
    local stamp = math.floor(ticks * (1000000000 / frequency) + 0.5)
    if first and wall - first.wall < 30 then return end

    local wav = assert(io.open(directory .. "/tv-fluency.wav", "rb"))
    local header = assert(wav:read(44))
    assert(header:sub(1, 4) == "RIFF" and header:sub(37, 40) == "data")
    local channels, rate = string.unpack("<I2I4", header, 23)
    local stride = string.unpack("<I2", header, 33)
    assert(channels >= 1 and stride >= channels and rate > 0)
    local samples = (wav:seek("end") - 44) // stride
    wav:close()

    local emulated = manager.machine.time:as_double()
    if first then
        windows = windows + 1
        local log = assert(io.open(directory .. "/tv-fluency-clock.jsonl", "a"))
        log:write(string.format('{"run":%d,"startNs":%d,"endNs":%d,"wall":%.4f,"emu":%.8f,"startSample":%d,"endSample":%d,"samples":%d,"sampleRate":%d,"frames":%d,"battleFrames":%d,"sceneEvents":%d}\n',
            windows, first.stamp, stamp, wall - first.wall, emulated - first.emu, first.samples, samples,
            samples - first.samples, rate, frame - first.frame,
            fluency_battle_frames - first.battle, fluency_events - first.events))
        log:close()
    end
    first = {stamp = stamp, wall = wall, emu = emulated, samples = samples, frame = frame,
             battle = fluency_battle_frames, events = fluency_events}
end)
