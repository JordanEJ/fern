-- Calendar: up to five public iCloud calendars, kept on the reader for use without Wi-Fi.
local ics = require("ics")

local MAX_CALENDARS = 5
local FRESH_MINUTES = 30
local MAX_EVENTS = 900                        -- in memory, for all calendars together
local MAX_NOTES = 150000                      -- bytes, the same
local FORMAT = 2                              -- of the saved events; 2 has notes
local DAY = 1440
local MONTHS = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October",
  "November", "December" }
local DAYS = { "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday" }

local GRID_LEFT, GRID_TOP, CELL_W, GRID_H = 24, 214, 72, 300

local calendars = ink.load("calendars") or {} -- { link =, name =, events =, zones = }
local updated = ink.load("updated")           -- wall minutes of the last full update
local limit = ink.load("limit")               -- single events from this time on did not fit
local links = {}
local problem = nil
local loading = nil                           -- number of the link being read

local view = "month"                          -- "month", "day" or "event"
local year, month = nil, nil
local selected = nil                          -- day number
local marks = nil                             -- by day number: what is on, for the shown month
local shown = nil                             -- the opened event
local pages = nil                             -- the lines of its pages
local page = 1

local function now() return ink.date().t // 60 end
local function today() return now() // DAY end

local function readLinks()
  for line in ((ink.asset("links.txt") or "") .. "\n"):gmatch("(.-)\r?\n") do
    line = line:gsub("^\239\187\191", ""):gsub("^%s+", ""):gsub("%s+$", "")
    local start = line:sub(1, 1) ~= "#" and line:find("%a+://")
    if start and #links < MAX_CALENDARS then
      local host, path = line:sub(start):match("^%a+://([^/]+)(/%S*)$")
      local name = line:sub(1, start - 1):gsub("%s*=?%s*$", "")
      host = (host or ""):lower()
      links[#links + 1] = {
        name = name ~= "" and name or nil,
        url = host:match("^[%w%-%.]+%.icloud%.com$") and "https://" .. host .. path or nil,
      }
    end
  end
end

-- The weeks shown for a month: first day, number of weeks.
local function monthSpan()
  local first = ics.days(year, month, 1)
  local start = first - (ics.weekday(first) - 1)
  return start, (ics.days(year, month + 1, 1) - start + 6) // 7
end

