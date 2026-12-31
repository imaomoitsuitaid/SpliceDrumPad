-- REAPER with the plug-in: "WAV x lanes" is dragged onto the timeline by run.py; this looks at what arrives.
local r, dir = reaper, os.getenv("SDP_DIR")
local log = io.open(dir .. "/drop.log", "w")
local function say(s) log:write(s .. "\n") log:flush() end
local bad = 0
local function check(c, s) say((c and "[OK]   " or "[FAIL] ") .. s) if not c then bad = bad + 1 end end
local function exists(p) local f = io.open(p) if f then f:close() end return f ~= nil end
local last
local function look()                -- what REAPER sees under the mouse, whenever it changes
  local x, y = r.GetMousePosition()
  local under, what = r.GetThingFromPoint(x, y)
  local now = "'" .. tostring(what) .. "' " .. tostring(under)
  if now ~= last then say("       mouse " .. x .. "," .. y .. ": " .. now) last = now end
end
local function wait(sec) local e = r.time_precise() + sec while r.time_precise() < e do look() coroutine.yield() end end
local function signal(name) io.open(dir .. "/" .. name, "w"):close() end
local function waitFor(name) local e = r.time_precise() + 40 while not exists(dir .. "/" .. name) and r.time_precise() < e do look() coroutine.yield() end wait(1.5) end

