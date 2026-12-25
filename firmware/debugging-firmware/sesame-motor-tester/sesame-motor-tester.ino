#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_PWMServoDriver.h>

// ======================================================================
// --- CONFIGURATION ---
// ======================================================================

// I2C pins for ESP32-C6 + PCA9685 servo board
#define I2C_SDA 1
#define I2C_SCL 2

// PCA9685 servo driver (default address 0x40, no address jumpers bridged)
#define PCA9685_I2C_ADDR 0x40
#define SERVO_PWM_FREQ 50

Adafruit_PWMServoDriver pwm(PCA9685_I2C_ADDR, Wire);

// Motor index -> PCA9685 output channel
// Index: 0  1  2  3  4  5  6  7
const uint8_t servoChannels[8] = {0, 1, 2, 3, 4, 5, 6, 7};
bool servoActive[8] = {false};

// Old direct-GPIO pin mappings (ESP32Servo builds, not used with PCA9685):
// Lolin S2 Mini pins:
// const int servoPins[8] = {1, 2, 4, 6, 8, 10, 13, 14};
// Distro Board V3.2 (Current) pins — also old V3.1/V3.0 (non-functional/experimental):
// const int servoPins[8] = {4, 5, 6, 7, 10, 11, 12, 13};
// Distro Board V2 (Deprecated - Old Revision) pins:
// const int servoPins[8] = {4, 5, 6, 7, 15, 16, 17, 18};
// Distro Board V1 (Deprecated - Old Revision) pins:
// const int servoPins[8] = {15, 2, 23, 19, 4, 16, 17, 18};



// Pulse width settings
const int MIN_PULSE = 732;
const int MAX_PULSE = 2929;

// ======================================================================
// --- SETUP ---
// ======================================================================

void setup() {
  Serial.begin(115200);
  while (!Serial);

  Serial.println("-----------------------------------");
  Serial.println("   Sesame Motor Tester Interface   ");
  Serial.println("-----------------------------------");
  Serial.println("Commands:");
  Serial.println("1. id,angle   -> e.g. '0,90'");
  Serial.println("2. all,angle  -> e.g. 'all,90'");
  Serial.println("3. stop       -> Detaches/Powers down motors");
  Serial.println("-----------------------------------");
  Serial.println("Status: Motors are currently OFF (Limp).");

  // I2C + PCA9685 init
  Wire.begin(I2C_SDA, I2C_SCL);

  // The PCA9685 may be powered from the external supply, which can come up
  // after the XIAO. Keep polling until it answers; the tester is useless
  // without it.
  uint32_t start = millis();
  uint32_t lastMsg = 0;
  while (!pcaPresent()) {
    if (millis() - lastMsg >= 2000) {
      Serial.println("Waiting for PCA9685 on I2C bus (is external power on? SDA/SCL wiring?)...");
      lastMsg = millis();
    }
    delay(100);
  }
  Serial.printf("PCA9685 found after %lu ms.\n", millis() - start);
  initPCA();
}

bool pcaPresent() {
  Wire.beginTransmission(PCA9685_I2C_ADDR);
  return Wire.endTransmission() == 0;
}

void initPCA() {
  pwm.begin();
  pwm.setOscillatorFrequency(27000000);
  pwm.setPWMFreq(SERVO_PWM_FREQ);

  // Make sure every output is off. Motors stay limp until a command is sent.
  for (int i = 0; i < 8; i++) {
    pwm.setPWM(servoChannels[i], 0, 4096);  // 4096 = fully off
    servoActive[i] = false;
  }
}

// Read the PCA9685 MODE1 register. After a power-on reset the chip comes up
// with the SLEEP bit (0x10) set and the oscillator off, so all outputs stop.
// Returns -1 if the chip doesn't answer.
int readMode1() {
  Wire.beginTransmission(PCA9685_I2C_ADDR);
  Wire.write((uint8_t)0x00);
  if (Wire.endTransmission() != 0) return -1;
  if (Wire.requestFrom((uint8_t)PCA9685_I2C_ADDR, (uint8_t)1) != 1) return -1;
  return Wire.read();
}

// Called before and after each command. Detects a PCA9685 that disappeared or
// reset (e.g. its supply browned out when the servos pulled current) and
// re-initialises it so testing can continue.
void checkPCA(const char *when) {
  int mode1 = readMode1();
  if (mode1 < 0) {
    Serial.printf("!! PCA9685 not responding %s - its supply probably dropped out.\n", when);
    return;
  }
  if (mode1 & 0x10) {
    Serial.printf("!! PCA9685 was reset %s (MODE1=0x%02X) - power brownout. Re-initialising; motors are limp.\n",
                  when, mode1);
    initPCA();
  }
}

// ======================================================================
// --- MAIN LOOP ---
// ======================================================================

void loop() {
  if (Serial.available() > 0) {
    String input = Serial.readStringUntil('\n');
    input.trim(); // Remove whitespace/newlines

    if (input.length() == 0) return;

    checkPCA("before command");

    // --- Check for STOP command ---
    if (input.equalsIgnoreCase("stop")) {
      stopMotors();
      return;
    }

    // --- Parse "key,value" format ---
    int commaIndex = input.indexOf(',');
    
    if (commaIndex != -1) {
      String cmd = input.substring(0, commaIndex);
      String valStr = input.substring(commaIndex + 1);
      int angle = valStr.toInt();

      // Check Angle Limits
      if (angle < 0) angle = 0;
      if (angle > 180) angle = 180;

      // Check if command is "all" or a motor ID
      if (cmd.equalsIgnoreCase("all")) {
        moveAll(angle);
        // Give the servos time to draw their startup surge, then see whether
        // the PCA9685 survived it.
        delay(500);
        checkPCA("after moving all motors");
      } else {
        // Assume it's a number
        int motorId = cmd.toInt();
        // Basic check to ensure "0" wasn't actually text garbage
        if (motorId == 0 && cmd.charAt(0) != '0') {
           Serial.println("Error: Invalid Motor ID");
        } else {
           moveMotor(motorId, angle);
        }
      }
      
    } else {
      Serial.println("Error: Invalid format. Use 'id,angle', 'all,angle', or 'stop'.");
    }
  }
}

// ======================================================================
// --- HELPER FUNCTIONS ---
// ======================================================================

void moveMotor(int id, int angle) {
  if (id < 0 || id > 7) {
    Serial.println("Error: Motor ID must be 0-7");
    return;
  }

  uint16_t us = map(angle, 0, 180, MIN_PULSE, MAX_PULSE);
  pwm.writeMicroseconds(servoChannels[id], us);
  servoActive[id] = true;
  
  Serial.print("OK: Motor ");
  Serial.print(id);
  Serial.print(" -> ");
  Serial.println(angle);
}

void moveAll(int angle) {
  Serial.print("Moving ALL to ");
  Serial.println(angle);
  for (int i = 0; i < 8; i++) {
    moveMotor(i, angle);
  }
}

void stopMotors() {
  Serial.println("Stopping (Detaching) all motors...");
  for (int i = 0; i < 8; i++) {
    if (servoActive[i]) {
      pwm.setPWM(servoChannels[i], 0, 4096);  // stop pulses -> servo goes limp
      servoActive[i] = false;
    }
  }
  Serial.println("Motors are now OFF.");
}