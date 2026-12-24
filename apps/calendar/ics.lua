-- Reads iCalendar files (RFC 5545) a piece at a time and works out when events happen.
--
-- Times are whole minutes since 1970 on the clock of the event's time zone ("wall" time).
-- An event is { t = title, p = place, n = notes, s = start, d = minutes, a = all day, z = zone, r = rule, x = skipped }.
-- n is true where there are notes that did not fit. z is only there on repeating events in a zone of their own: each occurrence is converted when it is needed.
local ics = {}

local DAY = 1440
local DAY_NUMBER = { MO = 1, TU = 2, WE = 3, TH = 4, FR = 5, SA = 6, SU = 7 }

-- Days since 1970 of a date, and back. The month may be outside 1 to 12.
function ics.days(year, month, day)
  year = year + (month - 1) // 12
  month = (month - 1) % 12 + 1
  if month <= 2 then year = year - 1 end
  local era = year // 400
  local yearOfEra = year - era * 400
  local dayOfYear = (153 * ((month + 9) % 12) + 2) // 5 + day - 1
  return era * 146097 + yearOfEra * 365 + yearOfEra // 4 - yearOfEra // 100 + dayOfYear - 719468
end

function ics.civil(days)
  days = days + 719468
  local era = days // 146097
  local dayOfEra = days - era * 146097
  local yearOfEra = (dayOfEra - dayOfEra // 1460 + dayOfEra // 36524 - dayOfEra // 146096) // 365
  local dayOfYear = dayOfEra - (365 * yearOfEra + yearOfEra // 4 - yearOfEra // 100)
  local shifted = (5 * dayOfYear + 2) // 153
  local month = shifted < 10 and shifted + 3 or shifted - 9
  return yearOfEra + era * 400 + (month <= 2 and 1 or 0), month, dayOfYear - (153 * shifted + 2) // 5 + 1
end

local days, civil = ics.days, ics.civil

-- 1 = Monday
function ics.weekday(day) return (day + 3) % 7 + 1 end
local weekday = ics.weekday

local function monthLength(year, month) return days(year, month + 1, 1) - days(year, month, 1) end

-- Dates of a period that a BYDAY list picks. first and last are the ends of the month or year that "2MO" counts in.
local function addByDay(list, byDay, first, last)
  for _, entry in ipairs(byDay) do
    local nth, wanted = entry[1], entry[2]
    if nth > 0 then
      local day = first + (wanted - weekday(first)) % 7 + 7 * (nth - 1)
      if day <= last then list[#list + 1] = day end
    elseif nth < 0 then
      local day = last - (weekday(last) - wanted) % 7 + 7 * (nth + 1)
      if day >= first then list[#list + 1] = day end
    else
      for day = first + (wanted - weekday(first)) % 7, last, 7 do list[#list + 1] = day end
    end
  end
end

local function addMonth(list, rule, year, month, startDay)
  local first, length = days(year, month, 1), monthLength(year, month)
  if rule.byDay then
    local found = {}
    addByDay(found, rule.byDay, first, first + length - 1)
    for _, day in ipairs(found) do
      local wanted = not rule.byMonthDay
      for _, number in ipairs(rule.byMonthDay or {}) do
        if day - first + 1 == (number > 0 and number or length + number + 1) then wanted = true end
      end
      if wanted then list[#list + 1] = day end
    end
    return
  end
  for _, number in ipairs(rule.byMonthDay or { startDay }) do
    local day = number > 0 and number or length + number + 1
    if day >= 1 and day <= length then list[#list + 1] = first + day - 1 end
  end
end

local function has(list, value)
  for _, item in ipairs(list) do
    if item == value then return true end
  end
  return false
end

-- The dates of one period (day, week, month or year), in order. number counts periods from the start's own.
local function periodDays(rule, startDay, number)
  local list = {}
  local step = number * rule.every
  local year, month, day = civil(startDay)
  if rule.kind == "DAILY" then
    list[1] = startDay + step
  elseif rule.kind == "WEEKLY" then
    local first = startDay - (weekday(startDay) - rule.weekStart) % 7 + 7 * step
    if rule.byDay then
      for _, entry in ipairs(rule.byDay) do list[#list + 1] = first + (entry[2] - rule.weekStart) % 7 end
    else
      list[1] = startDay + 7 * step
    end
  elseif rule.kind == "MONTHLY" then
    local index = year * 12 + month - 1 + step
    addMonth(list, rule, index // 12, index % 12 + 1, day)
  else
    year = year + step
    if rule.byMonth then
      for _, wanted in ipairs(rule.byMonth) do addMonth(list, rule, year, wanted, day) end
    elseif rule.byDay then
      addByDay(list, rule.byDay, days(year, 1, 1), days(year, 12, 31))
    else
      addMonth(list, rule, year, month, day)
    end
  end
  table.sort(list)
  local kept = {}
  for _, date in ipairs(list) do
    local wanted = date ~= kept[#kept]
    if wanted and rule.byMonth and rule.kind ~= "YEARLY" then
      local _, inMonth = civil(date)
      wanted = has(rule.byMonth, inMonth)
    end
    if wanted and rule.kind == "DAILY" then
      if rule.byDay then
        local on = false
        for _, entry in ipairs(rule.byDay) do on = on or entry[2] == weekday(date) end
        wanted = on
      end
      if wanted and rule.byMonthDay then
        local y, m, d = civil(date)
        wanted = has(rule.byMonthDay, d) or has(rule.byMonthDay, d - monthLength(y, m) - 1)
      end
    end
    if wanted then kept[#kept + 1] = date end
  end
  if not rule.bySetPos then return kept end
  local picked = {}
  for index, date in ipairs(kept) do
    if has(rule.bySetPos, index) or has(rule.bySetPos, index - #kept - 1) then picked[#picked + 1] = date end
  end
  return picked
end

local PERIOD = { DAILY = 1, WEEKLY = 7, MONTHLY = 28, YEARLY = 365 }
local MAX_EMPTY = 400 -- periods in a row without a date, for rules such as "31 February"

-- Calls each(wall) for the starts of a repeating event between two wall times, in order. Returning true ends it.
function ics.walk(start, rule, from, to, each)
  local startDay, time = start // DAY, start % DAY
  if rule.last and rule.last < to then to = rule.last end
  local number, counted, empty = 0, 0, 0
  if not rule.count and from > start then
    -- The longest a period can be, so this never jumps too far.
    local longest = ({ DAILY = 1, WEEKLY = 7, MONTHLY = 31, YEARLY = 366 })[rule.kind]
    number = math.max(0, ((from // DAY - startDay) // longest) // rule.every - 1)
  end
  while startDay + (number * rule.every - 1) * PERIOD[rule.kind] <= to // DAY do
    local dates = periodDays(rule, startDay, number)
    empty = #dates == 0 and empty + 1 or 0
    if empty > MAX_EMPTY then return end
    -- The start counts even where the rule does not match it.
    if number == 0 and not has(dates, startDay) then
      dates[#dates + 1] = startDay
      table.sort(dates)
    end
    for _, date in ipairs(dates) do
      if date >= startDay then
        local wall = date * DAY + time
        counted = counted + 1
        if wall > to or (rule.count and counted > rule.count) then return end
        if wall >= from and each(wall) then return end
      end
    end
    number = number + 1
  end
end

local function parseRule(text)
  local rule = { every = 1, weekStart = 1 }
  for name, value in text:gmatch("([%w%-]+)=([^;]+)") do
    if name == "FREQ" then
      rule.kind = value
    elseif name == "INTERVAL" then
      rule.every = math.max(1, math.tointeger(tonumber(value)) or 1)
    elseif name == "COUNT" then
      rule.count = math.tointeger(tonumber(value))
    elseif name == "UNTIL" then
      rule.untilText = value
    elseif name == "WKST" then
      rule.weekStart = DAY_NUMBER[value] or 1
    elseif name == "BYDAY" then
      rule.byDay = {}
      for nth, letters in value:gmatch("([%+%-]?%d*)(%a%a)") do
        rule.byDay[#rule.byDay + 1] = { math.tointeger(tonumber(nth)) or 0, DAY_NUMBER[letters] or 1 }
      end
    else
      local key = ({ BYMONTH = "byMonth", BYMONTHDAY = "byMonthDay", BYSETPOS = "bySetPos" })[name]
      if key then
        rule[key] = {}
        for number in value:gmatch("%-?%d+") do rule[key][#rule[key] + 1] = math.tointeger(tonumber(number)) end
      end
    end
  end
  return PERIOD[rule.kind] and rule or nil
end

-- "20261224T093000Z" -> wall minutes, whether it is a date alone, whether it is UTC
local function parseTime(text)
  local year, month, day, rest = text:match("^(%d%d%d%d)(%d%d)(%d%d)(.*)")
  if not year then return nil end
  local wall = days(tonumber(year) // 1, tonumber(month) // 1, tonumber(day) // 1) * DAY
  local hour, minute = rest:match("^T(%d%d)(%d%d)")
  if not hour then return wall, true, false end
  return wall + (tonumber(hour) // 1) * 60 + tonumber(minute) // 1, false, rest:sub(-1) == "Z"
end

local function parseDuration(text)
  local sign, weeks = text:match("^([%+%-]?)P(%d+)W")
  if weeks then return (tonumber(weeks) // 1) * 7 * DAY end
  local total = 0
  local date, time = text:match("P([^T]*)T?(.*)")
  if not date then return 0 end
  total = (tonumber(date:match("(%d+)D") or 0) // 1) * DAY
  total = total + (tonumber(time:match("(%d+)H") or 0) // 1) * 60 + tonumber(time:match("(%d+)M") or 0) // 1
  return sign == "-" and 0 or total
end

local function parseOffset(text)
  local sign, hours, minutes = text:match("([%+%-])(%d%d)(%d%d)")
  if not sign then return 0 end
  local offset = (tonumber(hours) // 1) * 60 + tonumber(minutes) // 1
  return sign == "-" and -offset or offset
end

-- Titles as the reader can show them: one line, no emoji, not too long.
local ESCAPED = { n = " ", N = " " }
local function clean(text, most)
  text = text:gsub("\\(.)", function(c) return ESCAPED[c] or c end)
  text = text:gsub("[\240-\247][\128-\191]*", ""):gsub("\239\184[\128-\143]", ""):gsub("\226\128\141", "")
  text = text:gsub("%s+", " "):gsub("^ ", ""):gsub(" $", "")
  if #text <= most then return text end
  while most > 0 and (text:byte(most + 1) or 0) & 0xC0 == 0x80 do most = most - 1 end
  return text:sub(1, most) .. "…"
end

local MOST_NOTES = 6000 -- bytes for one event

local ENTITIES = { amp = "&", lt = "<", gt = ">", quot = '"', apos = "'", nbsp = " " }

-- Notes keep their lines. Some calendars write them as a web page: only its text is kept.
local function cleanNotes(text)
  text = text:sub(1, 4 * MOST_NOTES)
  text = text:gsub("\\(.)", function(c) return (c == "n" or c == "N") and "\n" or c end):gsub("\r", "")
  local lower = text:lower()
  if lower:find("<br", 1, true) or lower:find("</%a") or lower:find("<p[ >]") then
    text = text:gsub("<[bB][rR]%s*/?>", "\n"):gsub("</[pP]>", "\n"):gsub("</[dD][iI][vV]>", "\n")
    text = text:gsub("<[lL][iI][^>]*>", "\n- "):gsub("</?%a[^>]*>", "")
    text = text:gsub("&(%a+);", ENTITIES):gsub("&#39;", "'")
  end
  text = text:gsub("[\240-\247][\128-\191]*", ""):gsub("\239\184[\128-\143]", ""):gsub("\226\128\141", "")
  text = text:gsub("\194\160", " "):gsub("[ \t]+", " "):gsub(" ?\n ?", "\n"):gsub("\n\n\n+", "\n\n")
  text = text:gsub("^%s+", ""):gsub("%s+$", "")
  if text == "" then return nil end
  if #text <= MOST_NOTES then return text end
  local most = MOST_NOTES
  while (text:byte(most + 1) or 0) & 0xC0 == 0x80 do most = most - 1 end
  return text:sub(1, most) .. "…"
end

-- Minutes a zone is ahead of UTC at a wall time. zone is a list of { start, offset, rule }.
function ics.offset(zone, wall)
  local best, offset, earliest = nil, 0, nil
  for _, change in ipairs(zone) do
    if not earliest or change[1] < earliest then
      earliest = change[1]
      if not best then offset = change[4] or change[2] end -- before the first change
    end
    local latest = nil
    if change[1] <= wall then
      latest = change[1]
      if change[3] then
        ics.walk(change[1], change[3], wall - 800 * DAY, wall, function(at) latest = at end)
      end
    end
    if latest and (not best or latest > best) then best, offset = latest, change[2] end
  end
  return offset
end

-- UTC minutes -> minutes on the reader's clock
local function toLocal(utc) return ink.date({ utc = utc * 60 }).t // 60 end

-- When an occurrence at this wall time starts on the reader's clock.
function ics.localTime(event, zones, wall)
  if not event.z then return wall end
  local zone = zones[event.z]
  return toLocal(zone and wall - ics.offset(zone, wall) or wall)
end

-- Calls each(start) with the reader's time for everything of the event that is on between two times.
function ics.occurrences(event, zones, from, to, each)
  if not event.r then
    if event.s < to and (event.s + event.d > from or event.s >= from) then each(event.s) end
    return
  end
  -- A day of margin covers any two time zones.
  ics.walk(event.s, event.r, from - event.d - DAY, to + DAY, function(wall)
    if event.x and has(event.x, wall) then return end
    local start = ics.localTime(event, zones, wall)
    if start < to and (start + event.d > from or start >= from) then each(start) end
  end)
end

local WANTED = {
  SUMMARY = true, LOCATION = true, DESCRIPTION = true, DTSTART = true, DTEND = true, DURATION = true, RRULE = true, EXDATE = true,
  ["RECURRENCE-ID"] = true, UID = true, STATUS = true, TZID = true, TZOFFSETTO = true, TZOFFSETFROM = true,
  RDATE = true, ["X-WR-CALNAME"] = true, BEGIN = true, END = true,
}

-- Reader of one calendar. Events that were over before the wall time `from` are left out. Of single events
-- it keeps the `most` earliest; reader.limit is then the time from which some are missing. Notes may take
-- `mostNotes` bytes: repeating events come first, then what is next after `now`, then the past.
function ics.reader(from, most, mostNotes, now)
  local reader = { events = {}, zones = {}, name = nil, complete = false, began = false }
  local rest = ""            -- the end of the last piece, up to its line break
  local folded = nil         -- the parts of the line being read, nil when nobody wants it
  local inside = {}          -- open BEGINs
  local item, change, zone   -- event, clock change and time zone being read
  local moved = {}           -- by UID: times a repeating event was moved away from
  local singles = 0
  local notes = 0            -- bytes of notes

  local function dropNotes()
    local with = {}
    for _, event in ipairs(reader.events) do
      if type(event.n) == "string" then with[#with + 1] = event end
    end
    local function turn(event)
      if event.r then return -1 end
      return event.s + event.d >= now and math.max(0, event.s - now) or 1e9 + now - event.s
    end
    table.sort(with, function(a, b) return turn(a) < turn(b) end)
    notes = 0
    for _, event in ipairs(with) do
      if notes + #event.n > mostNotes then event.n = true else notes = notes + #event.n end
    end
  end

  local function dropLatest()
    local starts = {}
    for _, event in ipairs(reader.events) do
      if not event.r then starts[#starts + 1] = event.s end
    end
    table.sort(starts)
    reader.limit = starts[most + 1]
    local kept = {}
    singles, notes = 0, 0
    for _, event in ipairs(reader.events) do
      if event.r or event.s < reader.limit then
        if type(event.n) == "string" then notes = notes + #event.n end
        kept[#kept + 1] = event
        if not event.r then singles = singles + 1 end
      end
    end
    reader.events = kept
  end

  local function finishEvent()
    local event = item
    item = nil
    local start, allDay, utc = nil, false, false
    if event.DTSTART then start, allDay, utc = parseTime(event.DTSTART[1]) end
    if not start then return end
    local zoneName = utc and "UTC" or not allDay and event.DTSTART[2] or nil

    if event["RECURRENCE-ID"] and event.UID then
      local away = parseTime(event["RECURRENCE-ID"][1])
      if away and away > from - 60 * DAY then
        local list = moved[event.UID[1]] or {}
        list[#list + 1] = event["RECURRENCE-ID"]
        moved[event.UID[1]] = list
      end
    end
    if event.STATUS and event.STATUS[1] == "CANCELLED" then return end

    local length = allDay and DAY or 0
    if event.DTEND then
      local finish, _, finishUtc = parseTime(event.DTEND[1])
      if finish then length = math.max(0, finish - start) end
      local finishZone = finishUtc and "UTC" or event.DTEND[2]
      if not allDay and finish and finishZone ~= zoneName then event.finish = { finish, finishZone } end
    elseif event.DURATION then
      length = parseDuration(event.DURATION[1])
    end
    local rule = event.RRULE and not event["RECURRENCE-ID"] and parseRule(event.RRULE[1]) or nil
    if rule and rule.untilText then
      local last, dateOnly, lastUtc = parseTime(rule.untilText)
      rule.untilText = nil
      if last then
        rule.last = dateOnly and last + DAY - 1 or last
        rule.lastUtc = lastUtc
      end
    end
    -- Two days of margin: the exact times are known once the time zones have been read.
    if (rule and rule.last or not rule and start + length or from) < from - 2 * DAY then return end
    if not rule and reader.limit and start >= reader.limit then return end
    reader.events[#reader.events + 1] = {
      t = clean(event.SUMMARY and event.SUMMARY[1] or "", 90),
      p = event.LOCATION and event.LOCATION[1] ~= "" and clean(event.LOCATION[1], 90) or nil,
      n = event.DESCRIPTION and cleanNotes(event.DESCRIPTION[1]) or nil,
      s = start, d = length, a = allDay or nil, z = zoneName, r = rule,
      uid = rule and event.UID and event.UID[1], skip = event.EXDATE, finish = event.finish,
    }
    if not rule then singles = singles + 1 end
    notes = notes + #(reader.events[#reader.events].n or "")
    if most and singles > most + most // 2 then dropLatest() end
    if mostNotes and notes > mostNotes + mostNotes // 4 then dropNotes() end
  end

  local function property(line)
    local name = line:match("^[%w%-]+")
    if not name then return end
    local value, zoneName
    if line:byte(#name + 1) == 58 then
      value = line:sub(#name + 2)
    else
      -- Parameters may hold a quoted colon.
      local plain = line:gsub('"[^"]*"', function(text) return ("_"):rep(#text) end)
      local colon = plain:find(":", 1, true)
      if not colon then return end
      value = line:sub(colon + 1)
      zoneName = line:sub(1, colon - 1):match('TZID="?([^";]+)')
    end

    if name == "BEGIN" then
      inside[#inside + 1] = value
      if value == "VCALENDAR" then reader.began = true end
      if value == "VEVENT" then item = {} end
      if value == "VTIMEZONE" then zone = { changes = {} } end
      if zone and (value == "STANDARD" or value == "DAYLIGHT") then change = { also = {} } end
      return
    end
    if name == "END" then
      inside[#inside] = nil
      if value == "VCALENDAR" then reader.complete = true end
      if value == "VEVENT" and item then finishEvent() end
      if change and (value == "STANDARD" or value == "DAYLIGHT") then
        if change.start then
          local rule = change.rule
          if rule and rule.untilText then
            local last, _, utc = parseTime(rule.untilText)
            rule.last = last and utc and last + (change.before or 0) or last
            rule.untilText = nil
          end
          zone.changes[#zone.changes + 1] = { change.start, change.offset or 0, rule or false, change.before }
          for _, at in ipairs(change.also) do
            zone.changes[#zone.changes + 1] = { at, change.offset or 0, false, change.before }
          end
        end
        change = nil
      end
      if value == "VTIMEZONE" and zone then
        if zone.name then reader.zones[zone.name] = zone.changes end
        zone = nil
      end
      return
    end

    local where = inside[#inside]
    if change then
      if name == "DTSTART" then change.start = parseTime(value) end
      if name == "TZOFFSETTO" then change.offset = parseOffset(value) end
      if name == "TZOFFSETFROM" then change.before = parseOffset(value) end
      if name == "RRULE" then change.rule = parseRule(value) end
      if name == "RDATE" then
        for text in value:gmatch("[^,]+") do change.also[#change.also + 1] = parseTime(text) end
      end
    elseif where == "VTIMEZONE" then
      if name == "TZID" then zone.name = value end
    elseif where == "VEVENT" and item then
      if name == "EXDATE" then
        item.EXDATE = item.EXDATE or {}
        for text in value:gmatch("[^,]+") do item.EXDATE[#item.EXDATE + 1] = { text, zoneName } end
      else
        item[name] = { value, zoneName }
      end
    elseif where == "VCALENDAR" and name == "X-WR-CALNAME" then
      reader.name = clean(value, 40)
    end
  end

  local function flush()
    if folded then property(table.concat(folded)) end
    folded = nil
  end

  function reader.feed(piece)
    local text = rest .. piece
    local at = 1
    while true do
      local stop = text:find("\n", at, true)
      if not stop then break end
      local last = text:byte(stop - 1) == 13 and stop > at and stop - 2 or stop - 1
      local first = text:byte(at)
      if first == 32 or first == 9 then -- carries on the line before
        if folded then folded[#folded + 1] = text:sub(at + 1, last) end
      else
        flush()
        local name = text:match("^[%w%-]+", at)
        if name and WANTED[name] then folded = { text:sub(at, last) } end
      end
      at = stop + 1
    end
    rest = text:sub(at)
  end

  -- Works out the times, now that all time zones are known.
  function reader.finish()
    if rest ~= "" then reader.feed("\n") end
    flush()
    local used = {}
    local zones = reader.zones
    zones.UTC = { { 0, 0, false } }

    local function convert(wall, fromZone, toZone)
      if fromZone == toZone or not fromZone then return wall end
      local utc = zones[fromZone] and wall - ics.offset(zones[fromZone], wall) or wall
      if not toZone then return toLocal(utc) end
      return zones[toZone] and utc + ics.offset(zones[toZone], utc) or utc
    end

    -- Times in the reader's own time zone need no conversion.
    local own = {}
    local function isOwn(name)
      if own[name] == nil then
        own[name] = true
        for week = 0, 104 do
          local wall = from + week * 7 * DAY + 720
          if convert(wall, name, nil) ~= wall then own[name] = false end
        end
      end
      return own[name]
    end

    local kept = {}
    for _, event in ipairs(reader.events) do
      if event.z and not zones[event.z] then event.z = nil end -- a zone the file does not explain: take the time as it is
      if event.finish then
        event.d = math.max(0, convert(event.finish[1], event.finish[2], event.z) - event.s)
        event.finish = nil
      end
      if event.r then
        local rule = event.r
        if rule.last and rule.lastUtc then
          rule.last = event.z and convert(rule.last, "UTC", event.z) or rule.last
        end
        rule.lastUtc = nil
        if rule.count then
          -- A last date does the same and can be skipped to.
          local last = event.s
          ics.walk(event.s, rule, event.s, event.s + 200 * 366 * DAY, function(wall) last = wall end)
          rule.last, rule.count = last, nil
        end
        local skipped = {}
        for _, list in ipairs({ event.skip or {}, moved[event.uid] or {} }) do
          for _, entry in ipairs(list) do
            local wall, dateOnly, utc = parseTime(entry[1])
            if wall and wall >= from - event.d - 2 * DAY then
              if not dateOnly then wall = convert(wall, utc and "UTC" or entry[2] or event.z, event.z) end
              skipped[#skipped + 1] = wall
            end
          end
        end
        event.x = #skipped > 0 and skipped or nil
        if event.z and isOwn(event.z) then event.z = nil end
        if event.z then used[event.z] = zones[event.z] end
        if not rule.last or rule.last + event.d >= from then kept[#kept + 1] = event end
      else
        if event.z and not isOwn(event.z) then event.s = convert(event.s, event.z, nil) end
        event.z = nil
        if event.s + event.d >= from then kept[#kept + 1] = event end
      end
      event.uid, event.skip = nil, nil
    end
    reader.events, reader.zones = kept, used
  end

  return reader
end

return ics
