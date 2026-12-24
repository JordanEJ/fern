# Writing apps

An app is a folder in `/apps` on the SD card. Copy the folder on, open **Apps**, and it is there.
Nothing has to be compiled. The apps in [`apps/`](../apps) are good examples to start from.

```
/apps/hello/
  app.json    what it is called and what it needs
  main.lua    the program (Lua 5.4)
  icon.bmp    optional: black and white BMP, up to 60 x 60
```

## app.json

```json
{
  "id": "hello",
  "name": "Hello",
  "version": "1.0",
  "api": 1,
  "icon": "icon.bmp",
  "permissions": {
    "network": ["https://api.example.com", "http://192.168.1.20:8080"],
    "storage": true,
    "keepAwake": true
  }
}
```

- `id`: lower-case letters, digits, `-`, `_` and `.`. Saved data and the user's approval belong to it.
- `network`: up to 4 sites, `https`, or plain `http` for addresses on the home network, each with its port if it has one. The app can read from these and no others.
  `https://*.example.com` covers every address under `example.com`.
- `storage`: allows `ink.save`. `keepAwake`: allows `ink.awake`.

The reader asks the user to approve this list before any of the app's code runs. It remembers the answer,
and asks again if the list changes. **Settings > Apps** shows every app and changes the answer.

## A whole app

```lua
local count = 0

function ink.draw()
  ink.header("Hello")
  ink.text(276, 300, "Tapped " .. count .. " times", { size = "label", align = "center" })
  ink.button { x = 40, y = 632, label = "Tap", dark = true, onTap = function() count = count + 1 end }
end
```

`ink.draw` paints the whole screen. It runs after every handler, so change your variables and the screen
follows. A handler that changed nothing visible can `return false` to skip that.

## Handlers you can define

| Function | When |
| --- | --- |
| `ink.init()` | once, at the start |
| `ink.draw()` | whenever the screen must be painted |
| `ink.tap(x, y)` | a tap that hit no button or list row |
| `ink.swipe(direction)` | `"up"`, `"down"`, `"left"` or `"right"` |
| `ink.key(name)` | side buttons: `"next"`, `"previous"`, `"confirm"` |
| `ink.back()` | Home key or back arrow. Return `true` if you went back a screen; otherwise the app closes |

While page arrows are on screen, swipes and side buttons turn pages and do not reach the app. Pressing Home
three times quickly always closes an app.

## Drawing

The screen is 552 x 768. Keep content between `ink.left` (48) and `ink.right` (504), below y = 130.
A text's `y` is the middle of its line. There is no scrolling: use pages.

| Function | Options |
| --- | --- |
| `ink.header(title)` | clock, battery, back arrow and title |
| `ink.text(x, y, text, options)` returns its width | `size` = `"small"`, `"body"`, `"label"`, `"title"`, `"big"`; `bold`, `white`, `align` = `"left"`, `"center"`, `"right"`; `width` shortens it to fit |
| `ink.paragraph(x, y, width, text, options)` returns the y below it | `size`, `bold`, `lines`; here `y` is the top |
| `ink.textWidth(text, options)` | `size`, `bold` |
| `ink.line(x1, y1, x2, y2, thickness)` | |
| `ink.rect(x, y, w, h, options)` | `fill` = `"black"`, `"dark"`, `"gray"`, `"white"`; `line` thickness; `radius`; `corners = "top"` rounds only the top of a filled one |
| `ink.circle(x, y, radius, options)` | `fill`, `line` |
| `ink.image(file, x, y, maxWidth, maxHeight)` | a BMP in the app's folder |
| `ink.button { x, y, w, h, label, dark, size, onTap, value }` | `onTap` receives `value` |
| `ink.list { items, onTap }` | see below |
| `ink.pager(page, pages, function(page) end)` | page arrows for screens that load a page at a time |
| `ink.redraw()`, `ink.refresh()` | paint again; `refresh` also clears ghosting with a flash |

`ink.list` splits itself into pages. An item is a text, or a table with `label`, `sub`, `value`, `check`
(`true` or `false` draws a tick box) and `arrow`. `onTap` receives the item's number. Options: `y`,
`bottom`, `row` (height), `id` (one per list, to remember its page). For long lists give `count` and
`item = function(number) return ... end` in place of `items`.

## Web, data, time

| Function | |
| --- | --- |
| `ink.get(url, headers, function(status, body) end)` | reads a page without blocking; `headers` can be left out. On failure `status` is nil and `body` is `"wifi"`, `"failed"` or `"too_large"` (over 96 KB) |
| `ink.get(url, headers, done, function(piece) end)` | the same for long answers, up to 8 MB: the text comes in pieces, then `done(status, "")`. Return `false` from the piece handler to leave the screen alone |
| `ink.wifi(false)` | finished with Wi-Fi: it goes off as soon as nothing is waiting |
| `ink.wifi(true, function(connected) end)` | joins Wi-Fi before the first `ink.get`, to save time; the function can be left out |
| `ink.json(text)`, `ink.toJson(value)` | `ink.json` returns nil when the text is not JSON |
| `ink.save(name, value)`, `ink.load(name)` | kept between runs, up to 256 KB for the app |
| `ink.asset(file)` | the text of a file in the app's folder, or nil |
| `require("name")` | another Lua file in the app's folder |
| `ink.date([t])` | local time: `year`, `month`, `day`, `hour`, `min`, `sec`, `weekday` (1 = Monday), `t` (seconds). Takes such a `t`, `{ year =, month =, day = }`, or `{ utc = }` with seconds since 1970 in UTC |
| `ink.after(ms, fn)`, `ink.every(ms, fn)`, `ink.cancel(id)` | timers, 200 ms or more |
| `ink.millis()` | milliseconds since the reader started |
| `ink.prompt(title, text, function(text) end)` | the keyboard; nil when cancelled |
| `ink.menu(title, { "one", "two" }, function(number) end)` | a pop-up choice; not called when dismissed |
| `ink.awake(true)` | no automatic sleep |
| `ink.blink(times)` | flashes the front light |
| `ink.exit()`, `ink.log(text)` | |

Wi-Fi comes on with the first `ink.get`, joins a network saved in Settings, and goes off when the app
closes. Call `ink.wifi(false)` once you have what you need, to save the battery; a later `ink.get` turns it
on again, which takes a few seconds. Wi-Fi that the user had already turned on always stays on. Apps
without `network` in app.json cannot use Wi-Fi.

Only GET requests exist, and redirects are not followed. Certificates of `https` sites are not checked,
as in the rest of the firmware, so do not send valuable keys over networks you do not trust.

## Limits

2 MB of memory, about 45 levels of nested calls or brackets, 3 seconds per handler, 16 timers, 16 waiting requests. An app that breaks a limit or has an
error is stopped, and the screen says why, with the file and line.
