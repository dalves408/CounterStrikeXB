/* Written by scripts/make_options.py from cs_options.json: change that. */
enum { CS_TAB_DISPLAY, CS_TAB_GENERAL, CS_TAB_INPUT, CS_TAB_BUTTONS, CS_TAB_KEYS, CS_TAB_TOUCH, CS_TABS };
const char *const cs_tab_name[CS_TABS] = { "Display", "General", "Input", "Buttons", "Keys", "Touch" };
static const CsChoice L0[] = { { "1x  (480p)", 2, "1" }, { "2x  (1080p)", 4, "2" }, { "3x  (1440p)", 6, "3" }, { "4x  (4K, lighter)", 8, "4" }, { "4.5x  (4K)", 9, "4.5" }, { "5x  (4K, sharpest)", 10, "5" } };
static const CsChoice L1[] = { { "Off", 0, "0" }, { "On", 1, "1" } };
static const CsChoice L2[] = { { "4:3 (Xbox)", 0, "0" }, { "Your screen", 1, "1" }, { "3:2", 150, "3:2" }, { "16:10", 160, "16:10" }, { "5:3", 167, "5:3" }, { "16:9", 178, "16:9" }, { "2:1", 200, "2:1" }, { "21:9", 233, "21:9" } };
static const CsChoice L3[] = { { "Off (black)", 0, "off" }, { "Blueprint", 1, "Blueprint" }, { "Radar", 2, "Radar" }, { "Desert", 3, "Desert" }, { "Crates", 4, "Crates" }, { "Steel", 5, "Steel" }, { "Camouflage", 6, "Camouflage" }, { "Hazard", 7, "Hazard" }, { "Midnight", 8, "Midnight" } };
static const CsChoice L4[] = { { "Off", 0, "0" }, { "On (fill the window)", 1, "1" } };
static const CsChoice L5[] = { { "30", 30, "30" }, { "60", 60, "60" }, { "72", 72, "72" } };
static const CsChoice L6[] = { { "Vulkan", 0, "vulkan" }, { "Direct3D 11", 1, "d3d11" } };
static const CsChoice L7[] = { { "Off", 1, "1" }, { "2x MSAA", 2, "2" }, { "4x MSAA", 4, "4" }, { "8x MSAA", 8, "8" } };
static const CsChoice L8[] = { { "Off", 1, "1" }, { "2x", 2, "2" }, { "4x", 4, "4" }, { "8x", 8, "8" }, { "16x", 16, "16" } };
static const CsChoice L9[] = { { "English", 0, "en" }, { "Fran\303\247ais", 1, "fr" }, { "Italiano", 2, "it" }, { "Espa\303\261ol", 3, "es" }, { "\355\225\234\352\265\255\354\226\264", 4, "ko" } };
static const CsChoice L10[] = { { "0%", 0, "0" }, { "10%", 10, "10" }, { "20%", 20, "20" }, { "30%", 30, "30" }, { "40%", 40, "40" }, { "50%", 50, "50" }, { "60%", 60, "60" }, { "70%", 70, "70" }, { "80%", 80, "80" }, { "90%", 90, "90" }, { "100%", 100, "100" } };
static const CsChoice L11[] = { { "Off", 0, "0" }, { "Always on", 1, "1" }, { "Push to talk", 2, "2" } };
static const CsChoice L12[] = { { "25%", 25, "25" }, { "50%", 50, "50" }, { "75%", 75, "75" }, { "100%", 100, "100" }, { "150%", 150, "150" }, { "200%", 200, "200" } };
static const CsChoice L13[] = { { "Off", 0, "0" }, { "Low", 1, "1" }, { "Medium", 2, "2" }, { "High", 3, "3" } };
static const CsChoice L14[] = { { "0.5x", 50, "50" }, { "0.75x", 75, "75" }, { "1x", 100, "100" }, { "1.5x", 150, "150" }, { "2x", 200, "200" }, { "3x", 300, "300" } };
static const CsChoice L15[] = { { "Hold", 0, "0" }, { "Toggle", 1, "1" } };
static const CsChoice L16[] = { { "Auto", 1, "1" }, { "All (no check)", 2, "2" } };
static const CsChoice L17[] = { { "Auto", 0, "auto" }, { "Keyboard", 1, "keyboard" }, { "Xbox (original)", 2, "xbox" }, { "Xbox 360", 3, "xbox360" }, { "Xbox One / Series", 4, "xboxone" }, { "PlayStation 4", 5, "ps4" }, { "PlayStation 5", 6, "ps5" }, { "Switch Pro", 7, "switch" }, { "Joy-Con", 8, "joycon" } };
static const CsChoice L18[] = { { "A / Cross", 0, "a" }, { "B / Circle", 1, "b" }, { "X / Square", 2, "x" }, { "Y / Triangle", 3, "y" }, { "LB / L1", 4, "lb" }, { "RB / R1", 5, "rb" }, { "LT / L2", 6, "lt" }, { "RT / R2", 7, "rt" }, { "Left stick click", 8, "ls" }, { "Right stick click", 9, "rs" }, { "Back / Share", 10, "back" }, { "Start / Options", 11, "start" } };
static const CsChoice L19[] = { { "Auto", 0, "0" }, { "Always", 1, "1" }, { "Off", 2, "2" } };
static const CsChoice L20[] = { { "60%", 60, "60" }, { "70%", 70, "70" }, { "80%", 80, "80" }, { "90%", 90, "90" }, { "100%", 100, "100" }, { "110%", 110, "110" }, { "120%", 120, "120" }, { "130%", 130, "130" }, { "140%", 140, "140" }, { "150%", 150, "150" } };
static const CsChoice L21[] = { { "20%", 20, "20" }, { "40%", 40, "40" }, { "60%", 60, "60" }, { "80%", 80, "80" }, { "100%", 100, "100" } };
static const CsChoice L22[] = { { "0.5x", 50, "50" }, { "0.75x", 75, "75" }, { "1x", 100, "100" }, { "1.25x", 125, "125" }, { "1.5x", 150, "150" }, { "2x", 200, "200" }, { "3x", 300, "300" }, { "4x", 400, "400" }, { "5x", 500, "500" } };
static const CsChoice L23[] = { { "Follows thumb", 0, "0" }, { "Stays in place", 1, "1" } };
CsOption cs_options[] = {
    { "scale", "Render scale", "Display", "How sharp the game is drawn: pick your screen. 1x is the Xbox's own 640x480; higher needs a faster graphics card.", "display", "resolution_scale",
      CS_TAB_DISPLAY, 0, L0, offsetof(CsSettings, scale_x2), 6, 2, 2, 0 },
    { "fullscreen", "Fullscreen", NULL, "Fills the whole screen. F11 or Alt+Enter switch while playing.", "display", "fullscreen",
      CS_TAB_DISPLAY, 0, L1, offsetof(CsSettings, fullscreen), 2, 1, 1, CS_OPT_DESKTOP },
    { "widescreen", "Picture shape", NULL, "Wider than 4:3 shows more of the world at the sides. Xbox Live stays closed until this is 4:3.", "display", "widescreen",
      CS_TAB_DISPLAY, 0, L2, offsetof(CsSettings, widescreen), 8, 0, 1, 0 },
    { "border", "Border", NULL, "A picture where the screen would be black beside the game. Your own can join these.", "display", "border",
      CS_TAB_DISPLAY, 0, L3, offsetof(CsSettings, border), 9, 1, 1, 0 },
    { "border-own", "Add your own borders", NULL, "Your own PNG or JPG pictures. README.txt in the borders folder says how to make them.", NULL, NULL,
      CS_TAB_DISPLAY, 0, NULL, 0, 0, 0, 0, 0 },
    { "stretch", "Stretch image", NULL, "Fills the window instead of keeping the picture's shape.", "display", "stretch",
      CS_TAB_DISPLAY, 0, L4, offsetof(CsSettings, stretch), 2, 0, 0, 0 },
    { "vsync", "VSync", NULL, "No tearing, at the cost of a little input delay.", "display", "vsync",
      CS_TAB_DISPLAY, 0, L1, offsetof(CsSettings, vsync), 2, 0, 0, 0 },
    { "frame-rate", "Frame rate cap", NULL, "72 is the game's own limit, offered on 144 Hz or FreeSync/G-Sync monitors; elsewhere 60 is the smooth choice.", "display", "frame_rate",
      CS_TAB_DISPLAY, 0, L5, offsetof(CsSettings, frame_rate), 3, 60, 60, 0 },
    { "show-fps", "Show FPS", NULL, "Shows the pictures drawn each second, in the top left corner.", "display", "show_fps",
      CS_TAB_DISPLAY, 0, L1, offsetof(CsSettings, show_fps), 2, 0, 0, 0 },
    { "renderer", "Drawn with", NULL, "If one gives trouble with your graphics card, try the other.", "display", "renderer",
      CS_TAB_DISPLAY, 0, L6, offsetof(CsSettings, renderer), 2, 0, 0, CS_OPT_WINDOWS | CS_OPT_NEXT },
    { "msaa", "Anti-aliasing", "Graphics", "Smooths jagged edges; costs some graphics card time.", "display", "msaa",
      CS_TAB_DISPLAY, 1, L7, offsetof(CsSettings, msaa), 4, 1, 1, 0 },
    { "lighter-drawing", "Lighter drawing", NULL, "For slow graphics chips: leaves out the Xbox's own edge smoothing, which draws everything at double height. Faster, with rougher edges.", "display", "lighter_drawing",
      CS_TAB_DISPLAY, 1, L1, offsetof(CsSettings, light), 2, 0, 0, 0 },
    { "anisotropy", "Anisotropic filter", NULL, "Keeps distant floors and walls sharp; costs little.", "display", "anisotropy",
      CS_TAB_DISPLAY, 1, L8, offsetof(CsSettings, aniso), 5, 1, 1, 0 },
    { "hires-textures", "Hi-res textures", NULL, "The downloadable texture pack, when it is installed (Setup can install it).", "display", "hires_textures",
      CS_TAB_DISPLAY, 1, L1, offsetof(CsSettings, hires), 2, 1, 1, CS_OPT_DESKTOP },
    { "xbox-live", "Set up Insignia", "Xbox Live", "Your own Xbox's identity and your Insignia account, for playing on Xbox Live.", NULL, NULL,
      CS_TAB_DISPLAY, 1, NULL, 0, 0, 0, 0, CS_OPT_PORT },
    { "report", "Save a problem report", "Help", "Copies the game's log and settings to your Downloads folder, to attach to a report. Keys, accounts and network addresses are left out.", NULL, NULL,
      CS_TAB_DISPLAY, 1, NULL, 0, 0, 0, 0, CS_OPT_ANDROID },
    { "move-game", "Move the game files", NULL, "To the SD card, or from it back to this device. Saves and settings always stay on this device.", NULL, NULL,
      CS_TAB_DISPLAY, 1, NULL, 0, 0, 0, 0, CS_OPT_ANDROID },
    { "language", "Language", "Language", "The game's language and this menu's. The game itself changes the next time it starts.", "display", "language",
      CS_TAB_GENERAL, 0, L9, offsetof(CsSettings, language), 5, 0, 0, 0 },
    { "volume", "Volume", "Sound", "All of the game's sound. The game's own Options have the music and voice volumes.", "audio", "volume",
      CS_TAB_GENERAL, 0, L10, offsetof(CsSettings, volume), 11, 100, 100, 0 },
    { "voice", "Microphone", "Voice chat", "In system link and Xbox Live matches. Push to talk uses its key (Keys tab), or TALK on a touch screen. You hear the others either way.", "input", "voice_chat",
      CS_TAB_GENERAL, 1, L11, offsetof(CsSettings, voice), 3, 0, 0, 0 },
    { "mic-volume", "Microphone volume", NULL, "How loud the other players hear you.", "audio", "mic_volume",
      CS_TAB_GENERAL, 1, L12, offsetof(CsSettings, mic_volume), 6, 100, 100, 0 },
    { "mic-auto", "Automatic level", NULL, "Brings a quiet or a loud voice to the same level by itself.", "audio", "mic_auto",
      CS_TAB_GENERAL, 1, L1, offsetof(CsSettings, mic_auto), 2, 1, 1, 0 },
    { "mic-noise", "Noise reduction", NULL, "Keeps fans and other background noise out while you are not speaking. High needs a louder voice.", "audio", "mic_noise",
      CS_TAB_GENERAL, 1, L13, offsetof(CsSettings, mic_noise), 4, 2, 2, 0 },
    { "mouse-aim", "Mouse aim", "Mouse", "The mouse, a finger on the screen and a gyro turn the view exactly, as in the PC game. Xbox Live stays closed while it is on: it is controller only there.", "input", "mouse_aim",
      CS_TAB_INPUT, 0, L1, offsetof(CsSettings, mouse_aim), 2, 0, 0, 0 },
    { "mouse-sensitivity", "Sensitivity", NULL, "How far the view turns for each movement of the mouse.", "input", "mouse_sensitivity",
      CS_TAB_INPUT, 0, L14, offsetof(CsSettings, mouse_sens), 6, 100, 100, 0 },
    { "mouse-invert", "Invert", NULL, "Moving the mouse forward looks down.", "input", "mouse_invert",
      CS_TAB_INPUT, 0, L1, offsetof(CsSettings, mouse_invert), 2, 0, 0, 0 },
    { "crouch", "Crouch", "Playing", "Hold crouches while the button or key is down. Toggle crouches at one press and stands up at the next.", "input", "crouch_toggle",
      CS_TAB_INPUT, 0, L15, offsetof(CsSettings, crouch_toggle), 2, 0, 0, 0 },
    { "controllers", "Controllers", "Controllers", "Auto: a controller that Steam Input or DS4Windows also shows as an Xbox one counts once.", "input", "other_controllers",
      CS_TAB_INPUT, 1, L16, offsetof(CsSettings, other_pads), 2, 1, 1, CS_OPT_NEXT },
    { "button-icons", "Button icons", NULL, "Whose buttons the game shows. Auto follows what you use: the keyboard, or your controller by its make.", "input", "button_icons",
      CS_TAB_INPUT, 1, L17, offsetof(CsSettings, button_icons), 9, 0, 0, 0 },
    { "vibration", "Vibration", NULL, "Off keeps every controller still.", "input", "vibration",
      CS_TAB_INPUT, 1, L1, offsetof(CsSettings, vibration), 2, 1, 1, 0 },
    { "gyro-aim", "Gyro aim", NULL, "Tilt the controller, handheld or phone to aim. It needs a gyro: PlayStation 4 and 5, Switch and Steam Deck controllers have one. Exact with Mouse aim on.", "input", "gyro_aim",
      CS_TAB_INPUT, 1, L1, offsetof(CsSettings, gyro), 2, 0, 0, 0 },
    { "gyro-sensitivity", "Gyro sensitivity", NULL, "How far the view turns as you tilt.", "input", "gyro_sensitivity",
      CS_TAB_INPUT, 1, L14, offsetof(CsSettings, gyro_sens), 6, 100, 100, 0 },
    { "gyro-invert-x", "Gyro: invert sideways", NULL, "Turning to the left looks right.", "input", "gyro_invert_x",
      CS_TAB_INPUT, 1, L1, offsetof(CsSettings, gyro_inv_x), 2, 0, 0, 0 },
    { "gyro-invert-y", "Gyro: invert up, down", NULL, "Tilting up looks down.", "input", "gyro_invert_y",
      CS_TAB_INPUT, 1, L1, offsetof(CsSettings, gyro_inv_y), 2, 0, 0, 0 },
    { "pad-jump", "Jump", "Movement", "The button that does this while you play; the action that had it takes this one's. In the menus every button is as on the Xbox.", "pad", "jump",
      CS_TAB_BUTTONS, 0, L18, offsetof(CsSettings, pad[0]), 12, 0, 0, 0 },
    { "pad-crouch", "Crouch", NULL, "The button that does this while you play; the action that had it takes this one's. In the menus every button is as on the Xbox.", "pad", "crouch",
      CS_TAB_BUTTONS, 0, L18, offsetof(CsSettings, pad[1]), 12, 6, 6, 0 },
    { "pad-walk", "Walk / buy menu", NULL, "The button that does this while you play; the action that had it takes this one's. In the menus every button is as on the Xbox.", "pad", "walk",
      CS_TAB_BUTTONS, 0, L18, offsetof(CsSettings, pad[2]), 12, 8, 8, 0 },
    { "pad-look", "Fast look", NULL, "The button that does this while you play; the action that had it takes this one's. In the menus every button is as on the Xbox.", "pad", "fast_look",
      CS_TAB_BUTTONS, 0, L18, offsetof(CsSettings, pad[3]), 12, 9, 9, 0 },
    { "pad-scores", "Scores", "Menus", "The button that does this while you play; the action that had it takes this one's. In the menus every button is as on the Xbox.", "pad", "scores",
      CS_TAB_BUTTONS, 0, L18, offsetof(CsSettings, pad[4]), 12, 10, 10, 0 },
    { "pad-menu", "In-game menu", NULL, "The button that does this while you play; the action that had it takes this one's. In the menus every button is as on the Xbox.", "pad", "menu",
      CS_TAB_BUTTONS, 0, L18, offsetof(CsSettings, pad[5]), 12, 11, 11, 0 },
    { "pad-fire", "Fire weapon", "Combat", "The button that does this while you play; the action that had it takes this one's. In the menus every button is as on the Xbox.", "pad", "fire",
      CS_TAB_BUTTONS, 1, L18, offsetof(CsSettings, pad[6]), 12, 7, 7, 0 },
    { "pad-alternate", "Alternate fire", NULL, "The button that does this while you play; the action that had it takes this one's. In the menus every button is as on the Xbox.", "pad", "alternate",
      CS_TAB_BUTTONS, 1, L18, offsetof(CsSettings, pad[7]), 12, 1, 1, 0 },
    { "pad-reload", "Reload / use", NULL, "The button that does this while you play; the action that had it takes this one's. In the menus every button is as on the Xbox.", "pad", "reload",
      CS_TAB_BUTTONS, 1, L18, offsetof(CsSettings, pad[8]), 12, 2, 2, 0 },
    { "pad-weapons", "Cycle weapons", NULL, "The button that does this while you play; the action that had it takes this one's. In the menus every button is as on the Xbox.", "pad", "weapons",
      CS_TAB_BUTTONS, 1, L18, offsetof(CsSettings, pad[9]), 12, 3, 3, 0 },
    { "pad-grenades", "Cycle grenades", NULL, "The button that does this while you play; the action that had it takes this one's. In the menus every button is as on the Xbox.", "pad", "grenades",
      CS_TAB_BUTTONS, 1, L18, offsetof(CsSettings, pad[10]), 12, 4, 4, 0 },
    { "pad-drop", "Drop weapon", NULL, "The button that does this while you play; the action that had it takes this one's. In the menus every button is as on the Xbox.", "pad", "drop",
      CS_TAB_BUTTONS, 1, L18, offsetof(CsSettings, pad[11]), 12, 5, 5, 0 },
    { "pad-reset", "Reset the buttons", NULL, "Every button does what it did on the Xbox again.", NULL, NULL,
      CS_TAB_BUTTONS, 1, NULL, 0, 0, 0, 0, 0 },
    { "touch", "Touch controls", "On the screen", "Auto: touch the screen for them, twice with a controller. Its buttons put them away. A touch always shows the settings gear.", "touch", "controls",
      CS_TAB_TOUCH, 0, L19, offsetof(CsSettings, touch), 3, 0, 0, CS_OPT_TOUCH },
    { "touch-size", "Size", NULL, "All of the controls together. Edit the layout to change one of them.", "touch", "size",
      CS_TAB_TOUCH, 0, L20, offsetof(CsSettings, touch_size), 10, 100, 100, CS_OPT_TOUCH },
    { "touch-opacity", "Opacity", NULL, "How clearly the controls show over the game.", "touch", "opacity",
      CS_TAB_TOUCH, 0, L21, offsetof(CsSettings, touch_opacity), 5, 100, 100, CS_OPT_TOUCH },
    { "touch-edit", "Edit the layout", "Layout", "Move the controls with a finger, change the size of each, take away the ones you do not use and put them back.", NULL, NULL,
      CS_TAB_TOUCH, 0, NULL, 0, 0, 0, 0, CS_OPT_TOUCH },
    { "touch-reset", "Reset the layout", NULL, "Every control where it was at first.", NULL, NULL,
      CS_TAB_TOUCH, 0, NULL, 0, 0, 0, 0, CS_OPT_TOUCH },
    { "touch-look", "Look speed", "Playing", "How far the view turns as a finger moves over the right side of the screen.", "touch", "look",
      CS_TAB_TOUCH, 1, L22, offsetof(CsSettings, touch_look), 9, 100, 100, CS_OPT_TOUCH },
    { "touch-tap", "Double tap to fire", NULL, "Tap the right side of the screen twice and hold: the weapon fires while the finger looks around.", "touch", "double_tap",
      CS_TAB_TOUCH, 1, L1, offsetof(CsSettings, touch_tap), 2, 0, 0, CS_OPT_TOUCH },
    { "touch-crouch", "DUCK button", NULL, "Toggle: tap to crouch, tap again (or jump) to stand up.", "touch", "duck",
      CS_TAB_TOUCH, 1, L15, offsetof(CsSettings, touch_duck), 2, 1, 1, CS_OPT_TOUCH },
    { "touch-stick", "Move stick", NULL, "Whether the stick appears where your thumb lands or stays where the layout has it.", "touch", "stick",
      CS_TAB_TOUCH, 1, L23, offsetof(CsSettings, touch_stick), 2, 0, 0, CS_OPT_TOUCH },
};
const int cs_option_count = (int)(sizeof cs_options / sizeof cs_options[0]);
