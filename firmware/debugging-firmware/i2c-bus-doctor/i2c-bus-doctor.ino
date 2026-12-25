// I2C bus doctor for XIAO ESP32-C6 + PCA9685 + SSD1306.
//
// 1. Checks the raw SDA/SCL lines before I2C starts:
//    - are external pull-ups present? (line must read HIGH even with an
//      internal pull-DOWN fighting it)
//    - is a line stuck LOW (short to GND, unpowered device clamping it)?
// 2. Repeatedly scans the bus at 100 kHz and reports how reliably each
//    address answers. A healthy bus answers 100% of the time.
//
// Open Serial Monitor at 115200. Send 's' to swap SDA/SCL and retest,
// 'f' to toggle 100 kHz / 10 kHz scan speed, 'p<sda>,<scl>' to use other
// GPIOs (e.g. 'p22,2' = SDA on D4/GPIO22, SCL on D2/GPIO2).

#include <Wire.h>

int pinSDA = 1;  // D1
int pinSCL = 2;  // D2
uint32_t busHz = 100000;

const int SCANS = 50;
uint8_t hits[128];

void checkLine(const char *name, int pin) {
  pinMode(pin, INPUT);           // no internal pull
  delay(2);
  int floating = digitalRead(pin);
  pinMode(pin, INPUT_PULLDOWN);  // ~45k to GND; a real 2-10k pull-up wins
  delay(2);
  int vsPulldown = digitalRead(pin);
  pinMode(pin, INPUT_PULLUP);
  delay(2);
  int vsPullup = digitalRead(pin);
  pinMode(pin, INPUT);

  Serial.printf("  %s (GPIO%d): no-pull=%d  with-pulldown=%d  with-pullup=%d  -> ",
                name, pin, floating, vsPulldown, vsPullup);
  if (vsPullup == 0) {
    Serial.println("STUCK LOW: short to GND, or a device is unpowered/clamping the line");
  } else if (vsPulldown == 0) {
    Serial.println("NO EXTERNAL PULL-UP: add 4.7k to 3V3 (or the wire isn't connected)");
  } else {
    Serial.println("OK (pulled up)");
  }
}

const char *guess(uint8_t a) {
  if (a == 0x3C || a == 0x3D) return "SSD1306 OLED";
  if (a >= 0x40 && a <= 0x7F && a != 0x70) return a == 0x40 ? "PCA9685" : "PCA9685? (addr jumpers)";
  if (a == 0x70) return "PCA9685 all-call";
  return "";
}

void runTest() {
  Serial.printf("\n=== SDA=GPIO%d SCL=GPIO%d @ %lu Hz ===\n", pinSDA, pinSCL, busHz);
  Wire.end();
  Serial.println("Line check (before Wire.begin):");
  checkLine("SDA", pinSDA);
  checkLine("SCL", pinSCL);

  Wire.begin(pinSDA, pinSCL, busHz);
  Wire.setTimeOut(20);
  memset(hits, 0, sizeof(hits));
  int errOther = 0;

  for (int s = 0; s < SCANS; s++) {
    for (uint8_t a = 1; a < 127; a++) {
      Wire.beginTransmission(a);
      uint8_t e = Wire.endTransmission();
      if (e == 0) hits[a]++;
      else if (e != 2) errOther++;  // 2 = NACK on address (normal "nobody here")
    }
  }

  bool any = false;
  for (uint8_t a = 1; a < 127; a++) {
    if (!hits[a]) continue;
    any = true;
    Serial.printf("  0x%02X answered %2d/%d (%3d%%)  %s\n", a, hits[a], SCANS,
                  hits[a] * 100 / SCANS, guess(a));
  }
  if (!any) Serial.println("  No devices answered.");
  if (errOther) Serial.printf("  %d bus errors/timeouts (not plain NACKs) - noisy or stuck bus\n", errOther);
  Serial.println("Send 's' = swap SDA/SCL, 'f' = toggle 100k/10k, 'p<sda>,<scl>' = set GPIOs, anything else = rerun");
}

void setup() {
  Serial.begin(115200);
  delay(1500);
  runTest();
}

void loop() {
  if (!Serial.available()) return;
  String line = Serial.readStringUntil('\n');
  line.trim();
  char c = line.length() ? line.charAt(0) : 0;
  if (c == 'p') {
    int comma = line.indexOf(',');
    if (comma > 1) {
      pinSDA = line.substring(1, comma).toInt();
      pinSCL = line.substring(comma + 1).toInt();
    }
  }
  if (c == 's') { int t = pinSDA; pinSDA = pinSCL; pinSCL = t; }
  if (c == 'f') busHz = (busHz == 100000) ? 10000 : 100000;
  runTest();
}
