-- Timer: counts down while the app is open. The end time is saved, so a timer
-- that is still running carries on when the app is opened again.
local PRESETS = { 1, 3, 5, 10, 15, 20, 25, 30, 45 }
local NAMES = { focus = "Focus", short = "Short break", long = "Long break" }

-- The Pomodoro times, all of them for the user to change. step is what the - and + buttons change.
local FIELDS = {
  { key = "focus", name = "Focus", unit = " min", step = 5, max = 180 },
  { key = "short", name = "Short break", unit = " min", step = 1, max = 60 },
  { key = "long", name = "Long break", unit = " min", step = 5, max = 120 },
  { key = "rounds", name = "Focus sessions", unit = "", step = 1, max = 12 },
}
local times = { focus = 25, short = 5, long = 15, rounds = 4 }
for key, value in pairs(ink.load("pomodoro") or {}) do times[key] = value end

-- { ends =, length = } or { left =, length = } when paused; phase and round in a Pomodoro.
local timer = ink.load("timer")
local finished = ink.load("finished") -- the timer that ran out, until the user has answered
local page = "timer"                  -- or "pomodoro", where its times are set
local ticking = nil

local function left()
  if timer.left then return timer.left end
  return math.max(0, timer.ends - ink.date().t)
end

local function keep()
  ink.save("timer", timer)
  ink.save("finished", finished)
  ink.awake(timer ~= nil and timer.left == nil)
end

local tick
local function schedule()
  if ticking then ink.cancel(ticking) end
  ticking = nil
  if not timer or timer.left then return end
  -- The screen changes once a minute, and every 5 seconds in the last minute.
  local seconds = left()
  local step = seconds > 60 and (seconds - 1) % 60 + 1 or (seconds - 1) % 5 + 1
  ticking = ink.after(math.max(1, step) * 1000, tick)
end

local function finish()
  finished = { phase = timer.phase, round = timer.round }
  timer = nil
  keep()
end

tick = function()
  ticking = nil
  if timer and left() == 0 then
    finish()
    ink.blink(5)
    ink.refresh()
    return
  end
  schedule()
end

local function start(minutes, phase, round)
  finished = nil
  timer = { ends = ink.date().t + minutes * 60, length = minutes * 60, phase = phase, round = round }
  keep()
  schedule()
end

-- What follows a phase: a break after every focus, the long one after the last of the set.
local function following(phase, round)
  if phase == "focus" then return round >= times.rounds and "long" or "short", round end
  if phase == "long" then return "focus", 1 end
  return "focus", round + 1
end

local function startNext(phase, round)
  local nextPhase, nextRound = following(phase, round)
  start(times[nextPhase], nextPhase, nextRound)
end

local function stop()
  timer = nil
  finished = nil
  keep()
  schedule()
end

function ink.init()
  if not timer then return end
  if not timer.left and left() == 0 then finish() end
  keep()
  schedule()
end

function ink.back()
  if page == "pomodoro" and not timer and not finished then
    page = "timer"
    return true
  end
end

local function ask(title, most, done)
  ink.prompt(title, "", function(text)
    local number = tonumber(text or "")
    if number and number > 0 and number <= most then done(math.ceil(number)) end
  end)
end

