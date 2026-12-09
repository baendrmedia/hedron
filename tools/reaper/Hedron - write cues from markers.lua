--[[
Hedron: write cues from markers

Writes the MIDI that switches Hedron's parts at your markers, for the song the edit cursor is in.

  1. In Hedron, give the song its parts (Part 1 = Intro look, Part 2 = Verse look, ...).
  2. In REAPER, the song has a region named like the song in Hedron's setlist. Put a marker where each part starts:
       - unnamed markers are taken in order: the first is Part 1, the next Part 2, ...
       - a marker named exactly like a part ("Chorus 2") uses that part
       - a marker named with a number ("3", "#3", "3 chorus again") uses that part number, e.g. to go back to an earlier part
       - markers starting with "!" are ignored (stop markers)
  3. Put the edit cursor inside the song and run this action.

It reads the setlist straight from the Hedron plugin on the track named "Hedron" (or the first track with Hedron on it),
shows what it will write, then puts one MIDI item "Hedron parts - <song>" on that track: the song select (CC 23) and
the part's note at every marker. Flash pads are not written; add them by hand in the item. Flash notes already in the
song's item stay when it is written again.

Install: REAPER > Actions > Show action list > New action > Load ReaScript, pick this file. Give it a shortcut if you like.
]]

local r = reaper
local TITLE = "Hedron: write cues from markers"

-------------------------------------------------------------------------------------------------------------------
-- small helpers

local function msg (text) r.ShowMessageBox (text, TITLE, 0) end

local b64chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"
local b64index = {}
for i = 1, #b64chars do b64index[b64chars:sub (i, i)] = i - 1 end

