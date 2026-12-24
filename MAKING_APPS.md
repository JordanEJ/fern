# Make your own apps

Apps for Fern are small Lua programs on the SD card. You need a text editor and nothing else: there is
nothing to compile, and you do not have to rebuild or reinstall Fern.

An app can draw anything on the screen, show buttons, lists and pages, ask for text, keep data between
runs, and read from websites or servers on your home network that you approve.

- [Your first app](#your-first-app)
- [An app that uses the internet](#an-app-that-uses-the-internet)
- [Keys and other private settings](#keys-and-other-private-settings)
- [Designing for the screen](#designing-for-the-screen)
- [When something goes wrong](#when-something-goes-wrong)
- [Reference](#reference)

The apps in [`apps/`](apps) are complete examples: **Notes** (lists and the keyboard), **Timer** (timers,
staying awake) and **Calendar** (long downloads, several files).

## Your first app

An app is a folder:

```
/apps/hello/
  app.json    what it is called and what it needs
  main.lua    the program (Lua 5.4)
  icon.bmp    optional: black and white BMP, up to 60 x 60
```

1. On your computer, make a folder called `hello`.

2. In it, make `app.json`:

   ```json
   {
     "id": "hello",
     "name": "Hello",
     "version": "1.0",
     "api": 1,
     "permissions": { "storage": true }
   }
   ```

3. Next to it, make `main.lua`:

   ```lua
   local count = ink.load("count") or 0

   function ink.draw()
     ink.header("Hello")
     ink.text(276, 300, "Tapped " .. count .. " times", { size = "label", align = "center" })
     ink.button { x = 40, y = 632, label = "Tap", dark = true, onTap = function()
       count = count + 1
       ink.save("count", count)
     end }
   end
   ```

4. Put the folder in `apps` on the SD card. Either put the card in your computer, or connect the reader
   by USB and choose **Settings > Books and files > File transfer > USB Drive**. Eject the card when it is
   done.

5. Open **Apps** on the reader and tap **Hello**. The first time, Fern shows what the app wants to use and
   asks whether that is all right.

To change the app, edit the file on the card and open the app again.

The whole idea is in those few lines. `ink.draw` paints the screen from your variables. A tap changes a
variable, and Fern calls `ink.draw` again. You never have to update the screen yourself.

## An app that uses the internet

This one shows how many people have starred CrossPoint on GitHub. The site has to be listed in
`app.json`; the app can reach no other.

```json
{
  "id": "stars",
  "name": "Stars",
  "version": "1.0",
  "api": 1,
  "permissions": {
    "network": ["https://api.github.com"],
    "storage": true
  }
}
```

```lua
local stars = ink.load("stars") -- what we found last time, or nil
local problem = nil
local busy = false

local function refresh()
  if busy then return end
  problem = nil
  busy = ink.get("https://api.github.com/repos/crosspoint-reader/crosspoint-reader", function(status, body)
    busy = false
    ink.wifi(false) -- finished with Wi-Fi, which saves the battery
    local answer = status == 200 and ink.json(body)
    if answer then
      stars = answer.stargazers_count
      ink.save("stars", stars)
    elseif body == "wifi" then
      problem = "No Wi-Fi. Join a network in Settings first."
    else
      problem = "Could not reach GitHub."
    end
  end)
end

function ink.init() refresh() end

function ink.draw()
  ink.header("Stars")
  ink.text(276, 280, stars or "...", { size = "big", bold = true, align = "center" })
  ink.text(276, 340, problem or busy and "Updating..." or "stars on GitHub", { align = "center" })
  ink.button { x = 40, y = 632, label = "Refresh", onTap = refresh }
end
```

Things worth copying:

- **`ink.get` does not wait.** It returns at once, and your function runs when the answer arrives. The app
  keeps reacting to taps meanwhile.
- **Show what you saved first.** Joining Wi-Fi takes a few seconds, so an app that starts with the last
  answer feels much faster.
- **Every screen needs its own way out of "loading".** Always handle the answer that never came, and offer
  to try again.
- **Turn Wi-Fi off** with `ink.wifi(false)` when you have what you need. Fern leaves it on if the user had
  already turned it on.

## Keys and other private settings

Do not write an API key into `main.lua`: you will want to share that file one day. Put it in a file of its
own, such as `config.json`, and read it from there:

```lua
local config = ink.json(ink.asset("config.json") or "") or {}
if not config.key then
  -- tell the user which file to make
end
ink.get(address, { Authorization = "Bearer " .. config.key }, done)
```

Share a `config.example.json` without the key. This repository ignores `apps/*/config.json`, so a key does
not end up on GitHub by accident. Prefer `https`; plain `http` works only for addresses on the home
network, and anyone on that network can read it.

## Designing for the screen

- **No scrolling.** Everything fits on one screen, or is split into pages with `ink.list` or `ink.pager`.
- **Every change takes about half a second.** Only what changed is redrawn, so avoid moving everything
  around, and do not animate.
- **Black and white.** `"dark"` and `"gray"` are patterns of dots. They suit bars and areas, not thin lines
  or text.
- **Fingers are big.** Give buttons their normal height, and list rows at least 36 pixels.
- **Keep to the margins**: 48 to 504 across, and 130 to 682 down when there are page arrows.

## When something goes wrong

- **The app is not in the list.** `app.json` is missing, is not valid JSON, or is one folder too deep. It
  must be `/apps/hello/app.json`.
- **"Hello stopped".** The screen shows the file and line of the mistake. Fix it and open the app again.
- **"No Wi-Fi".** Apps use networks that were saved in Settings.
- **A request fails though Wi-Fi works.** Check that `network` has exactly that address, with `http` or
  `https` and the port. Redirects are not followed.
- **To see what the app is doing**, write `ink.log("text")` and read the reader's USB serial output at
  115200 baud.

You can also try apps on a computer, without a reader. Put them in `fs_/apps/` in this repository, then:

```
brew install sdl2 openssl@3
pio run -e simulator_eego_a4 -t run_simulator
```

The first line is for macOS. `pio` is [PlatformIO](https://platformio.org/install/cli).

## Reference

### app.json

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

### How an app runs

`ink.draw` paints the whole screen. It runs after every handler, so change your variables and the screen
follows. A handler that changed nothing visible can `return false` to skip that.

### Handlers you can define

| Function | When |
| --- | --- |
| `ink.init()` | once, at the start |
| `ink.draw()` | whenever the screen must be painted |
| `ink.tap(x, y)` | a tap that hit no button or list row |
| `ink.hold(x, y)` | a finger held for half a second outside buttons and list rows; no tap follows |
| `ink.swipe(direction)` | `"up"`, `"down"`, `"left"` or `"right"` |
| `ink.key(name)` | side buttons: `"next"`, `"previous"`, `"confirm"` |
| `ink.back()` | Home key or back arrow. Return `true` if you went back a screen; otherwise the app closes |

While page arrows are on screen, swipes and side buttons turn pages and do not reach the app. Pressing Home
three times quickly always closes an app.

### Drawing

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

### Web, data, time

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

### Limits

2 MB of memory, about 45 levels of nested calls or brackets, 3 seconds per handler, 16 timers, 16 waiting requests. An app that breaks a limit or has an
error is stopped, and the screen says why, with the file and line.
