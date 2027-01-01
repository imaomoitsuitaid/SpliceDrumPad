-- Runs inside REAPER: a track with a melody and the plug-in; waits for the lyric to be typed (run.py); renders.
local dir = os.getenv("UT_DIR")
local function log(s) local f = io.open(dir .. "/reaper.log", "a"); f:write(s, "\n"); f:close() end
local function exists(n) local f = io.open(dir .. "/" .. n); if f then f:close() end; return f ~= nil end
local function touch(n) io.open(dir .. "/" .. n, "w"):close() end
local r = reaper
local track, item, fx
local function render(name)
  r.GetSetProjectInfo_String(0, "RENDER_FILE", dir, true)
  r.GetSetProjectInfo_String(0, "RENDER_PATTERN", name, true)
  r.GetSetProjectInfo_String(0, "RENDER_FORMAT", "ZXZhdxAAAQ==", true)
  r.GetSetProjectInfo(0, "RENDER_SETTINGS", 0, true); r.GetSetProjectInfo(0, "RENDER_BOUNDSFLAG", 0, true)
  r.GetSetProjectInfo(0, "RENDER_STARTPOS", 0, true); r.GetSetProjectInfo(0, "RENDER_ENDPOS", 12, true)
  r.GetSetProjectInfo(0, "RENDER_SRATE", 48000, true); r.GetSetProjectInfo(0, "RENDER_CHANNELS", 1, true)
  r.Main_OnCommand(42230, 0)
end
local function start()
  r.InsertTrackAtIndex(0, true); track = r.GetTrack(0, 0)
  item = r.CreateNewMIDIItemInProj(track, 1, 3, false)
  local take = r.GetActiveTake(item)
  for i, p in ipairs({ 60, 64, 67 }) do
    r.MIDI_InsertNote(take, false, false, r.MIDI_GetPPQPosFromProjTime(take, .5 + i * .5), r.MIDI_GetPPQPosFromProjTime(take, 1 + i * .5), 0, p, 100, true)
  end
  r.MIDI_Sort(take)
  fx = r.TrackFX_AddByName(track, "UTAU Track", false, -1)
  local _, name = r.TrackFX_GetFXName(track, fx, "")
  log("fx " .. fx .. " " .. name)
  r.TrackFX_Show(track, fx, 3); r.UpdateArrange()
end
local step, t = 0, r.time_precise()
local function loop()
  local now = r.time_precise()
  if step == 0 and now > t + 4 then start(); touch("ready"); step = 1
  elseif step == 1 and exists("typed") then
    -- a copy of the item four seconds later, rendered at once
    r.SelectAllMediaItems(0, false); r.SetMediaItemSelected(item, true)
    r.SetEditCurPos(5, false, false); r.Main_OnCommand(40698, 0); r.Main_OnCommand(42398, 0)
    log("items " .. r.CountTrackMediaItems(track)); step = 2; t = now
  elseif step == 2 and now > t + 4 then render("song"); step = 3; t = now
  elseif step == 3 and now > t + 1 then
    r.Main_SaveProjectEx(0, dir .. "/song.rpp", 0); r.Main_openProject("noprompt:" .. dir .. "/song.rpp"); step = 4; t = now
  elseif step == 4 and now > t + .3 then render("again"); step = 5; t = now
  elseif step == 5 and now > t + 1 then touch("done"); return end
  r.defer(loop)
end
loop()
