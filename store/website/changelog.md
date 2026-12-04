# Changelog

## 0.3.0

- Settings: each switch's line fits beside it (two ran under their switches).
- Trucks: the Ox has a proper raised bonnet with a slatted grille, and each
  truck has its own face (slots, bars, a low intake, round or square lamps).
- Weather leaves marks: puddles in the ruts after rain, snow and sand that
  settle over the ground and fill the tracks, fallen leaves in autumn.
- Clouds cast drifting shadows over the land; storms throw visible lightning
  bolts, and rain slants with the wind.
- The sun casts shadows from the truck, rocks and animals, longer as it sets.
- The camera pulls back a little with speed and dips on hard landings.
- Dust, spray and snow puffs dim at night instead of glowing; they and the
  wheels cost less to draw, which pays for the new effects.
- The engine breathes: white vapour from a cold engine or in cold air, the
  Ox's diesel puffing soot as you put your foot down, and steam from the
  grille when an engine boils over (labouring slowly in the desert heat).
- The Ox looks like a truck, not a tractor: a sloped bonnet, its lamps up
  either side of the grille, a lower cab with a raked screen, no stack.
- Fenders are one clean band round the tyre (they showed notches), and the
  dark line round the truck is gone.
- A parked truck no longer throws dust or mud from the last wheel to move.
- The board's heat: the game reads the battery's temperature as well as the
  chip's and eases off when either runs warm. When the board itself is too
  hot (its battery past 55 C: its spot, the sun, a charger), the title and
  the pause card say so. Asleep, the touch panel is read less often.
- A level for each driver, Easy, Normal or Hard (tap it on the drivers
  card). Easy: tows at half price, no damage, and a stuck truck goes into low
  range by itself. Hard: dearer fuel and repairs, a shorter slate, and knocks
  cost more.
- Challenge trails keep every driver's best time. The start says the best on
  the board, a pale truck drives the leader's run alongside you, and the
  finish says where your time stands; the clock shows on the way.
- The trail of the day: each day one of the trails you have found pays extra
  when run that day (said when you set off, and marked on the map). Five days
  earn a new achievement, Daily driver. On the network the board learns the
  date from the internet's time servers (pool.ntp.org); without it the game's
  own days count.
- The winch says what it is on: a strap round a pine or a birch (drawn
  round the trunk, in yellow), a chain round a boulder.
- Damage shows: as the truck takes knocks its sides dent and scrape, a
  headlamp cracks (and stays dark at night), and at worst the front bumper's
  end hangs loose. A repair puts it all right.
- Calls on the radio: now and then, while you drive free of jobs and trails,
  another driver stuck in the mud, sand or snow a few hundred metres off asks
  for a pull. Go and winch them out and they pay what a tow would have cost.
- A weather report at camps, under Rest: a storm blowing now and how long it
  has left, when the next is due ("a blizzard this afternoon, in 3 h"), or
  fair. Resting through a storm that was due lets it blow through.

## 0.2.0

- Tows priced by how far out you are from the nearest camp and how bad the
  spot is (a bog, a slope, deep water, on its roof, night, a storm); repairs
  by what the truck is worth. Short of Marks: pay what you have and owe the
  rest, hand over a part, or wait for someone passing (a search party far out).
- Round tyres that stay inside their arches, fitted to each truck; wheels
  spinning in mud, sand or snow dig in and show it.
- Two new truck bodies, a low desert runner with a cage (the Jackal) and an
  old flatbed crawler (the Ox), and each truck keeps its own paint.
- Twenty-five achievements, a records card in the logbook, and how much of the
  land is done on the title.
- The title: the driver, Play or Continue, and Settings (the switches and the
  volume on a card of their own); up to four drivers, each with their own
  expedition; and music of its own. Its ribbon is a message board once you
  have an expedition: the achievement nearest, the next truck or pass, where
  you left off, and a tip.
- With the Interaction module: the panel follows the room's light (dimmer in
  the dark), and the title or the pause card left alone for three minutes goes
  to sleep, dark and quiet, until a touch or someone moving near the board
  wakes it (Room sensors, in Settings).
- With the camera module: a photo for each driver's badge (the camera button
  on the drivers card), and a third page in the paint shop that paints the
  truck any colour you hold up to the camera, each truck its own.
- Going to the title from the pause card, and Continue on the title, take a
  moment instead of six seconds: the land is no longer made again when it is
  the one already there (the title shows the land last driven). When one has
  to be made (another driver's, a new land), the button says so at once
  ("Going to the title screen..." or "Loading Fox's expedition..."), and a tap
  made meanwhile no longer lands on the screen that comes up.
- A land is made in about two seconds instead of six (switching to a driver
  on another land, a new land, the first title after switching on): the
  rivers' curves no longer go through the board's slow sine. Every land is the
  same as before.
- The game looks after the board's heat: when the chip runs warm on a long
  drive it eases off to 20 frames a second (15 if it is hot) until it has
  cooled, and the pause card says so.
- The store page's links (the source code, reporting a problem) go to the
  right place.
- And many smaller changes: the whole history is in
  [CHANGELOG.md](https://github.com/gkostadinov/ridgeback/blob/main/CHANGELOG.md).

## 0.1.0

- Ridgeback as an app of its own for the board: the game draws in fast memory
  and sends its frames straight to the screen, a locked 30 frames a second, with
  its HUD and menus at the screen's full resolution.
- Sound: the engine hums with the revs (a winch's whine, tyres spinning), wind,
  rain, birds and crickets around you, and the game's effects over them.
- The Interaction module's buttons are pedals; the motor buzzes on knocks.
- Shares the saved expedition and settings with Ridgeback in Glimdock.
