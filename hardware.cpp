// hardware.cpp
#include "hardware.h"
#include <Arduino.h>

Hardware::Hardware()
  : tca_(TCA_ADDR),
    targetTemperature_(25.0),
    feedbackControlEnabled_(false),
    Kp_(50.0),
    Ki_(0.2)
     {
  initialized_.fill(false);
  temperatures_.fill(NAN);
}

void Hardware::begin() {
  // --- Serial & I²C setup ---
  Serial.begin(115200);

  Wire.begin();
  Wire.setClock(100000);
  tca_.begin();

  // --- Heater PWM setup ---
  ledcAttach(HEATER_PIN_1, HEATER_PWM_FREQ, HEATER_PWM_RESOLUTION);
  ledcAttach(HEATER_PIN_2, HEATER_PWM_FREQ, HEATER_PWM_RESOLUTION);
  ledcWrite(HEATER_PIN_1, 0);
  ledcWrite(HEATER_PIN_2, 0);

  // --- Sensor initialization ---
  Serial.println("Scanning TMP117 sensors...");
  for (uint8_t ch = 0; ch < NUM_MUX_CHANNELS; ++ch) {
    tca_.selectChannel(ch);
    for (size_t i = 0; i < SENSORS_PER_CHANNEL; ++i) {
      size_t idx = ch * SENSORS_PER_CHANNEL + i;
      uint8_t addr = TMP117_ADDRS[i];
      Serial.printf("  [Mux %u] Addr 0x%X: ", ch, addr);
      if (sensors_[idx].begin(addr)) {
        initialized_[idx] = true;
        Serial.println("OK");
      } else {
        initialized_[idx] = false;
        Serial.println("NOT FOUND");
      }
    }
  }
}

void Hardware::readAllTemperatures() {
  uint8_t originalDutyCycle = lastDutyCycle_; // Store current duty cycle
  setHeater(0); // Turn off heater during I2C read
  delay(2); // Small delay to allow heater to fully turn off and noise to dissipate

  for (uint8_t ch = 0; ch < NUM_MUX_CHANNELS; ++ch) {
    tca_.selectChannel(ch);
    for (size_t i = 0; i < SENSORS_PER_CHANNEL; ++i) {
      size_t idx = ch * SENSORS_PER_CHANNEL + i;
      if (initialized_[idx]) {
        sensors_event_t evt;
        if (sensors_[idx].getEvent(&evt)) {
          temperatures_[idx] = evt.temperature;
        } else {
          temperatures_[idx] = NAN;
        }
      } else {
        temperatures_[idx] = NAN;
      }
    }
  }

  setHeater(originalDutyCycle); // Restore original duty cycle
}

float Hardware::getTemperature(size_t index) const {
  if (index < TOTAL_SENSORS) {
    return temperatures_[index];
  }
  return NAN;
}

float Hardware::getHoneyAmount() const {
  // Placeholder logic
  return 75.0f;
}

void Hardware::setHeater(uint8_t dutyCycle) {
  ledcWrite(HEATER_PIN_1, dutyCycle);
  ledcWrite(HEATER_PIN_2, dutyCycle);
  delay(1); // Small delay to allow bus to settle if noise is transient
}

void Hardware::setTargetTemperature(float temp) {
  targetTemperature_ = temp;
}

void Hardware::enableFeedbackControl(bool enable) {
  feedbackControlEnabled_ = enable;
  if (!enable) {
    setHeater(0); // Turn off heater when control is disabled
  }
}

void Hardware::updateTemperatureControl() {
  if (feedbackControlEnabled_) {
    float currentTemperature = getTemperature(0); // Assuming sensor 0 is the control sensor
    if (!isnan(currentTemperature)) {
      float error = targetTemperature_ - currentTemperature;
      integral_ += error; // Accumulate error
      // Limit integral to prevent wind-up (tune these limits)
      integral_ = constrain(integral_, -800.0, 800.0);

      int dutyCycle = constrain(Kp_ * error + Ki_ * integral_, 0, 255);
      setHeater(dutyCycle);
      Serial.printf("Temp: %.2fC, Target: %.2fC, Error: %.2fC, Integral: %.2f, Duty Cycle: %d\n", currentTemperature, targetTemperature_, error, integral_, dutyCycle);
    } else {
      Serial.println("Warning: Control sensor reading is NaN. Turning off heater.");
      setHeater(0); // Turn off heater if sensor is not reading
    }
  }
}