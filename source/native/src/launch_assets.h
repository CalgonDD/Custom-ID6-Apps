// MLaunch image ids: 58200 up, so they
// never meet another app's 57800/57801 on the same head unit.
static const unsigned kLaunchBackground = 58200u;   // + mode (4 backgrounds)
static const unsigned kLaunchBigBase = 58210u;      // 12 glyphs: 0-9, '.', blank
static const unsigned kLaunchBigGoldBase = 58230u;
static const unsigned kLaunchSmallBase = 58250u;
static const unsigned kLaunchStatusBase = 58270u;
static const unsigned kLaunchBarBase = 58280u;
static const unsigned kLaunchBarSteps = 31u;
// Drag-Tree Staging redesign (tools/make_mlaunch_art.py, 2026-11-23): the live speed has its own bigger glyphs, a
// NEW BEST pill and a status line per mode under the speed ("READY 0-60 MPH").
static const unsigned kLaunchSpeedBase = 58312u;    // 12 glyphs, as the others
static const unsigned kLaunchPillNone = 58278u, kLaunchPillBest = 58279u;
static const unsigned kLaunchLineBase = 58330u;     // + 8 * mode + status
static const unsigned kLaunchUnitS = 58324u, kLaunchUnitNone = 58325u;   // the "s" after a history time, or none
static const unsigned kLaunchBigChars = 5u;
enum LaunchStatus { kStatusIdle, kStatusReady, kStatusRunning, kStatusDone, kStatusBest, kStatusAborted, kStatusNodata, kStatusWaiting };
enum LaunchModel { kModelBackground = 50u, kModelStatus = 51u, kModelBar = 52u, kModelPill = 53u, kModelLine = 54u, kModelUnit = 55u, kModelBig = 60u,
                   kModelSpeed = 70u, kModelLast = 75u, kModelPrevious = 80u, kModelThird = 85u };
static const unsigned kLaunchSpeedChars = 3u;
static const unsigned kLaunchTimeChars = 5u;
