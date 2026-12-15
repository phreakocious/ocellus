#include <Arduino.h>
#include <Wire.h>
#include "touch.h"
#include "imu.h"     // OCELLUS_I2C_HZ -- one bus, one clock (touchBegin runs after imuBegin)

bool touchPresent = false;
uint8_t touchProbeTries = 0;          // defined for every board so the extern resolves; 0 == never probed
int touchLastX = 0, touchLastY = 0;   // defined for every board so the extern resolves; only written on the Waveshare board
volatile uint32_t gTouchSnap = 0;   // defined for every board so the extern resolves; only written on the Waveshare board
uint32_t touchLastHoldMs = 0;       // same: how long the touch that just ended was down

#if !defined(BOARD_WAVESHARE_128)
// No CST816S off the Waveshare board, and the whole implementation is compiled out rather than merely
// short-circuited at runtime: TOUCH_INT_PIN is GPIO5, which is ENC_A on the S3-Zero and a display pin
// elsewhere. Keeping the body out of the build is what makes it impossible to poke those pins by accident.
bool touchBegin() { return false; }
TouchGesture touchPoll() { return TOUCH_NONE; }

#else
// CST816S, I2C addr 0x15 on the shared SDA=6/SCL=7 bus (already begun by imuBegin()).
// Gesture register 0x01: 0x03=swipe left, 0x04=swipe right, 0x05=single tap. Finger-count reg 0x02.
// RST is driven high at boot so the controller leaves reset and answers -- pin from the schematic.
#include "driver/gpio.h"
#include "esp_sleep.h"

#define TOUCH_SDA  6
#define TOUCH_SCL  7
#define TOUCH_RST  13          // confirmed working (chip answers, gestures fire)
#define TOUCH_INT  TOUCH_INT_PIN   // active-low data-ready (pin lives in touch.h; shared with the sleep-wake path)
#define TOUCH_ADDR 0x15

// INT is a short low pulse per data report, not a level held for the touch, so an instantaneous
// digitalRead in touchPoll() misses any pulse that lands between 10ms polls -- and ALL pulses that
// land inside the frame-gap light-sleep nap, which masks GPIO interrupts (the same failure that ate
// the S3-Zero's encoder detents). The ISR latches pulses seen while awake; touchNoteInt() latches
// the asleep case from loop() after a GPIO-caused wake, where the edge ISR can't have fired.
static volatile bool g_intLatch = false;
// Edge counter, reported per-second as `tint` on the [tap] line. A healthy panel pulses INT only
// while a finger is down, so this reads 0 at rest and a handful during a touch. A board whose INT
// line has gone bad chatters instead, and because CONFIG_ARDUINO_ISR_IRAM is unset (see main.cpp's
// encoderISR note) every edge takes the slow shared-dispatch path -- which is how a dead-quiet
// screen can eat most of the CPU with nothing in any other counter moving.
volatile uint32_t g_touchIsrCount = 0;
bool g_touchIsrDetached = false;      // storm guard tripped; `tint` reports DET@<rate> from then on
uint32_t g_touchStormPeakHz = 0;      // the rate that tripped it
static void IRAM_ATTR touchIsr() { g_touchIsrCount++; g_intLatch = true; }
void touchNoteInt() { g_intLatch = true; }

static TouchStormGuard g_touchStorm;

static int rd(uint8_t reg) {
  i2cAssertOwner(); i2cArmTimeout();
  Wire.beginTransmission(TOUCH_ADDR); Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return -1;
  if (Wire.requestFrom((int)TOUCH_ADDR, 1) != 1) return -1;
  return Wire.read();
}