local function b64decode (s)
  s = s:gsub ("[^%w%+/=]", "")
  local out, bits, nbits = {}, 0, 0
  for i = 1, #s do
    local c = s:sub (i, i)
    if c == "=" then break end
    local v = b64index[c]
    if v then
      bits = (bits << 6) | v
      nbits = nbits + 6
      if nbits >= 8 then
        nbits = nbits - 8
        out[#out + 1] = string.char ((bits >> nbits) & 0xff)
      end
    end
  end
  return table.concat (out)
end

-- a compact JSON reader (objects, arrays, strings, numbers, true/false/null)
local function jsonDecode (str)
  local pos = 1
  local function ws () pos = str:find ("[^ \t\r\n]", pos) or #str + 1 end
  local value
  local function str_ ()
    local out, i = {}, pos + 1
    while true do
      local c = str:sub (i, i)
      if c == "" then error ("unterminated string") end
      if c == '"' then pos = i + 1; return table.concat (out) end
      if c == "\\" then
        local n = str:sub (i + 1, i + 1)
        local map = { n = "\n", t = "\t", r = "\r", b = "\b", f = "\f", ['"'] = '"', ["\\"] = "\\", ["/"] = "/" }
        if n == "u" then
          local code = tonumber (str:sub (i + 2, i + 5), 16) or 63
          out[#out + 1] = utf8.char (code)
          i = i + 6
        else
          out[#out + 1] = map[n] or n
          i = i + 2
        end
      else
        local j = str:find ('["\\]', i) or #str + 1
        out[#out + 1] = str:sub (i, j - 1)
        i = j
      end
    end
  end
  function value ()
    ws ()
    local c = str:sub (pos, pos)
    if c == "{" then
      local obj = {}
      pos = pos + 1; ws ()
      if str:sub (pos, pos) == "}" then pos = pos + 1; return obj end
      while true do
        ws ()
        local k = str_ (); ws ()
        pos = pos + 1          -- :
        obj[k] = value (); ws ()
        local d = str:sub (pos, pos); pos = pos + 1
        if d == "}" then return obj end
      end
    elseif c == "[" then
      local arr = {}
      pos = pos + 1; ws ()
      if str:sub (pos, pos) == "]" then pos = pos + 1; return arr end
      while true do
        arr[#arr + 1] = value (); ws ()
        local d = str:sub (pos, pos); pos = pos + 1
        if d == "]" then return arr end
      end
    elseif c == '"' then
      return str_ ()
    elseif str:sub (pos, pos + 3) == "true" then pos = pos + 4; return true
    elseif str:sub (pos, pos + 4) == "false" then pos = pos + 5; return false
    elseif str:sub (pos, pos + 3) == "null" then pos = pos + 4; return nil
    else
      local num = str:match ("^-?%d+%.?%d*[eE]?[-+]?%d*", pos)
      pos = pos + #num
      return tonumber (num)
    end
  end
  return value ()
end

local function lower (s) return (s or ""):lower ():gsub ("^%s+", ""):gsub ("%s+$", "") end

-------------------------------------------------------------------------------------------------------------------
-- find Hedron and read its show

local function findHedronTrack ()
  local fallback
  for i = 0, r.CountTracks (0) - 1 do
    local tr = r.GetTrack (0, i)
    local _, name = r.GetTrackName (tr)
    local _, chunk = r.GetTrackStateChunk (tr, "", false)
    local has = chunk:find ('<VST "VST3: Hedron', 1, true) ~= nil
    if has and lower (name) == "hedron" then return tr, chunk end
    if has and not fallback then fallback = { tr, chunk } end
  end
  if fallback then return fallback[1], fallback[2] end
end

-- REAPER keeps a VST3's state as base64 lines in the <VST ...> block: a header line, the component state, a name line.
-- Hedron's component state holds the show as JSON after two 32-bit numbers, ending with a zero byte.
local function readShow (chunk)
  local block = chunk:match ('<VST "VST3: Hedron.-\n(.-)\n%s*>')
  if not block then return nil, "no Hedron state on the track" end
  local lines = {}
  for l in block:gmatch ("[^\n]+") do lines[#lines + 1] = l:gsub ("^%s+", "") end
  if #lines < 3 then return nil, "unexpected Hedron state" end
  local comp = b64decode (table.concat (lines, "", 2, #lines - 1))
  local s = comp:find ("{", 1, true)
  local e = comp:find ("\0", s or 1, true)
  if not s then return nil, "no show in the Hedron state" end
  local ok, show = pcall (jsonDecode, comp:sub (s, (e or #comp + 1) - 1))
  if not ok or type (show) ~= "table" then return nil, "couldn't read the show: " .. tostring (show) end
  return show
end

-------------------------------------------------------------------------------------------------------------------
-- the song region and its markers

local function regionAt (t)
  local best
  local _, nm, nr = r.CountProjectMarkers (0)
  for i = 0, nm + nr - 1 do
    local _, isrgn, pos, rgnend, name = r.EnumProjectMarkers (i)
    if isrgn and t >= pos and t < rgnend then
      if not best or (rgnend - pos) < (best.e - best.s) then best = { s = pos, e = rgnend, name = name } end
    end
  end
  return best
end

local function markersIn (s, e)
  local out = {}
  local _, nm, nr = r.CountProjectMarkers (0)
  for i = 0, nm + nr - 1 do
    local _, isrgn, pos, _, name = r.EnumProjectMarkers (i)
    if not isrgn and pos >= s - 0.0005 and pos < e and not (name or ""):match ("^%s*!") then
      out[#out + 1] = { t = pos, name = name or "" }
    end
  end
  table.sort (out, function (a, b) return a.t < b.t end)
  return out
end

local function findSong (show, regionName)
  local rn = lower (regionName)
  if rn == "" then return nil end
  for i, s in ipairs (show.songs or {}) do if lower (s.name) == rn then return i end end
  for i, s in ipairs (show.songs or {}) do
    local sn = lower (s.name)
    if sn ~= "" and (sn:find (rn, 1, true) or rn:find (sn, 1, true)) then return i end
  end
end

local function partFor (marker, parts, nextPart)
  local name = lower (marker.name)
  local num = name:match ("^#?(%d+)$") or name:match ("^#?(%d+)%s")
  if num then
    local n = tonumber (num)
    if n >= 1 and n <= #parts then return n, "number" end
  end
  -- only an exact part name counts: "chorus big" must not land on a part called "Chorus 2" by accident
  if name ~= "" then
    for i, p in ipairs (parts) do if lower (p.label) == name then return i, "name" end end
  end
  return nextPart, "order"
end

local function timeText (t)
  local m = math.floor (t / 60)
  return string.format ("%d:%05.2f", m, t - m * 60)
end

-------------------------------------------------------------------------------------------------------------------

local function main ()
  local track, chunk = findHedronTrack ()
  if not track then msg ("No track with Hedron on it. Add Hedron to a track (named \"Hedron\") first.") return end
  local show, err = readShow (chunk)
  if not show then msg ("Couldn't read Hedron's setlist: " .. err) return end
  if not show.songs or #show.songs == 0 then msg ("Hedron's setlist is empty. Add the song and its parts in Hedron first.") return end

  local midiIn = show.midiIn or {}
  if midiIn.notesSelectParts == false then
    msg ("Hedron is set to \"notes select library looks\" (MIDI tab). Switch it to \"Parts of the current song\" for this.")
    return
  end
  local firstNote = midiIn.firstNote or 0
  local songCC = midiIn.songCC or 23
  local chan = math.max (0, (midiIn.channel or 0) - 1)

  local cursor = r.GetCursorPosition ()
  local region = regionAt (cursor)
  if not region then msg ("Put the edit cursor inside the song's region (a region named like the song).") return end

  local songIndex = findSong (show, region.name)
  if not songIndex then
    local names = {}
    for i, s in ipairs (show.songs) do names[#names + 1] = i .. " = " .. s.name end
    local ok, answer = r.GetUserInputs (TITLE, 1, "Song number for region \"" .. region.name .. "\",extrawidth=120", "1")
    if not ok then return end
    songIndex = tonumber (answer)
    if not songIndex or not show.songs[songIndex] then msg ("No song " .. tostring (answer) .. ". Songs: " .. table.concat (names, ", ")) return end
  end
  local song = show.songs[songIndex]
  local parts = song.parts or {}
  if #parts == 0 then msg ("\"" .. song.name .. "\" has no parts in Hedron yet.") return end

  local markers = markersIn (region.s, region.e)
  if #markers == 0 then msg ("No markers inside the region \"" .. region.name .. "\". Put one where each part starts.") return end

  -- markers to parts
  local plan, nextPart, lines = {}, 1, {}
  for _, m in ipairs (markers) do
    local p, how = partFor (m, parts, nextPart)
    if p > #parts then p = #parts end
    plan[#plan + 1] = { t = m.t, part = p }
    nextPart = math.min (p + 1, #parts)
    lines[#lines + 1] = string.format ("%s  %-22s -> part %d  %s%s", timeText (m.t - region.s),
      m.name ~= "" and ("\"" .. m.name .. "\"") or "(unnamed)", p, parts[p].label or "",
      how == "order" and m.name ~= "" and "   (name not found: next in order)" or "")
  end

  -- an existing item for this song on the Hedron track
  local existing, generated = {}, false
  for i = 0, r.CountTrackMediaItems (track) - 1 do
    local item = r.GetTrackMediaItem (track, i)
    local take = r.GetActiveTake (item)
    local nm = ""
    if take then _, nm = r.GetSetMediaItemTakeInfo_String (take, "P_NAME", "", false) end
    local pos = r.GetMediaItemInfo_Value (item, "D_POSITION")
    local len = r.GetMediaItemInfo_Value (item, "D_LENGTH")
    if take and pos < region.e and pos + len > region.s
       and (nm == "Hedron parts - " .. song.name or nm == "Hedron cues - " .. song.name) then
      existing[#existing + 1] = item
      generated = generated or nm == "Hedron cues - " .. song.name
    end
  end

  -- the flash notes in it stay (they're the band's own, drawn or played in)
  local flashFirst = midiIn.flashFirstNote or 96
  local kept = {}
  for _, it in ipairs (existing) do
    local tk = r.GetActiveTake (it)
    local _, notes = r.MIDI_CountEvts (tk)
    for k = 0, notes - 1 do
      local ok, _, muted, sp, ep, ch, pitch, vel = r.MIDI_GetNote (tk, k)
      if ok and flashFirst >= 0 and pitch >= flashFirst then
        kept[#kept + 1] = { s = r.MIDI_GetProjTimeFromPPQPos (tk, sp), e = r.MIDI_GetProjTimeFromPPQPos (tk, ep),
                            ch = ch, pitch = pitch, vel = vel, muted = muted }
      end
    end
  end

  local text = "Song " .. songIndex .. ": " .. song.name .. "\n\n" .. table.concat (lines, "\n") .. "\n\n"
  if #existing > 0 then
    text = text .. "This replaces the song's part notes" .. (#kept > 0 and (", its " .. #kept .. " flash notes stay") or "") .. ".\n\n"
  end
  if r.ShowMessageBox (text .. "Write it?", TITLE, 1) ~= 1 then return end

  r.Undo_BeginBlock ()
  for _, item in ipairs (existing) do r.DeleteTrackMediaItem (track, item) end

  local item = r.CreateNewMIDIItemInProj (track, region.s, region.e, false)
  local take = r.GetActiveTake (item)
  r.GetSetMediaItemTakeInfo_String (take, "P_NAME", (generated and "Hedron cues - " or "Hedron parts - ") .. song.name, true)
  local ppq = function (t) return r.MIDI_GetPPQPosFromProjTime (take, t) end

  -- the song first, then at every marker the song again (so starting anywhere picks it) and the part's note
  r.MIDI_InsertCC (take, false, false, ppq (region.s), 0xB0, chan, songCC, songIndex - 1)
  for _, p in ipairs (plan) do
    local at = math.max (p.t, region.s)
    r.MIDI_InsertCC (take, false, false, ppq (at), 0xB0, chan, songCC, songIndex - 1)
    local note = firstNote + p.part - 1
    if note >= 0 and note <= 127 then
      local sixteenth = 60 / r.TimeMap_GetDividedBpmAtTime (at) / 4   -- a short note at the song's tempo
      r.MIDI_InsertNote (take, false, false, ppq (at), ppq (at + sixteenth), chan, note, 100, true)
    end
  end
  for _, n in ipairs (kept) do
    r.MIDI_InsertNote (take, false, n.muted, ppq (n.s), ppq (n.e), n.ch, n.pitch, n.vel, true)
  end
  r.MIDI_Sort (take)
  r.UpdateArrange ()
  r.Undo_EndBlock (TITLE .. ": " .. song.name, -1)
end

main ()
