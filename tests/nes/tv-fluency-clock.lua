-- Measure game time and pre-mixer PCM independently of the native frame profiler.
local first, windows, frame = nil, 0, 0
local frequency = emu.osd_ticks_per_second()

fluency_clock = emu.add_machine_frame_notifier(function()
    frame = frame + 1
    if windows == 3 or frame < 600 or frame % 8 ~= 0 then return end
    local wall = emu.osd_ticks() / frequency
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
        log:write(string.format('{"run":%d,"wall":%.4f,"emu":%.8f,"samples":%d,"sampleRate":%d,"frames":%d}\n',
            windows, wall - first.wall, emulated - first.emu, samples - first.samples, rate, frame - first.frame))
        log:close()
    end
    first = {wall = wall, emu = emulated, samples = samples, frame = frame}
end)