bool touchBegin() {
  Wire.begin(TOUCH_SDA, TOUCH_SCL);   // idempotent -- imuBegin() usually ran first
  Wire.setClock(OCELLUS_I2C_HZ);
  pinMode(TOUCH_RST, OUTPUT);
  digitalWrite(TOUCH_RST, LOW);  delay(10);
  digitalWrite(TOUCH_RST, HIGH); delay(50);   // CST816S needs a moment out of reset before it answers
  pinMode(TOUCH_INT, INPUT_PULLUP);           // INT is active-low/open-drain: pull-up holds it high when idle
  // Retry, and re-pulse RST between attempts (see TOUCH_PROBE_TRIES in touch.h). A single read here
  // used to decide touch for the entire session. RST is re-toggled rather than just re-read because
  // it is the one action known to make this chip re-announce; it runs on the failure path only.
  for (touchProbeTries = 1; ; touchProbeTries++) {
    touchPresent = (rd(0x01) >= 0);           // a successful read == the chip ACKs at 0x15
    if (touchPresent || touchProbeTries >= TOUCH_PROBE_TRIES) break;
    digitalWrite(TOUCH_RST, LOW);  delay(10);
    digitalWrite(TOUCH_RST, HIGH); delay(50);
  }
  if (touchPresent) {
    attachInterrupt(digitalPinToInterrupt(TOUCH_INT), touchIsr, FALLING);
    // Arm INT as a light-sleep wake source (the CLAUDE.md-prescribed fix for edge inputs on a
    // battery board): a touch mid-nap now ends the nap instead of vanishing. Level-triggered on a
    // pin that idles HIGH -> no spurious wakes, no sleep-current cost. Light-sleep-only source;
    // powerOff()'s ext1 deep-sleep arming is untouched.
    gpio_wakeup_enable((gpio_num_t)TOUCH_INT, GPIO_INTR_LOW_LEVEL);
    esp_sleep_enable_gpio_wakeup();
  }
  return touchPresent;
}