local function collect()
  marks = {}
  local first, weeks = monthSpan()
  local from, to = first * DAY, (first + weeks * 7) * DAY
  for _, calendar in ipairs(calendars) do
    for _, event in ipairs(calendar.events) do
      ics.occurrences(event, calendar.zones, from, to, function(start)
        -- An event that ends at midnight is not on that day.
        local last = math.max(start, start + event.d - 1) // DAY
        for day = math.max(first, start // DAY), math.min(first + weeks * 7 - 1, last) do
          marks[day] = marks[day] or {}
          table.insert(marks[day], { event = event, start = start, calendar = calendar.name })
        end
      end)
    end
  end
  for day, list in pairs(marks) do
    local function order(item) return (item.event.a or item.start < day * DAY) and 0 or item.start end
    table.sort(list, function(a, b)
      local first_, second = order(a), order(b)
      if first_ ~= second then return first_ < second end
      return a.event.t < b.event.t
    end)
  end
end

local function showMonth(y, m)
  local day = ics.days(y, m, 1)
  year, month = ics.civil(day)
  local thisYear, thisMonth = ics.civil(today())
  selected = (year == thisYear and month == thisMonth) and today() or day
  marks = nil
end

local function goToday() showMonth(ics.civil(today())) end

-- About how much room the events take once saved.
local MOST_BYTES = 240000
local function size()
  local bytes = 0
  for _, calendar in ipairs(calendars) do
    bytes = bytes + 1000
    for _, event in ipairs(calendar.events) do
      bytes = bytes + #event.t + #(event.p or "") + (event.r and 160 or 40) + 9 * #(event.x or {})
      -- Line breaks and quotes take two bytes once saved.
      if type(event.n) == "string" then bytes = bytes + #event.n + #event.n // 20 end
    end
  end
  return bytes
end

-- Saves what was read. Far away single events are left out when it does not all fit.
local function store()
  local thisYear, thisMonth = ics.civil(today())
  local read = limit
  for _, months in ipairs({ 0, 18, 12, 6, 3, 1 }) do
    limit = months > 0 and math.min(read or math.huge, ics.days(thisYear, thisMonth + months, 1) * DAY) or read
    if limit then
      for _, calendar in ipairs(calendars) do
        local kept = {}
        for _, event in ipairs(calendar.events) do
          if event.r or event.s < limit then kept[#kept + 1] = event end
        end
        calendar.events = kept
      end
    end
    if size() <= MOST_BYTES and ink.save("calendars", calendars) then
      ink.save("limit", limit)
      ink.save("format", FORMAT)
      return
    end
  end
  problem = "Too many events to keep on the reader."
end

local function savedCalendar(link)
  for _, calendar in ipairs(calendars) do
    if calendar.link == link.url then return calendar end
  end
end

local function refresh()
  if loading or #links == 0 then return end
  problem = nil
  local thisYear, thisMonth = ics.civil(today())
  local from = ics.days(thisYear, thisMonth - 2, 1) * DAY
  local fresh = {}
  local readTo = nil

  local function finish()
    loading = nil
    calendars = fresh
    limit = readTo
    ink.wifi(false)
    if not problem then updated = now() end
    store()
    ink.save("updated", updated)
    marks = nil
  end

  local function readNext(number)
    local link = links[number]
    if not link then return finish() end
    loading = number
    local title = link.name or "Calendar " .. number
    local reader = ics.reader(from, MAX_EVENTS // #links, MAX_NOTES // #links, now())
    local function done(status, body)
      local calendar = savedCalendar(link)
      if status == 200 and reader.began then
        reader.finish()
        if reader.limit then readTo = math.min(readTo or reader.limit, reader.limit) end
        calendar = { link = link.url, name = link.name or reader.name or title, events = reader.events,
          zones = reader.zones }
      elseif body == "wifi" then
        problem = "No Wi-Fi. Join a network in Settings."
      elseif status == 404 or status == 410 then
        problem = title .. ": this link no longer works."
      elseif status then
        problem = title .. (status == 200 and ": this is not a calendar." or ": iCloud answered with error " .. status .. ".")
      elseif body == "too_large" then
        problem = title .. " is too large."
      else
        problem = "Could not reach iCloud for " .. title .. "."
      end
      if calendar then fresh[#fresh + 1] = calendar end
      if body == "wifi" then
        -- Trying again for each of the others would only take longer.
        for other = number + 1, #links do fresh[#fresh + 1] = savedCalendar(links[other]) end
        return finish()
      end
      return readNext(number + 1)
    end
    if not link.url then
      problem = title .. ": not an iCloud link."
      return readNext(number + 1)
    end
    local asked = ink.get(link.url, {}, done, function(piece)
      reader.feed(piece)
      return false
    end)
    if not asked then done(nil, "failed") end
  end
  readNext(1)
end

function ink.init()
  readLinks()
  -- Calendars whose link was taken out go at once.
  local kept, missing = {}, false
  for _, link in ipairs(links) do
    local calendar = link.url and savedCalendar(link)
    if calendar then
      calendar.name = link.name or calendar.name
      kept[#kept + 1] = calendar
    elseif link.url then
      missing = true
    end
  end
  calendars = kept
  goToday()
  if missing or not updated or ink.load("format") ~= FORMAT or now() - updated > FRESH_MINUTES or now() < updated then refresh() end
end

local function clock(wall) return string.format("%02d:%02d", wall % DAY // 60, wall % 60) end

local function dateText(day, long)
  local _, m, d = ics.civil(day)
  local name = DAYS[ics.weekday(day)]
  if long then return name .. " " .. d .. " " .. MONTHS[m] end
  return name:sub(1, 3) .. " " .. d .. " " .. MONTHS[m]:sub(1, 3)
end

local function titleOf(event) return event.t ~= "" and event.t or "(No title)" end

-- When an item is on, seen from one day.
local function timeOn(item, day)
  local event, finish = item.event, item.start + item.event.d
  if event.a then return "All day" end
  local begins, ends = item.start >= day * DAY, finish <= (day + 1) * DAY
  if begins and (ends or event.d < DAY) then
    return event.d > 0 and clock(item.start) .. "–" .. clock(finish) or clock(item.start)
  end
  if begins then return "From " .. clock(item.start) end
  return ends and "Until " .. clock(finish) or "All day"
end

local function status()
  if loading then
    return #links > 1 and "Updating " .. loading .. " of " .. #links .. "…" or "Updating…"
  end
  if problem then return problem end
  if limit then
    local y, m = ics.civil(limit // DAY)
    return "Events until " .. MONTHS[m]:sub(1, 3) .. " " .. y
  end
  if not updated then return "" end
  return "Updated " .. (updated // DAY == today() and "" or dateText(updated // DAY) .. ", ") .. clock(updated)
end

local function drawHelp()
  ink.header("Calendar")
  ink.text(48, 170, "Add your iCloud calendars", { size = "label", bold = true })
  local y = 200
  for _, text in ipairs({
    "1. On your iPhone, open Calendar, tap Calendars, then the (i) next to a calendar.",
    "2. Turn on Public Calendar, tap Share Link and send yourself the link.",
    "3. Put the link in a text file called links.txt, in the folder apps/calendar on the SD card. Up to five links, " ..
      "each on its own line.",
    "4. Open this app again.",
  }) do
    y = ink.paragraph(48, y, 456, text, { lines = 5 }) + 18
  end
  ink.paragraph(48, y + 10, 456, "Anyone who has a public link can read that calendar.", { size = "small", lines = 2 })
end

local function drawMonth()
  ink.header("Calendar")
  if not marks then collect() end
  ink.button { x = 40, y = 130, w = 64, h = 46, label = "<", onTap = function() showMonth(year, month - 1) end }
  ink.button { x = 448, y = 130, w = 64, h = 46, label = ">", onTap = function() showMonth(year, month + 1) end }
  ink.text(276, 153, MONTHS[month] .. " " .. year, { size = "label", bold = true, align = "center" })

  local first, weeks = monthSpan()
  local cellH = GRID_H // weeks
  for column = 1, 7 do
    ink.text(GRID_LEFT + CELL_W * column - CELL_W // 2, 200, DAYS[column]:sub(1, 3), { size = "small", align = "center" })
  end
  for index = 0, weeks * 7 - 1 do
    local day = first + index
    local _, inMonth, number = ics.civil(day)
    if inMonth == month then
      local x = GRID_LEFT + CELL_W * (index % 7)
      local y = GRID_TOP + cellH * (index // 7)
      local middle = x + CELL_W // 2
      local isToday = day == today()
      if day == selected then ink.rect(x + 6, y + 1, CELL_W - 12, cellH - 3, { radius = 12, line = 2 }) end
      if isToday then ink.circle(middle, y + 20, 16, { fill = "black" }) end
      ink.text(middle, y + 20, tostring(number), { bold = isToday, white = isToday, align = "center" })
      local count = math.min(3, #(marks[day] or {}))
      for dot = 1, count do
        ink.circle(middle + 10 * (dot - 1) - 5 * (count - 1), y + 41, 3, { fill = "black" })
      end
    end
  end

  ink.line(40, 522, 512, 522, 1)
  ink.text(48, 544, dateText(selected, true), { bold = true })
  local list = marks[selected] or {}
  if #list == 0 then ink.text(48, 580, "Nothing planned") end
  local rows = #list > 3 and 2 or #list
  for row = 1, rows do
    local item = list[row]
    local y = 544 + 36 * row
    ink.text(48, y, timeOn(item, selected))
    ink.text(178, y, titleOf(item.event), { width = 326 })
  end
  if #list > 3 then ink.text(48, 652, (#list - 2) .. " more…") end

  ink.text(48, 715, status(), { size = "small", width = 300 })
  if not loading then
    ink.button { x = 372, y = 692, w = 140, h = 46, label = "Refresh", size = "body", onTap = refresh }
  end
end

local function openDay()
  if marks and marks[selected] then view = "day" end
end

local function drawDay()
  local list = marks[selected] or {}
  ink.header(dateText(selected, true))
  ink.list {
    id = "day" .. selected,
    count = #list,
    item = function(number)
      local item = list[number]
      local sub = timeOn(item, selected)
      if item.event.p then sub = sub .. " · " .. item.event.p end
      return { label = titleOf(item.event), sub = sub, arrow = true }
    end,
    onTap = function(number)
      shown = list[number]
      pages, page = nil, 1
      view = "event"
    end,
  }
end

local LINE = 30
local PAGE_BOTTOM = 676 -- above the page arrows

local function characters(word)
  return word:gmatch("[%z\1-\127\194-\247][\128-\191]*")
end

-- Splits a text into lines of a width, at spaces, or inside words such as long links.
local function wrap(text, width)
  local lines = {}
  local widths = {}
  local function measure(word)
    widths[word] = widths[word] or ink.textWidth(word)
    return widths[word]
  end
  local space = measure("a a") - measure("aa")
  for part in (text .. "\n"):gmatch("(.-)\n") do
    local line, used = {}, 0
    for word in part:gmatch("[^ ]+") do
      local wide = measure(word)
      if used > 0 and used + space + wide > width then
        lines[#lines + 1] = table.concat(line, " ")
        line, used = {}, 0
      end
      if wide > width then
        local piece, size = {}, 0
        for character in characters(word) do
          local more = measure(character)
          if size + more > width then
            lines[#lines + 1] = table.concat(piece)
            piece, size = {}, 0
          end
          piece[#piece + 1] = character
          size = size + more
        end
        word, wide = table.concat(piece), size
      end
      line[#line + 1] = word
      used = used + (used > 0 and space or 0) + wide
    end
    lines[#lines + 1] = table.concat(line, " ")
  end
  return lines
end

-- Title, time and place. Returns the y below them.
local function drawFacts(event, start)
  local finish = start + event.d
  local y = ink.paragraph(48, 146, 456, titleOf(event), { size = "title", bold = true, lines = 3 }) + 18
  local lines = {}
  local lastDay = (event.a and finish - 1 or finish) // DAY
  if start // DAY == lastDay or finish == (start // DAY + 1) * DAY or event.d == 0 then
    lines[1] = dateText(start // DAY, true)
    lines[2] = event.a and "All day" or event.d > 0 and clock(start) .. "–" .. clock(finish) or clock(start)
  else
    lines[1] = "From " .. dateText(start // DAY, true) .. (event.a and "" or ", " .. clock(start))
    lines[2] = "To " .. dateText(lastDay, true) .. (event.a and "" or ", " .. clock(finish))
  end
  if event.r then lines[2] = lines[2] .. ", repeats" end
  for _, text in ipairs(lines) do
    ink.text(48, y + 12, text, { size = "label" })
    y = y + 38
  end
  if event.p then y = ink.paragraph(48, y, 456, event.p, { lines = 3 }) + 8 end
  ink.text(48, y + 12, "Calendar: " .. shown.calendar, { size = "small", width = 456 })
  y = y + 38
  ink.line(48, y, 504, y, 1)
  return y + 26
end

local function drawEvent()
  local event = shown.event
  ink.header("Event")
  local y = page == 1 and drawFacts(event, shown.start) or 156
  if event.n == true then
    ink.paragraph(48, y, 456, "The description was left out: there are too many long ones to keep on the reader.", { lines = 3 })
    return
  end
  if not event.n then return end
  if not pages then
    -- The first page has what room the facts leave; the others are full.
    pages = { {} }
    local room = math.max(1, (PAGE_BOTTOM - y) // LINE)
    for _, line in ipairs(wrap(event.n, 456)) do
      if #pages[#pages] >= room then
        pages[#pages + 1] = {}
        room = (PAGE_BOTTOM - 156) // LINE
      end
      local current = pages[#pages]
      if line ~= "" or #current > 0 then current[#current + 1] = line end
    end
  end
  for index, line in ipairs(pages[page]) do ink.text(48, y + LINE * (index - 1), line) end
  ink.pager(page, #pages, function(wanted) page = wanted end)
end

function ink.draw()
  if #links == 0 then return drawHelp() end
  if not marks then
    -- An update replaced the events under an open page.
    collect()
    if view == "event" or not marks[selected] then view = marks[selected] and view ~= "month" and "day" or "month" end
  end
  if view == "event" then return drawEvent() end
  if view == "day" then return drawDay() end
  drawMonth()
end

function ink.back()
  if view == "month" then return false end
  view = view == "event" and "day" or "month"
  return true
end

function ink.tap(x, y)
  if view ~= "month" or #links == 0 then return false end
  if y > 126 and y < 180 then return goToday() end
  if y > 526 and y < 680 then return openDay() end
  local first, weeks = monthSpan()
  local cellH = GRID_H // weeks
  local column, row = (x - GRID_LEFT) // CELL_W, (y - GRID_TOP) // cellH
  if column < 0 or column > 6 or row < 0 or row >= weeks then return false end
  local day = first + row * 7 + column
  local _, inMonth = ics.civil(day)
  if inMonth ~= month then return false end
  if day == selected then return openDay() end
  selected = day
end

local function turn(step)
  if view ~= "month" or #links == 0 then return false end
  showMonth(year, month + step)
end

function ink.swipe(direction)
  if direction == "left" or direction == "up" then return turn(1) end
  return turn(-1)
end

function ink.key(name)
  if name == "confirm" then
    if view == "month" then return openDay() end
    return false
  end
  return turn(name == "next" and 1 or -1)
end
