COUNTER-STRIKE XB: YOUR OWN BORDERS

A border is a picture that fills the black bars around the game. The bars are there when the game's shape is not your
screen's: 4:3 on a wide screen, 21:9 on a 16:9 one, or the intro movies, which are
always 4:3.

Nothing in this folder is needed by the game. You cannot break anything here.


ADD ONE

1. Put a PNG or JPG picture in this folder (the one this file is in, beside settings.ini).
2. In the game press F1, open Display and step through Border until its name comes up. config.exe has the same list,
   and so does Settings on Linux.

The file's name is the name in the list: "My team.png" is shown as My team. Up to 60 letters, without ; = ? or quotes.
The game does not have to be started again. Save a picture you are working on, and the game shows the change within a
second or two.

Where this folder is:
  Windows          %LOCALAPPDATA%\CounterStrikeXB\borders
  Linux            CounterStrikeXB/borders beside the AppImage
  Android          Android/data/org.counterstrikexb.recomp/files/CounterStrikeXB/borders (from a PC, by cable)
  RecompLauncher   borders in the game's data folder ("Open the settings folder")
"Add your own borders" in F1, Display opens it. On Android it lets you pick a picture from the phone instead.


MAKE ONE

Draw a whole screen: 1920 x 1080, or 2560 x 1440 or 3840 x 2160 for sharper big screens (8192 at most each way). The
game covers the middle. How much of each side is seen, for a picture of 1920 x 1080 and the game in 4:3:

  16:10 screen     144 pixels
  16:9 screen      240 pixels
  20:9 phone       480 pixels
  21:9 screen      540 pixels

So keep what matters within 144 pixels of the left and right edge, and let the drawing go on to about 540.

"example\My border.png" shows these parts in colours. Copy it here, draw over it and save it under your own name.

See-through parts of a PNG are black.


MORE CONTROL (you can leave this out)

A text file with the picture's name and .ini ("My team.ini" beside "My team.png"):

  fit = edges
  line = 3
  line_color = E2C62A
  shadow = 30

fit         edges    as above: the left half at the screen's left edge, the right half at its right edge, never
                     cropped there. This is what you get without the file. (Bars above and below the game: the top
                     half at the top, the bottom half at the bottom.)
            cover    one picture over the whole screen, in its own shape, what does not fit is cut off: for photos
            stretch  one picture pulled to the screen's shape
            tile     the picture at its own size, again and again: for small patterns
line        a line around the game: how many pixels wide, on a screen of 1080 lines. 0: none
line_color  its colour: red, green and blue as on web pages
shadow      a soft shadow beside the game: how many pixels wide. 0: none


CHANGE ONE OF THE GAME'S

The ones that come with the game are in the "borders" folder where the game is installed (Windows). Updates replace
them, so do not change them there. Copy one here instead, with its .ini: a picture here with the same name is used in
place of the game's. Blueprint, Radar, Desert, Crates, Steel, Camouflage, Hazard and Midnight are theirs.