// Capture the best gesture seen across one finger-down and emit it on finger-up. Emitting on
// release (not on the first in-touch sample) is what makes swipes reliable: the gesture reg is
// 0/stale at touch-down and only resolves as the finger moves. A swipe wins over an early tap flag.
TouchGesture touchPoll() {
  if (!touchPresent) return TOUCH_NONE;
  // Storm guard (see touch.h). Detaching costs reliable swipes -- the level check below still
  // catches touches, it just misses pulses that fall between polls -- and buys back the ~72% of the
  // CPU the storm takes. That is the difference between a 14fps brick in someone's hands and a
  // working unit with no touch, which is what pulling the panel's power achieves by hand.
  if (!g_touchIsrDetached && touchStormStep(g_touchStorm, millis(), g_touchIsrCount)) {
    detachInterrupt(digitalPinToInterrupt(TOUCH_INT));
    gpio_wakeup_disable((gpio_num_t)TOUCH_INT);   // else a chattering INT ends every frame-gap nap
    g_touchStormPeakHz = g_touchStorm.peakHz;
    g_touchIsrDetached = true;
  }
  static bool down = false;
  static bool haveDown = false;   // has downX/downY been seeded for the CURRENT touch yet
  static uint8_t captured = 0;
  static int downX = 0, downY = 0;   // touch-down position, to tell a stationary tap from a swipe
  static uint32_t downMs = 0;        // when this touch began, for touchLastHoldMs
  static const int TAP_MOVE_SQ = 30 * 30;   // release within ~30px of the down point == a tap
  // Idle short-circuit: when no touch is in progress and INT is de-asserted (HIGH), the CST816S has no
  // new data and NAKs I2C reads -- reading anyway floods Wire with logged errors and starves the render
  // loop. Only touch the bus once INT asserts -- live level OR the ISR/wake latch, because the level
  // alone missed pulses that fell between 10ms polls (see the latch comment above). Once `down`, keep
  // polling regardless of INT so the emit-on-release logic still catches finger-up even if INT
  // de-asserts first.
  if (!down) {
    if (!g_intLatch && digitalRead(TOUCH_INT) == HIGH) return TOUCH_NONE;
    g_intLatch = false;
  }
  int fingers = rd(0x02);
  if (fingers < 0) return TOUCH_NONE;   // I2C read error: hold state, don't mistake it for finger-up (would double-fire a gesture)
  if (fingers > 0) {
    if (!down) downMs = millis();
    down = true;
    int xh = rd(0x03), xl = rd(0x04), yh = rd(0x05), yl = rd(0x06);
    // Normalize to SCREEN space here, once, so every consumer downstream (treatcat's
    // tap-to-feed, the carousel's drag, the synthesized swipe below) is automatically right at
    // both orientations. The hardware gesture register is handled separately at the return.
    // touchApplySample (touch.h) leaves touchLastX/Y untouched on a partial read -- last valid
    // sample wins at release; the retained point is already screen space, so re-normalizing it
    // would flip it back to panel space and mirror the touch at rotation 2.
    bool got = touchApplySample(xh, xl, yh, yl, gAppliedRot, touchLastX, touchLastY);
    // Publish unconditionally, not only when `got` is true: the finger IS down either way, and
    // the retained point (untouched by touchApplySample on a partial read) is the best estimate
    // available. Gating this on `got` would make a partial read look like finger-up to the
    // carousel, ending the drag and firing a spurious release() mid-scrub.
    gTouchSnap = touchSnapPack(true, touchLastX, touchLastY);
    // Seed the touch-down point only from a sample that actually arrived; otherwise downX/downY
    // would take the previous touch's stale point (or 0,0 on the very first touch ever) and
    // misclassify tap-vs-swipe on release. Gated on haveDown, not "first poll of this touch",
    // because that first poll can itself fail to read -- the seed then has to come from
    // whichever later poll in this touch succeeds first.
    if (!haveDown && got) { downX = touchLastX; downY = touchLastY; haveDown = true; }
    int g = rd(0x01);
    // 0x01 = up, 0x02 = down, matching the same table as the 0x03/0x04 left/right pair below
    // (which is hardware-verified). UNVERIFIED on this variant: it does not report the 0x05 tap
    // its datasheet also promises, so assume it reports neither vertical either -- accepting
    // them costs nothing, and the release-time synthesis below is what actually carries the
    // feature. If a future board's chip does emit these, this mapping is the thing to check first.
    if (g >= 0x01 && g <= 0x04) captured = (uint8_t)g;    // a swipe wins over an early tap flag
    else if (g == 0x05 && captured == 0) captured = 0x05; // tap only if no swipe seen yet
    return TOUCH_NONE;                                     // decide on finger-up, not mid-touch
  }
  if (!down) return TOUCH_NONE;
  down = false;
  touchLastHoldMs = millis() - downMs;   // set before any gesture returns: the handler reads it with the gesture
  gTouchSnap = 0;                    // finger up; the carousel ends its drag on this
  haveDown = false;
  uint8_t c = captured; captured = 0;
  // 0x03/0x04 come from the chip in PANEL space; the coordinates above are already screen
  // space, so only the hardware gesture needs rotating here.
  if (c == 0x03) return touchRotateGesture(TOUCH_SWIPE_LEFT, gAppliedRot);
  if (c == 0x04) return touchRotateGesture(TOUCH_SWIPE_RIGHT, gAppliedRot);
  if (c == 0x01) return touchRotateGesture(TOUCH_SWIPE_UP, gAppliedRot);
  if (c == 0x02) return touchRotateGesture(TOUCH_SWIPE_DOWN, gAppliedRot);
  // This CST816S variant reports swipes but NOT the single-tap gesture (0x05), so tap was never
  // reachable via the gesture code alone. Synthesize it: a release near where the touch started is
  // a tap. A far release with no swipe gesture captured is a *missed* swipe, not a tap -- stay
  // silent so a swipe-out of treatcat can't also feed a treat on the way.
  int dx = touchLastX - downX, dy = touchLastY - downY;
  if (c == 0x05 || dx * dx + dy * dy <= TAP_MOVE_SQ) return TOUCH_TAP;
  // Vertical synthesis. dx/dy are already screen space (normalized at read), so no rotation
  // here -- rotating a second time would undo it. This deliberately narrows the old "a far
  // release with no gesture captured is a MISSED swipe, stay silent" rule: a far release that
  // is mostly VERTICAL now fires. A mostly-horizontal one still returns NONE, so a missed
  // swipe still cannot feed the cat on its way out.
  static const int SWIPE_MIN = 40;              // px of travel before a drag counts as a swipe
  int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
  if (ady > adx && ady >= SWIPE_MIN) return dy < 0 ? TOUCH_SWIPE_UP : TOUCH_SWIPE_DOWN;
  return TOUCH_NONE;
}
#endif
