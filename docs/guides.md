# Where the guides come from

Survival has guides that are read when there is nobody to ask, so a wrong
number in them can hurt somebody. They are kept under these rules.

- **Nothing without a page.** Every part of `shell-qt/qml/daily/Guides.qml`
  names the pages it was read on, and the app shows them under the text.
  `tests/survive.cpp` fails if a part names none, or one that is not listed.
- **Only those whose job it is:** health services, civil protection, the Red
  Cross, weather and aviation services. Not from memory, not from a blog, and
  not from a language model.
- **Where two differ, the more careful one.** For water, 3 minutes of boiling
  from 1,000 metres, as the Environmental Protection Agency says.
- **What could not be found was left out,** however well known.

All pages were read on 2 January 2027. Go over them before each release.
Three were read through a search engine's copy, because their site could not be
opened from where this was written: the Forest Service, the Coast Guard, and
the European Union's page about 112.

## Left out, because no such page was found

- "Three minutes without air, three days without water."
- Making a tourniquet out of a belt.
- Disinfecting water in the sun, and water from radiators or a toilet tank.
- Finding north with a watch, a shadow or the stars, and walking times.
- Wild plants and how to tell whether they can be eaten.
- Lying down on burnt ground in a wildfire, and a damp cloth against smoke.
- The calm in the eye of a hurricane.
- Citizens' band, FRS and PMR channels, and 112 from a phone with no card.
- How much each thing in a house uses, and calories for each day.

## Checked in another way

- Sun and moon: against the PyEphem almanac for London, Sydney and Mexico City.
- Morse and the radio alphabet: against the FAA's Aeronautical Information
  Manual, table 4-2-2.
- Signs on the ground: against its figure 6-2-1.

To correct something, change the words, the page in `sources` and the date in
`read`, and say in the commit which page it was.