local function drawChoices()
  ink.text(276, 160, "How long?", { size = "label", bold = true, align = "center" })
  for i, minutes in ipairs(PRESETS) do
    ink.button { x = 40 + 160 * ((i - 1) % 3), y = 200 + 116 * ((i - 1) // 3), w = 152, h = 100,
      label = minutes .. " min", size = "title", onTap = function() start(minutes) end }
  end
  ink.button { x = 40, y = 572, w = 228, h = 62, label = "Other…",
    onTap = function() ask("Minutes", 1440, start) end }
  ink.button { x = 284, y = 572, w = 228, h = 62, label = "Pomodoro", onTap = function() page = "pomodoro" end }
  ink.text(276, 690, "Runs while this app is open", { size = "small", align = "center" })
end

local function drawPomodoro()
  local function set(field, value)
    times[field.key] = math.max(1, math.min(field.max, value))
    ink.save("pomodoro", times)
  end
  for i, field in ipairs(FIELDS) do
    local y = 150 + 104 * (i - 1)
    local value = times[field.key]
    ink.text(48, y + 32, field.name, { size = "label" })
    ink.button { x = 252, y = y, w = 64, h = 64, label = "-", size = "title",
      onTap = function() set(field, value > field.step and value - field.step or value - 1) end }
    ink.button { x = 324, y = y, w = 116, h = 64, label = value .. field.unit,
      onTap = function() ask(field.name, field.max, function(number) set(field, number) end) end }
    ink.button { x = 448, y = y, w = 64, h = 64, label = "+", size = "title",
      onTap = function() set(field, value < field.step and field.step or value + field.step) end }
    ink.line(48, y + 84, 512, y + 84, 1)
  end
  ink.text(276, 580, "Tap a number to type your own", { size = "small", align = "center" })
  ink.button { x = 40, y = 632, w = 472, h = 62, label = "Start", dark = true,
    onTap = function() start(times.focus, "focus", 1) end }
end

local function drawFinished()
  ink.rect(40, 250, 472, 200, { fill = "black", radius = 24 })
  local text = "Time is up"
  if finished.phase then text = finished.phase == "focus" and "Time for a break" or "Break is over" end
  ink.text(276, 350, text, { size = finished.phase and "title" or "big", bold = true, align = "center", white = true })
  if not finished.phase then
    ink.button { x = 40, y = 632, h = 62, label = "OK", dark = true, onTap = stop }
    return
  end
  local phase, round = following(finished.phase, finished.round)
  local note = NAMES[phase] .. ", " .. times[phase] .. " min"
  if phase == "focus" then note = note .. " (" .. round .. " of " .. times.rounds .. ")" end
  ink.text(276, 510, "Next: " .. note, { size = "label", align = "center" })
  ink.button { x = 40, y = 632, w = 228, h = 62, label = "Stop", onTap = stop }
  ink.button { x = 284, y = 632, w = 228, h = 62, label = "Start", dark = true,
    onTap = function() startNext(finished.phase, finished.round) end }
end

local function pauseOrCarryOn()
  local seconds = left()
  if timer.left then
    timer.left = nil
    timer.ends = ink.date().t + seconds
  else
    timer.left = seconds
    timer.ends = nil
  end
  keep()
  schedule()
end

function ink.draw()
  local inPomodoro = page == "pomodoro" or (timer or finished or {}).phase
  ink.header(inPomodoro and "Pomodoro" or "Timer")
  if finished then return drawFinished() end
  if not timer then
    if inPomodoro then drawPomodoro() else drawChoices() end
    return
  end

  if timer.phase then
    local name = NAMES[timer.phase]
    if timer.phase == "focus" then name = name .. " " .. timer.round .. " of " .. times.rounds end
    ink.text(276, 200, name, { size = "label", bold = true, align = "center" })
  end
  local seconds = left()
  local text = seconds > 60 and math.ceil(seconds / 60) .. " min" or seconds .. " sec"
  ink.text(276, 300, text, { size = "big", bold = true, align = "center" })
  if timer.left then
    ink.text(276, 346, "Paused", { align = "center" })
  else
    local at = ink.date(timer.ends)
    ink.text(276, 346, string.format("Until %02d:%02d", at.hour, at.min), { align = "center" })
  end
  ink.rect(72, 400, 408, 16, { radius = 8 })
  local filled = 408 * (timer.length - seconds) // timer.length
  if filled >= 16 then ink.rect(72, 400, filled, 16, { fill = "black", radius = 8 }) end
  if timer.phase then
    ink.button { x = 162, y = 480, w = 228, h = 62, label = timer.phase == "focus" and "Skip to break" or "Skip break",
      onTap = function() startNext(timer.phase, timer.round) end }
  end
  ink.button { x = 40, y = 632, w = 228, h = 62, label = "Stop", onTap = stop }
  ink.button { x = 284, y = 632, w = 228, h = 62, label = timer.left and "Carry on" or "Pause", dark = true,
    onTap = pauseOrCarryOn }
end
