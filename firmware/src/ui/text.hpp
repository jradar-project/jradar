// SPDX-License-Identifier: GPL-3.0-or-later
// Additional permission under GPL section 7: see LICENSE_EXCEPTION.md
// All texts of the user interface in one place.
#pragma once

#include <lvgl.h>

namespace text {

constexpr const char* kTheme = "Theme";
constexpr const char* kColors = "Colors";
constexpr const char* kColorAircraft = "Aircraft";
constexpr const char* kColorRings = "Range rings";
constexpr const char* kWifi = "WiFi";
constexpr const char* kPassword = "Password";
constexpr const char* kTooShort = "At least %d characters";
constexpr const char* kForget = "Forget network";

constexpr const char* kNoWifi = "No WiFi";
constexpr const char* kLoading = "Loading...";
constexpr const char* kSource = "adsb.fi";
constexpr const char* kSourceMap = "adsb.fi, (c) OpenStreetMap";  // the fonts have no other sign for it
constexpr const char* kServiceError = "adsb.fi: error %d";
constexpr const char* kAircraftCount = "%d%s aircraft";
constexpr const char* kFollowing = "Following %s";
constexpr const char* kLost = "%s: no signal";
constexpr const char* kChooseAircraft = "Which one?";
constexpr const char* kRings = "Range rings: %s";
constexpr const char* kOn = "on";
constexpr const char* kRange = "Range";
constexpr const char* kTabMap = "Map";
constexpr const char* kTabTraffic = "Traffic";
constexpr const char* kTabVisual = "Visual";
constexpr const char* kTabSystem = "System";
constexpr const char* kPlanes = "Aircraft symbols: planes";
constexpr const char* kArrows = "Aircraft symbols: arrows";
constexpr const char* kPlusRange = "Plus button: larger range";
constexpr const char* kPlusZoom = "Plus button: zoom in";
constexpr const char* kSdCard = "SD card";
constexpr const char* kSdNone = "No SD card found. The radar works without it, but map, search, routes and updates need one.";
constexpr const char* kSdFormat = "This card cannot be read. Format it as FAT32 (not exFAT) and copy the files to it.";
constexpr const char* kSdLost = "The card does not answer any more. Insert it again, then read it again.";
constexpr const char* kSdReady = "%u.%u GB, files:";
constexpr const char* kSdMissing = "missing";
constexpr const char* kSdAgain = "Read again";
constexpr const char* kSdFiles[] = {"Airports", "Cities", "Coasts and borders", "Airport layouts",
                                    "Routes"};
constexpr const char* kLayers = "Layers";
constexpr const char* kLayerNames[] = {"Runways", "Taxiways", "Terminals", "Buildings", "Gates",
                                       "Shores", "Rivers", "Borders", "Cities"};
constexpr const char* kAuto = "auto";
constexpr const char* kOnlyMarked = "Only marked traffic: %s";
constexpr const char* kRestart = "Restart";
constexpr const char* kReallyRestart = "Really restart?";
constexpr const char* kReset = "Factory settings";
constexpr const char* kResetText =
    "This erases WiFi, password, favorites and all settings, for example before you give the device away. "
    "The program and the files on the SD card stay.";
constexpr const char* kResetButton = "Erase everything";
constexpr const char* kReallyReset = "Really erase?";
constexpr const char* kAbout = "About and licenses";
struct Credit {
  const char* what;
  const char* who;
};
// Only what is really in use. Data on the SD card is added together with it.
constexpr Credit kCredits[] = {
    {"THIS PROGRAM", "Free software, GNU GPL 3.0 or later, without any warranty.\nSource: github.com/jradar-project/jradar"},
    {"FLIGHT DATA", "adsb.fi, https://adsb.fi\nFor personal, non-commercial use"},
    {"AIRPORTS", "Runways: OurAirports (public domain)\nTaxiways, terminals, buildings: (c) OpenStreetMap "
                 "contributors (ODbL), openstreetmap.org/copyright"},
    {"MAP", "Shores, rivers, borders: Natural Earth (public domain)\nCities: GeoNames (CC BY 4.0), geonames.org"},
    {"AIRLINE CODES, ROUTES", "Virtual Radar Server, standing-data (CC0)"},
    {"SOFTWARE",
     "LVGL (MIT), LovyanGFX (MIT, BSD), ArduinoJson (MIT), Arduino core for ESP32 "
     "(LGPL 2.1), ESP-IDF (Apache 2.0)"},
    {"FONT", "Montserrat, Noto Sans Mono (SIL Open Font License), symbols: Font Awesome Free"},
};
// The pages of the first start, see ui/first_setup.
constexpr const char* kSlogan = "The open flight radar for your desk.";
constexpr const char* kSetupTouch = "Touch to continue";
constexpr const char* kSetupTitleWelcome = "Welcome to jRadar";
constexpr const char* kSetupWelcome = "See the aircraft around you, live. The data come over the internet, so WiFi is needed first.";
constexpr const char* kSetupWifi = "Connect to WiFi";
constexpr const char* kSetupOtherWifi = "Other WiFi";
constexpr const char* kSetupNotNow = "Not now";
constexpr const char* kSetupGoOn = "Go on";
constexpr const char* kSetupNoCard = "No SD card found. Map, search, routes and updates need one, the radar itself does not.";
constexpr const char* kSetupCardThere = "Card is inserted";
constexpr const char* kSetupNoCardNow = "Go on without a card";
constexpr const char* kSetupFiles = "Files for map, search and routes are missing. Load them now? It takes some minutes.";
constexpr const char* kSetupFilesLater = "Files for map, search and routes are missing. With WiFi you can load them later: gear, System, Updates.";
constexpr const char* kSetupFilesLoading = "The files for map, search and routes are being loaded.";
constexpr const char* kSetupLoaded = "%u of %u MB%s%s";
constexpr const char* kSetupFilesFailed = "That did not work. You can also do it later: gear, System, Updates.";
constexpr const char* kSetupMeanwhile = "Go on meanwhile";
constexpr const char* kSetupTitlePlace = "Where are you?";
constexpr const char* kSetupPlace = "The radar shows the aircraft around the place that you choose.";
constexpr const char* kSetupNamesSoon = "Names of places work as soon as the files are loaded.";
constexpr const char* kSetupNoNames = "Names of places work only with the files on the SD card.";
constexpr const char* kSetupChoosePlace = "City or airport";
constexpr const char* kSetupTypeCoordinates = "Type coordinates";
constexpr const char* kSetupFrankfurt = "Frankfurt airport for now";
constexpr const char* kSetupHelp = "Settings: the gear. Help: the question mark beside them.";
constexpr const char* kLegend = "Legend";
constexpr const char* kHelp = "Help";
constexpr const char* kUpdates = "Updates";
constexpr const char* kUpdateDaily = "Look once a day: %s";
constexpr const char* kUpdateTest = "Test versions: %s";
constexpr const char* kUpdateCheck = "Check now";
constexpr const char* kUpdateChecking = "Looking for a new version...";
constexpr const char* kUpdateNewest = "This is the newest version, checked just now.";
constexpr const char* kUpdateNewestMin = "This is the newest version, checked %d min ago.";
constexpr const char* kUpdateNewestHours = "This is the newest version, checked %d h ago.";
constexpr const char* kUpdateWentBack = "The last new version did not start properly. This is the one from before, it works as usual.";
constexpr const char* kUpdateCardEmpty = "Files for map, search and routes are missing on the SD card.";
constexpr const char* kUpdateFillCard = "Load them";
constexpr const char* kUpdateFillSize = "%s for map, search and routes will be loaded to the SD card.";
constexpr const char* kUpdateFilling = "Loading to the SD card";
constexpr const char* kUpdateNew = "Version %s is there (%s)";
constexpr const char* kUpdateNewIn = "New in %s";
constexpr const char* kUpdateNeedsCard = "An SD card is needed to install it.";
constexpr const char* kUpdateLoad = "Load";
constexpr const char* kUpdateLater = "Later";
constexpr const char* kUpdateSkip = "Skip";
constexpr const char* kUpdateLoading = "Loading version %s";
constexpr const char* kUpdateMeanwhile = "The radar goes on meanwhile, only a little slower.";
constexpr const char* kUpdateRadar = "To the radar";
constexpr const char* kUpdateReady = "Version %s is loaded";
constexpr const char* kUpdateReadyText =
    "Installing takes half a minute, then the device restarts. Settings and favorites stay. If the new "
    "version does not work, the present one comes back by itself.";
constexpr const char* kUpdateInstall = "Install";
constexpr const char* kUpdateInstalling = "Installing version %s";
constexpr const char* kUpdateRestarts = "The device restarts by itself. If the power fails now, the present version starts again.";
constexpr const char* kUpdateFailed = "That did not work";
constexpr const char* kUpdateRetry = ", trying again";
constexpr const char* kUpdateKept = "What was loaded so far is kept.";
constexpr const char* kUpdateAgain = "Try again";
constexpr const char* kCancel = "Cancel";
constexpr const char* kWeakPower = "Weak power supply";
constexpr const char* kWeakPowerText =
    "The device restarted because it did not get enough power. Please try another cable, "
    "another power supply or a charged power bank.";
constexpr const char* kUnderstood = "OK";
struct HelpEntry {
  const char* icon;  // "": none, "star" and "scale" are drawn
  const char* title;
  const char* body;
};
// Two short sentences at most. The web page has the same texts (compared in test_web.js).
constexpr HelpEntry kHelpEntries[] = {
    {"", "Just try it", "Tap anything that looks like a button or has its color. Deleting and restarting always ask first."},
    {LV_SYMBOL_GPS, "Aircraft", "Tap one for details and route. The arrow follows it, the star saves it as favorite."},
    {LV_SYMBOL_HOME, "Map", "Drag it with your finger. The house brings you back."},
    {LV_SYMBOL_PLUS, "Range", "Plus and minus, or tap the value between them for a list."},
    {"scale", "Altitude", "Drag the handles or the bar between them. Tap the scale to type a value."},
    {"star", "Star", "Saved views and flights, and the search for places and aircraft."},
    {LV_SYMBOL_KEYBOARD, "Keyboard symbol", "Type any value that is not in the list."},
};
constexpr const char* kLegendLabel = "LABEL";
constexpr const char* kLegendLabelText =
    "380+/450K   38,000 ft climbing, 450 kt\n065-/220K   6,500 ft descending, 220 kt\n15K   on the ground, 15 kt";
constexpr const char* kLegendFlying = "FLYING";
constexpr const char* kLegendHeavy = "Wide-body jet";
constexpr const char* kLegendLarge = "Airliner, or size unknown";
constexpr const char* kLegendSmall = "Business jet, small airliner";
constexpr const char* kLegendLight = "Light aircraft";
constexpr const char* kLegendHelicopter = "Helicopter";
constexpr const char* kLegendGlider = "Glider";
constexpr const char* kLegendBalloon = "Balloon, or direction unknown";
constexpr const char* kLegendDrone = "Drone";
constexpr const char* kLegendOnGround = "ON THE GROUND";
constexpr const char* kLegendGround = "Aircraft, gray";
constexpr const char* kLegendDots =
    "Above 10 NM range ground traffic is only small dots.";
constexpr const char* kLegendColors = "COLORS";
constexpr const char* kLegendSelected = "Selected or followed";
constexpr const char* kLegendFavorite = "Marked favorite";
constexpr const char* kLegendEmergency = "Emergency squawk";
constexpr const char* kLegendRunway = "Runway";
constexpr const char* kLegendTaxiway = "Taxiway with its name";
constexpr const char* kLegendTerminal = "Terminal";
constexpr const char* kLegendBuilding = "Hangar or other building";
constexpr const char* kLegendGate = "Gates";
constexpr const char* kLegendShore = "Shore, blue: side of the water";
constexpr const char* kLegendRiver = "River";
constexpr const char* kLegendBorder = "Border";
constexpr const char* kLegendCity = "Largest cities in view";
constexpr const char* kLegendChosen = "Place chosen by name";
constexpr const char* kLegendMap = "MAP";
constexpr const char* kLegendRings = "Range rings, number: outer ring";
constexpr const char* kVehicle = "Vehicle";
constexpr const char* kRescueVehicle = "Rescue vehicle";
constexpr const char* kTower = "Fixed station";
constexpr const char* kGround = "on ground";
constexpr const char* kProbably = "probably";  // route

constexpr const char* kCenter = "Center";
constexpr const char* kLevelHint = "Enter FL (ft x 100)";
constexpr const char* kDistanceHint = "10 to 10800 NM";
constexpr const char* kRangeHint = "Range, 0.5 to 250 NM";
struct HelpRow {
  const char* example;
  const char* meaning;
};
constexpr const char* kCoordHelpTitle = "Coordinates";
constexpr const char* kCoordHelpIntro = "Latitude first, then / and longitude:";
constexpr HelpRow kCoordHelp[] = {{"50.0333/8.5706", "decimal degrees"},
                                  {"-33.95/151.18", "minus: south, west"},
                                  {"N5002.0/E00834.2", "degrees, minutes"},
                                  {"N50/W30", "whole degrees"},
                                  {nullptr, nullptr}};
constexpr const char* kCoordHelpNote =
    "The top line shows the other notation. Check it before you confirm.";
constexpr const char* kCoordExample = "Like N5002.0/E00834.2";
constexpr const char* kCoordLongitude = "Longitude is missing";
constexpr const char* kCoordLatDigits = "After N/S: 50 or 5030.0";
constexpr const char* kCoordLonDigits = "After E/W: 8 or 00834.2";
constexpr const char* kCoordMinutes = "Minutes must be below 60";
constexpr const char* kCoordRange = "Out of range";
constexpr const char* kAltitude = "Altitude";
constexpr const char* kAltitudeAll = "all";
constexpr const char* kOnlyGround = "GND only";
constexpr const char* kOnlyGroundHint = "Shows only ground traffic";
constexpr const char* kWithGroundHint = "Shows ground and flying traffic";
constexpr const char* kOnlyFlyingHint = "Shows only flying traffic";
constexpr const char* kLowest = "Lower limit";
constexpr const char* kHighest = "Upper limit";
constexpr const char* kAll = "ALL";
constexpr const char* kOnly = "only";  // GND only
constexpr const char* kLower = "Lower";
constexpr const char* kUpper = "Upper";

constexpr const char* kWeb = "Web access";
constexpr const char* kWebIntro =
    "Settings in the browser of your phone or computer. "
    "Set a password first, best one that you use nowhere else.";
constexpr const char* kWebSetPassword = "Set password";
constexpr const char* kWebNewPassword = "New password";
constexpr const char* kWebOff = "Switched off";
constexpr const char* kSwitchOn = "Switch on";
constexpr const char* kSwitchOff = "Switch off";

constexpr const char* kFavorites = "Favorites";
constexpr const char* kViews = "Views";
constexpr const char* kTraffic = "Traffic";
constexpr const char* kNoViews =
    "No views yet. The plus button saves what the radar shows now.";
constexpr const char* kNoTraffic =
    "No aircraft yet. Search for one, or use the star in the details on the radar.";
constexpr const char* kOnlyTraffic = "Only these on radar: %s";
constexpr const char* kFindAndFollow = "Find and follow";
constexpr const char* kMarked = "Marked on radar: %s";
constexpr const char* kFiltered = "Filter: %d of %d";
constexpr const char* kName = "Name";
constexpr const char* kSaveTraffic = "Save as favorite";
constexpr const char* kThisFlight = "Flight %s";
constexpr const char* kThisAircraft = "Aircraft %s";
constexpr const char* kShow = "Show";
constexpr const char* kReplace = "Replace by current view";
constexpr const char* kRename = "Rename";
constexpr const char* kDelete = "Delete";
constexpr const char* kReallyDelete = "Really delete?";

constexpr const char* kEmergencies = "Emergencies";
constexpr const char* kEmergencyHint =
    "A red button on the radar reports aircraft with squawk 7500, 7600 or 7700. It turns yellow when you have seen them.";
constexpr const char* kEmergencyDistance = "Emergency alerts";
constexpr const char* kEmergencyAlerts = "Alerts";  // entry of the settings, with the distance
constexpr const char* kEmergencyList = "Active emergencies: %d";
constexpr const char* kNoEmergencies = "No aircraft within the chosen distance reports an emergency.";
constexpr const char* kEmergenciesOff = "The alerts are switched off. Choose a distance: Settings, Traffic, Alerts.";
constexpr const char* kOff = "off";
constexpr const char* kWorldwide = "worldwide";
constexpr const char* kWithin = "within %d NM";
constexpr const char* kSquawk = "Squawk %d";
constexpr const char* kEmergency = "Emergency";
constexpr const char* kRadioFailure = "Radio failure";
constexpr const char* kHijack = "Unlawful interference";
constexpr const char* kFromCenter = "%d NM / %03d° from the center";
constexpr const char* kNoLongerActive = "No longer active, last known data";
constexpr const char* kMap = "Map";

constexpr const char* kSearchPlace = "Search place";
constexpr const char* kPlaceHint = "Airport or city";
constexpr const char* kNoPlace = "Nothing found";
constexpr const char* kSearchFlight = "Search flight or aircraft";
constexpr const char* kSearchHint = "Flight or aircraft";
constexpr const char* kSearchExample = "Like LH123 or D-AIUJ";
constexpr const char* kSearching = "Searching worldwide...";
constexpr const char* kNotInTheAir = "Not found. Only aircraft with a signal right now can be found.";
constexpr const char* kNoAnswer = "No answer from adsb.fi. Please try again.";
constexpr const char* kChoose = "Found:";

constexpr const char* kScanning = "Searching...";
constexpr const char* kNoNetworks = "No networks found";
constexpr const char* kNoNetwork = "Not connected";
constexpr const char* kConnecting = "Connecting to %s";
constexpr const char* kConnected = "Connected to %s";
constexpr const char* kNotFound = "%s not found";
constexpr const char* kWrongPassword = "Wrong password for %s?";
constexpr const char* kFailed = "Could not connect to %s";

}  // namespace text