local b = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/'
local function enc(s)
  return ((s:gsub('.', function(x) local v, c = '', x:byte() for i = 8, 1, -1 do v = v .. (c % 2^i - c % 2^(i-1) > 0 and '1' or '0') end return v end) .. '0000'):gsub('%d%d%d?%d?%d?%d?', function(x)
    if #x < 6 then return '' end local c = 0 for i = 1, 6 do c = c + (x:sub(i, i) == '1' and 2^(6-i) or 0) end c = math.floor(c) return b:sub(c+1, c+1) end) .. ({ '', '==', '=' })[#s % 3 + 1])
end

local function backwards(take) local ok, _, _, rev = r.PCM_Source_GetSectionInfo(r.GetMediaItemTake_Source(take)) return ok and rev end
local function file(take)
  local s = r.GetMediaItemTake_Source(take)
  while r.GetMediaSourceParent(s) do s = r.GetMediaSourceParent(s) end
  return r.GetMediaSourceFileName(s):match("[^/\\]+$")
end
-- the whole project as a 16 bit WAV, only this track (nil: all but the plug-in)
local function render(name, only, from)
  for t = 0, r.CountTracks(0) - 1 do r.SetMediaTrackInfo_Value(r.GetTrack(0, t), "B_MUTE", t == only and 0 or 1) end
  r.GetSetProjectInfo_String(0, "RENDER_FILE", dir, true) r.GetSetProjectInfo_String(0, "RENDER_PATTERN", name, true) r.GetSetProjectInfo_String(0, "RENDER_FORMAT", "ZXZhdxAAAQ==", true)
  r.GetSetProjectInfo(0, "RENDER_SETTINGS", 0, true) r.GetSetProjectInfo(0, "RENDER_BOUNDSFLAG", 0, true) r.GetSetProjectInfo(0, "RENDER_STARTPOS", from or 0, true) r.GetSetProjectInfo(0, "RENDER_ENDPOS", 6, true)
  r.GetSetProjectInfo(0, "RENDER_CHANNELS", 2, true) r.GetSetProjectInfo(0, "RENDER_SRATE", 44100, true)
  r.Main_OnCommand(42230, 0) wait(1)
  for t = 0, r.CountTracks(0) - 1 do r.SetMediaTrackInfo_Value(r.GetTrack(0, t), "B_MUTE", 0) end
end

local function tracks()
  local out = {}
  for t = 0, r.CountTracks(0) - 1 do
    local track = r.GetTrack(0, t)
    local _, name = r.GetSetMediaTrackInfo_String(track, "P_NAME", "", false)
    local line, first = {}, nil
    for i = 0, r.CountTrackMediaItems(track) - 1 do
      local item = r.GetTrackMediaItem(track, i)
      local take = r.GetActiveTake(item)
      local at, len = r.GetMediaItemInfo_Value(item, "D_POSITION"), r.GetMediaItemInfo_Value(item, "D_LENGTH")
      first = first or at
      line[#line+1] = string.format("%.3f+%.3f@%.3f v%.2f x%.3f%s %s", at - first, len, r.GetMediaItemTakeInfo_Value(take, "D_STARTOFFS"), r.GetMediaItemInfo_Value(item, "D_VOL"), r.GetMediaItemTakeInfo_Value(take, "D_PLAYRATE"), backwards(take) and " back" or "", file(take))
    end
    out[#out+1] = { name = name, first = first, items = line, text = name .. ": " .. table.concat(line, ", ") }
    say("       " .. t + 1 .. " " .. out[#out].text .. "   first " .. tostring(first))
  end
  return out
end

-- plays and returns the loudest peak of every track
local function heard(from, sec)
  local loud = {}
  r.SetEditCurPos(from, false, false) r.OnPlayButton()
  local e = r.time_precise() + sec
  while r.time_precise() < e do
    for t = 1, r.CountTracks(0) do loud[t] = math.max(loud[t] or 0, r.Track_GetPeakInfo(r.GetTrack(0, t - 1), 0)) end
    coroutine.yield()
  end
  r.OnStopButton() wait(0.3)
  local line = {} for t, v in ipairs(loud) do line[t] = string.format("%.2f", v) end
  say("       heard: " .. table.concat(line, " "))
  return loud
end

local function go()
  r.InsertTrackAtIndex(0, true)
  local track = r.GetTrack(0, 0)
  r.GetSetMediaTrackInfo_String(track, "P_NAME", "plug-in", true)
  local fx = r.TrackFX_AddByName(track, "Splice Drum Pad", false, 1)
  local f = io.open(dir .. "/state.xml") local xml = f:read("a") f:close()
  local state = string.pack("<I4I4", 0x21324356, #xml) .. xml .. "\0"
  local ok = r.TrackFX_SetNamedConfigParm(track, fx, "vst_chunk", enc(string.pack("<I4I4", #state, 1) .. state .. string.pack("<I4I4", 0, 0)))
  check(fx == 0 and ok, "plug-in loaded")
  wait(1)
  r.TrackFX_Show(track, 0, 3)
  wait(3)
  signal("drag1") waitFor("dropped1")
  local t = tracks()
  check(#t == 4 and t[2].name == "Kick" and t[3].name == "Snare" and t[4].name == "Top loop", "a new track per lane")
  if #t == 4 then
    -- 120 bpm: a 16th is 0.125 s
    check(#t[2].items == 4 and t[2].items[2]:find("^0%.500%+0%.200@0%.000 v1%.00 x1%.000 kick%.wav$") ~= nil and t[2].items[4]:find("^1%.500") ~= nil, "kick: 4 single hits in time")
    check(#t[3].items == 3 and t[3].items[2]:find("^1%.000%+0%.063@0%.000 v0%.50 x2%.000 snare%.wav$") ~= nil and t[3].items[3]:find("^1%.063%+0%.075") ~= nil, "snare: a roll is two items, strength is the volume of the item, an octave up is twice the speed")
    say(string.format("       volume %.4f colour %x, of the plug-in's track %x", r.GetMediaTrackInfo_Value(r.GetTrack(0, 2), "D_VOL"), math.floor(r.GetMediaTrackInfo_Value(r.GetTrack(0, 2), "I_CUSTOMCOLOR")), math.floor(r.GetMediaTrackInfo_Value(r.GetTrack(0, 0), "I_CUSTOMCOLOR"))))
    check(math.abs(r.GetMediaTrackInfo_Value(r.GetTrack(0, 2), "D_VOL") - 0.501) < 0.002 and math.floor(r.GetMediaTrackInfo_Value(r.GetTrack(0, 2), "I_CUSTOMCOLOR")) & 0x1000000 == 0, "volume of the lane is on the track, no colours")
    check(#t[4].items == 2 and t[4].items[1]:find("^0%.000%+1%.000@0%.000") ~= nil and t[4].items[2]:find("^1%.125%+0%.875@1%.350 v1%.00 x1%.200 top loop 100%.wav$") ~= nil, "loop: cut where a step is off, stretched, straight from the sample")
    check(math.abs(t[3].first - t[2].first - 0.5) < 0.0005 and math.abs(t[4].first - t[2].first) < 0.0005, "all tracks start together")
    local grid = r.SnapToGrid(0, t[2].first)
    check(t[2].first > 0.1 and math.abs(grid - t[2].first) < 0.0005, "at the mouse, on the grid: " .. string.format("%.3f", t[2].first))
    local loud = heard(t[2].first, 2.2)
    check(loud[2] > 0.1 and loud[3] > 0.1 and loud[4] > 0.1, "the new tracks sound")
    check(heard(t[2].first, 0.35)[1] < 0.001, "the plug-in is quiet meanwhile, so nothing sounds twice")      -- before its fill, which stays on, at the last beat
  end
  if #t == 4 then render("loop", 3) end
  if #t > 1 then r.Main_OnCommand(40029, 0) wait(0.5) end
  check(r.CountTracks(0) == 1, "one undo takes it all back")
  say("       editor still open after the undo: " .. tostring(r.TrackFX_GetOpen(r.GetTrack(0, 0), 0)))
  r.TrackFX_Show(r.GetTrack(0, 0), 0, 3) wait(2)
  signal("drag2") waitFor("dropped2")
  t = tracks()
  check(#t == 2 and t[2].name == "Fill 1" and #t[2].items == 3 and t[2].items[3]:find(" back top loop 100%.wav$") ~= nil, "the fill arrives as single cuts, the last one backwards")
  if #t == 2 then render("fill", 1) end
  do                                 -- the fade the plug-in gives to the cuts: which shape is the square of what is left?
    local f, n = io.open(dir .. "/dc.wav", "wb"), 44100
    f:write("RIFF" .. string.pack("<I4", 36 + n * 2) .. "WAVEfmt " .. string.pack("<I4I2I2I4I4I2I2", 16, 1, 1, 44100, 88200, 2, 16) .. "data" .. string.pack("<I4", n * 2) .. string.rep(string.pack("<i2", 16384), n)) f:close()
    r.InsertTrackAtIndex(r.CountTracks(0), false)
    local track = r.GetTrack(0, r.CountTracks(0) - 1)
    local item = r.AddMediaItemToTrack(track)
    r.SetMediaItemTake_Source(r.AddTakeToMediaItem(item), r.PCM_Source_CreateFromFile(dir .. "/dc.wav"))
    r.SetMediaItemInfo_Value(item, "D_LENGTH", 1) r.SetMediaItemInfo_Value(item, "D_FADEINLEN", 0) r.SetMediaItemInfo_Value(item, "D_FADEOUTLEN", 1)
    local fits = false
    for shape = 0, 6 do
      r.SetMediaItemInfo_Value(item, "C_FADEOUTSHAPE", shape) r.UpdateArrange()
      local a, v = r.CreateTrackAudioAccessor(track), {}
      for i, at in ipairs({ 0.25, 0.5, 0.75 }) do local b = r.new_array(2) b.clear() r.GetAudioAccessorSamples(a, 44100, 1, at, 1, b) v[i] = b[1] * 2 end
      r.DestroyAudioAccessor(a)
      say(string.format("       fade shape %d: %.3f %.3f %.3f", shape, v[1], v[2], v[3]))
      if shape == 2 then fits = math.abs(v[1] - 0.5625) < 0.02 and math.abs(v[2] - 0.25) < 0.02 and math.abs(v[3] - 0.0625) < 0.02 end
    end
    check(fits, "shape 2 of a fade out falls like the fade of the cuts")
    r.DeleteTrack(track)
  end
  -- on tracks that are there: two for three sounds, dropped on the track of the plug-in
  if #t == 2 then r.DeleteTrack(r.GetTrack(0, 1)) end
  for i, name in ipairs({ "A", "B" }) do r.InsertTrackAtIndex(i, true) r.GetSetMediaTrackInfo_String(r.GetTrack(0, i), "P_NAME", name, true) end
  r.Undo_OnStateChange("two tracks") wait(0.5)
  signal("drag3") waitFor("dropped3")
  t = tracks()
  check(#t == 4 and #t[1].items == 0 and t[2].name == "A" and t[2].text:find("kick.wav") ~= nil and t[3].name == "B" and t[3].text:find("snare.wav") ~= nil and t[4].name == "Top loop" and #t[4].items == 2, "existing tracks from there down, not the one of the plug-in, a new one for the rest")
  check(#t == 4 and r.GetMediaTrackInfo_Value(r.GetTrack(0, 2), "D_VOL") == 1 and t[3].text:find("v0%.50 .*v0%.25 ") ~= nil, "the fader stays, the volume is on the items")
  if #t > 3 then r.Main_OnCommand(40029, 0) wait(0.5) end
  check(r.CountTracks(0) == 3 and r.CountMediaItems(0) == 0, "one undo")
  for i, name in ipairs({ "snare", "Kick" }) do r.GetSetMediaTrackInfo_String(r.GetTrack(0, i), "P_NAME", name, true) end
  signal("drag4") waitFor("dropped4")
  t = tracks()
  check(#t == 4 and t[2].text:find("snare.wav") ~= nil and #t[2].items == 3 and t[3].text:find("kick.wav") ~= nil and #t[3].items == 4 and t[4].name == "Top loop", "by name if the track is named like a sound")
  -- MIDI on the track of the plug-in, to items: a looped item of one bar, two times, from the second bar on
  while r.CountTracks(0) > 1 do r.DeleteTrack(r.GetTrack(0, 1)) end
  local item = r.CreateNewMIDIItemInProj(r.GetTrack(0, 0), 2, 4, false)
  local take = r.GetActiveTake(item)
  local function note(qn, len, pitch, vel, muted) r.MIDI_InsertNote(take, false, muted or false, r.MIDI_GetPPQPosFromProjQN(take, 4 + qn), r.MIDI_GetPPQPosFromProjQN(take, 4 + qn + len), 0, pitch, vel, true) end
  note(0, 0.25, 36, 127) note(1.5, 0.25, 36, 64) note(1, 0.25, 37, 127) note(2, 0.25, 36, 127, true)
  note(0, 0.25, 60, 127) note(0.25, 0.25, 61, 127) note(1, 0.25, 66, 127)
  r.MIDI_Sort(take)
  r.SetMediaItemInfo_Value(item, "B_LOOPSRC", 1) r.SetMediaItemInfo_Value(item, "D_LENGTH", 4)
  r.Undo_OnStateChange("MIDI") wait(0.5)
  signal("drag5") waitFor("dropped5")
  t = tracks()
  check(#t == 4 and t[2].name == "Kick" and t[3].name == "Snare" and t[4].name == "Top loop", "MIDI to tracks: a new track per sound that has notes, below the plug-in")
  if #t == 4 then
    check(math.abs(t[2].first - 2) < 0.001 and #t[2].items == 4 and t[2].items[2]:find("^0%.750.* v0%.50 ") ~= nil and t[2].items[3]:find("^2%.000") ~= nil and t[2].items[4]:find("^2%.750") ~= nil, "kick: where the notes are, also in the repeat of the item, not the muted one")
    check(math.abs(t[3].first - 2.5) < 0.001 and #t[3].items == 2, "snare")
    check(math.abs(t[4].first - 2) < 0.001 and #t[4].items == 4 and t[4].items[1]:find("^0%.000%+0%.250@0%.000") ~= nil and t[4].items[2]:find("^0%.500%+0%.125@0%.900") ~= nil, "loop: the 16ths of the notes, two in a row in one item")
    check(r.GetMediaItemInfo_Value(item, "B_MUTE") == 1, "the MIDI item is muted")
    local loud = heard(2, 1)
    check(loud[1] < 0.001 and loud[2] > 0.1 and loud[3] > 0.1, "only the new tracks sound")
    r.Main_OnCommand(40029, 0) wait(0.5)
  end
  check(r.CountTracks(0) == 1 and r.CountMediaItems(0) == 1 and r.GetMediaItemInfo_Value(r.GetMediaItem(0, 0), "B_MUTE") == 0, "one undo takes it back, the MIDI plays again")
  -- "Only on MIDI": one note from 2.3 s to 4.3 s, off the grid
  r.DeleteTrackMediaItem(r.GetTrack(0, 0), r.GetMediaItem(0, 0))
  item = r.CreateNewMIDIItemInProj(r.GetTrack(0, 0), 2, 6, false) take = r.GetActiveTake(item)
  local function ppq(t) return r.MIDI_GetPPQPosFromProjTime(take, t) end
  r.MIDI_InsertNote(take, false, false, ppq(2.3), ppq(4.3), 0, 62, 100, true) r.MIDI_Sort(take)
  signal("drag6") waitFor("dropped6")
  local function meter(from, sec)              -- what the meter shows, for the log
    r.SetEditCurPos(from, false, false) r.OnPlayButton()
    local e, line = r.time_precise() + sec, {}
    while r.time_precise() < e do line[#line+1] = string.format("%.2f:%.2f", r.GetPlayPosition(), r.Track_GetPeakInfo(r.GetTrack(0, 0), 0)) wait(0.05) end
    r.OnStopButton() wait(1) say("       meter " .. table.concat(line, " "))
  end
  meter(2.65, 0.9) meter(4.4, 0.7)
  render("note", 0) render("note-middle", 0, 2.65) render("note-after", 0, 4.4)        -- run.py looks at them
  say(bad == 0 and "ALL PASSED" or "FAILED")
end
local co = coroutine.create(function() wait(3) go() end)
local function loop()
  local ok, e = coroutine.resume(co)
  if not ok then say("ERROR " .. tostring(e)) end
  if ok and coroutine.status(co) ~= "dead" then r.defer(loop) else signal("done") end
end
loop()
