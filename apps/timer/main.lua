-- Timer: counts down while the app is open. The end time is saved, so a timer
-- that is still running carries on when the app is opened again.
local PRESETS = { 1, 3, 5, 10, 15, 20, 25, 30, 45 }

local timer = ink.load("timer") -- { ends =, length = } or { left =, length = } when paused
local finished = false
local ticking = nil

local function left()
  if timer.left then return timer.left end
  return math.max(0, timer.ends - ink.date().t)
end

local function keep()
  ink.save("timer", timer)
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

tick = function()
  ticking = nil
  if timer and left() == 0 then
    timer = nil
    finished = true
    keep()
    ink.blink(5)
    ink.refresh()
    return
  end
  schedule()
end

local function start(minutes)
  finished = false
  timer = { ends = ink.date().t + minutes * 60, length = minutes * 60 }
  keep()
  schedule()
end

function ink.init()
  if not timer then return end
  if not timer.left and left() == 0 then
    timer = nil
    finished = true
  end
  keep()
  schedule()
end

local function drawChoices()
  ink.text(276, 160, "How long?", { size = "label", bold = true, align = "center" })
  for i, minutes in ipairs(PRESETS) do
    ink.button { x = 40 + 160 * ((i - 1) % 3), y = 200 + 116 * ((i - 1) // 3), w = 152, h = 100,
      label = minutes .. " min", size = "title", onTap = function() start(minutes) end }
  end
  ink.button { x = 40, y = 572, h = 62, label = "Other…", onTap = function()
    ink.prompt("Minutes", "", function(text)
      local minutes = tonumber(text or "")
      if minutes and minutes > 0 and minutes <= 1440 then start(math.ceil(minutes)) end
    end)
  end }
  ink.text(276, 690, "Runs while this app is open", { size = "small", align = "center" })
end

function ink.draw()
  ink.header("Timer")
  if finished then
    ink.rect(40, 250, 472, 200, { fill = "black", radius = 24 })
    ink.text(276, 350, "Time is up", { size = "big", bold = true, align = "center", white = true })
    ink.button { x = 40, y = 632, h = 62, label = "OK", dark = true, onTap = function() finished = false end }
    return
  end
  if not timer then return drawChoices() end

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
  ink.button { x = 40, y = 632, w = 228, h = 62, label = "Stop", onTap = function()
    timer = nil
    keep()
    schedule()
  end }
  ink.button { x = 284, y = 632, w = 228, h = 62, label = timer.left and "Carry on" or "Pause", dark = true, onTap = function()
    if timer.left then
      timer = { ends = ink.date().t + timer.left, length = timer.length }
    else
      timer = { left = left(), length = timer.length }
    end
    keep()
    schedule()
  end }
end
