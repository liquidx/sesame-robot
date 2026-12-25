// Pin probe for XIAO ESP32-C6: measures the real voltage on D0/D1/D2
// (GPIO0/1/2, all ADC-capable) with no internal pull, pull-down and pull-up.
// No I2C involved. Prints once a second; open Serial Monitor at 115200.
//
// Healthy I2C line with an external pull-up: ~3300 mV in all three columns.
// Floating line (nothing attached): follows the internal pull (~0 / ~3300).
// Line loaded by something: low or mid-level readings even with pull-up.

const int pins[] = {0, 1, 2};
const char *names[] = {"D0/GPIO0", "D1/GPIO1 (SDA)", "D2/GPIO2 (SCL)"};

int readMv(int pin, int mode) {
  pinMode(pin, mode);
  delay(5);
  int digital = digitalRead(pin);
  int mv = analogReadMilliVolts(pin);  // reconfigures pin for ADC
  pinMode(pin, mode);                  // restore the pull for the next read
  return mv * 10 + digital;            // pack: mV*10 + digital bit
}

void setup() {
  Serial.begin(115200);
  delay(1500);
  analogReadResolution(12);
}

void loop() {
  Serial.println("pin               | no-pull        | pull-down      | pull-up");
  for (int i = 0; i < 3; i++) {
    int modes[] = {INPUT, INPUT_PULLDOWN, INPUT_PULLUP};
    Serial.printf("%-17s |", names[i]);
    for (int m = 0; m < 3; m++) {
      int r = readMv(pins[i], modes[m]);
      Serial.printf(" %4d mV (d=%d) |", r / 10, r % 10);
    }
    Serial.println();
    pinMode(pins[i], INPUT);
  }
  Serial.println();
  delay(1000);
}
