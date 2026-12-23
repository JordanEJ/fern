-- Notes: to-dos to tick off, and longer notes.
local todos = ink.load("todos") or {}
local notes = ink.load("notes") or {}
local tab = ink.load("tab") or "todos"
local open = nil -- index of the note on screen

local function show(name)
  tab = name
  ink.save("tab", name)
end

local function tabs()
  for i, t in ipairs { { "todos", "To-dos" }, { "notes", "Notes" } } do
    ink.button { x = 40 + 240 * (i - 1), y = 132, w = 232, h = 48, label = t[2], dark = tab == t[1],
      onTap = function() show(t[1]) end }
  end
end

local function empty(text) ink.text(276, 400, text, { size = "label", align = "center" }) end

local function drawTodos()
  local items, done = {}, 0
  for i, todo in ipairs(todos) do
    items[i] = { label = todo.text, check = todo.done }
    if todo.done then done = done + 1 end
  end
  if #items == 0 then empty("Nothing to do.") end
  ink.list { id = "todos", y = 196, row = 66, bottom = 600, items = items, onTap = function(i)
    todos[i].done = not todos[i].done
    ink.save("todos", todos)
  end }
  ink.button { x = 40, y = 616, w = done > 0 and 232 or 472, label = "Add", dark = true, onTap = function()
    ink.prompt("New to-do", "", function(text)
      if not text or text == "" then return end
      table.insert(todos, { text = text, done = false })
      ink.save("todos", todos)
    end)
  end }
  if done > 0 then
    ink.button { x = 280, y = 616, w = 232, label = "Clear done", onTap = function()
      for i = #todos, 1, -1 do
        if todos[i].done then table.remove(todos, i) end
      end
      ink.save("todos", todos)
    end }
  end
end

local function drawNotes()
  local items = {}
  for i, note in ipairs(notes) do
    items[i] = { label = note.text, sub = note.date, arrow = true }
  end
  if #items == 0 then empty("No notes yet.") end
  ink.list { id = "notes", y = 196, row = 80, bottom = 600, items = items, onTap = function(i) open = i end }
  ink.button { x = 40, y = 616, label = "New note", dark = true, onTap = function()
    ink.prompt("New note", "", function(text)
      if not text or text == "" then return end
      local now = ink.date()
      table.insert(notes, 1, { text = text, date = string.format("%d/%d/%d", now.day, now.month, now.year) })
      ink.save("notes", notes)
    end)
  end }
end

local function drawNote()
  local note = notes[open]
  ink.header("Note")
  ink.text(48, 146, note.date, { size = "small" })
  ink.paragraph(48, 172, 456, note.text, { size = "label", lines = 13 })
  ink.button { x = 40, y = 668, w = 232, label = "Delete", onTap = function()
    ink.menu("Delete this note?", { "Delete", "Keep" }, function(choice)
      if choice ~= 1 then return end
      table.remove(notes, open)
      open = nil
      ink.save("notes", notes)
    end)
  end }
  ink.button { x = 280, y = 668, w = 232, label = "Edit", dark = true, onTap = function()
    ink.prompt("Edit note", note.text, function(text)
      if not text or text == "" then return end
      note.text = text
      ink.save("notes", notes)
    end)
  end }
end

function ink.draw()
  if open then return drawNote() end
  ink.header("Notes")
  tabs()
  if tab == "todos" then drawTodos() else drawNotes() end
end

function ink.back()
  if not open then return false end
  open = nil
  return true
end
