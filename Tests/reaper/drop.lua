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
      local acc = r.CreateTakeAudioAccessor(take)
      local buf = r.new_array(2000) buf.clear()
      r.GetAudioAccessorSamples(acc, 44100, 2, 0, 1000, buf)
      local peak = 0 for k = 1, 2000 do peak = math.max(peak, math.abs(buf[k])) end
      r.DestroyAudioAccessor(acc)
      line[#line+1] = string.format("%.3f+%.3f@%.3f v%.2f%s", at - first, len, r.GetMediaItemTakeInfo_Value(take, "D_STARTOFFS"), r.GetMediaItemInfo_Value(item, "D_VOL"), peak > 0.05 and "" or " SILENT")
    end
    out[#out+1] = { name = name, first = first, items = line, text = name .. ": " .. table.concat(line, ", ") }
    say("       " .. t + 1 .. " " .. out[#out].text .. "   first " .. tostring(first))
  end
  return out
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
    check(#t[2].items == 4 and t[2].items[2]:find("^0%.500%+0%.200@0%.000 v1%.00$") ~= nil and t[2].items[4]:find("^1%.500") ~= nil, "kick: 4 single hits in time")
    check(#t[3].items == 3 and t[3].items[2]:find("^1%.000%+0%.063@0%.000 v0%.50$") ~= nil and t[3].items[3]:find("^1%.063%+0%.150") ~= nil, "snare: a roll is two items, strength is the volume of the item")
    check(#t[4].items == 2 and t[4].items[1]:find("^0%.000%+1%.000@0%.000") ~= nil and t[4].items[2]:find("^1%.125%+0%.875@1%.125") ~= nil, "loop: cut where a step is off")
    check(math.abs(t[3].first - t[2].first - 0.5) < 0.0005 and math.abs(t[4].first - t[2].first) < 0.0005, "all tracks start together")
    local grid = r.SnapToGrid(0, t[2].first)
    check(t[2].first > 0.1 and math.abs(grid - t[2].first) < 0.0005, "at the mouse, on the grid: " .. string.format("%.3f", t[2].first))
    local silent = false for i = 2, 4 do silent = silent or t[i].text:find("SILENT") ~= nil end
    check(not silent, "every item makes a sound")
  end
  if #t > 1 then r.Main_OnCommand(40029, 0) wait(0.5) end
  check(r.CountTracks(0) == 1, "one undo takes it all back")
  say("       editor still open after the undo: " .. tostring(r.TrackFX_GetOpen(r.GetTrack(0, 0), 0)))
  r.TrackFX_Show(r.GetTrack(0, 0), 0, 3) wait(2)
  signal("drag2") waitFor("dropped2")
  t = tracks()
  check(#t == 2 and t[2].name == "Fill 1" and #t[2].items == 3, "the fill arrives as single cuts")
  say(bad == 0 and "ALL PASSED" or "FAILED")
end
local co = coroutine.create(function() wait(3) go() end)
local function loop()
  local ok, e = coroutine.resume(co)
  if not ok then say("ERROR " .. tostring(e)) end
  if ok and coroutine.status(co) ~= "dead" then r.defer(loop) else signal("done") end
end
loop()
