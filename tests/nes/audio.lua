-- Hash actual NES sound-register writes against the independently decoded
-- classic reference traces used by the project's platform tests.
local labels = {}
for line in io.lines(assert(os.getenv("BATTLECITY_LABELS"))) do
    local hex, name = line:match("^al (%x+) %._([%w_]+)$")
    if name then labels[name] = tonumber(hex,16) end
end
local file = assert(io.open(assert(os.getenv("BATTLECITY_GOLDENS")), "r"))
local source = file:read("*a")
file:close()
local cases = {}
for id, frames, hash, writes in source:gmatch("(0x%x+),(%d+),(0x%x+),(%d+)") do
    cases[#cases+1] = {id=tonumber(id), frames=tonumber(frames), hash=tonumber(hash), writes=tonumber(writes)}
end
assert(#cases==27,"missing reference audio traces")
local machine = manager.machine
local bus = machine.devices[":maincpu"].spaces.program
local index, warmup = 0, 90
-- Compare overlapping cues with the same channel's verified isolated writes.
-- Capture note changes only. The hashes above also include every mute write.
local isolated = {}
for _,case in ipairs(cases) do
    case.notes = {}
    isolated[case.id] = case.notes
end
local singles = #cases
local function mix_case(name, frames, channels, pause)
    cases[#cases+1] = {name=name, frames=frames, channels=channels, pause=pause, notes={}}
end
mix_case("motor + fire", 16, {[0]=15,[1]=17})
mix_case("fire + blast", 15, {[0]=15,[3]=10})
mix_case("two motors + fire", 16, {[0]=15,[1]=17,[3]=10})
mix_case("score", 3, {[1]=19,[3]=20})
mix_case("ending", 108, {[0]=24,[1]=25,[2]=26})
mix_case("pause + resume", 36, {[0]=15,[1]=17}, true)

local frame, hash, writes
local note = {}
local function check_mix(case)
    for f=1,case.frames do
        for ch=0,3 do
            local slot = case.channels[ch]
            local key = f*4+ch
            local got = case.notes[key]
            if case.pause and f>=6 and f<=16 then
                if f<16 then
                    -- Ten ticks of pause freeze the players and let only the pause cue play.
                    local expected = ch==1 and isolated[0][(f-5)*4+ch] or nil
                    assert(got==expected, "pause frame "..f.." channel "..ch)
                elseif ch<2 then
                    assert(got, "resume failed to retrigger channel "..ch)
                else
                    assert(not got, "unexpected resume voice")
                end
            else
                local tick = case.pause and f>16 and f-10 or f
                local expected = slot and isolated[slot][tick*4+ch]
                assert(got==expected, case.name.." frame "..f.." channel "..ch)
            end
        end
    end
end
local function mix(byte) hash = ((hash ~ byte) * 16777619) & 0xffffffff end
audio_tap = bus:install_write_tap(0x4000,0x400f,"cue_trace",function(addr, value, mask)
    if not frame then return end
    local reg = addr & 3
    mix(frame & 255); mix(frame >> 8); mix((addr-0x4000) >> 2); mix(reg); mix(value)
    note[reg+1] = value
    if reg==3 then
        writes=writes+1
        cases[index].notes[frame*4+((addr-0x4000)>>2)] = string.char(table.unpack(note))
    end
end)
local function tick()
    if warmup>0 then
        warmup=warmup-1
        -- Isolate the requested cue from the title demonstration's battle sounds.
        if warmup==0 then bus:write_u8(labels.custom,1) end
        return
    end
    if frame then
        local case = cases[index]
        if frame<case.frames then
            if case.pause and frame==5 then
                bus:write_u8(labels.audio_paused,1)
                bus:write_u8(labels.audio_commands,1)
            elseif case.pause and frame==15 then
                bus:write_u8(labels.audio_paused,0)
            end
            frame=frame+1
            return
        end
        if index<=singles then
            assert(writes==case.writes and hash==case.hash,
                string.format("slot %02X: expected %08X/%d, got %08X/%d",case.id,case.hash,case.writes,hash,writes))
        else
            check_mix(case)
        end
        frame=nil
        bus:write_u8(labels.audio_clear,1)
        return
    end
    index=index+1
    if index>#cases then
        print("BATTLECITY_AUDIO_OK 27 full APU register traces + 6 mixes")
        machine:exit()
        return
    end
    local case = cases[index]
    if case.id then
        bus:write_u8(labels.audio_commands+case.id,1)
    else
        for _,id in pairs(case.channels) do bus:write_u8(labels.audio_commands+id,1) end
        if case.name=="two motors + fire" then bus:write_u8(labels.audio_commands+18,1) end
    end
    frame,hash,writes=1,2166136261,0
end
audio_frames=emu.add_machine_frame_notifier(function()
    local ok,err=pcall(tick)
    if not ok then
        print("BATTLECITY_AUDIO_FAILED",err)
        machine:exit()
    end
end)
