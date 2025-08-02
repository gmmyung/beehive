// hardware.h
#ifndef HARDWARE_H
#define HARDWARE_H

#include <Wire.h>
#include <Adafruit_TMP117.h>
#include <TCA9548.h>
#include <array>
#include <cmath>  // for NAN

class Hardware {
public:
  static constexpr uint8_t TCA_ADDR = 0x70;
  static constexpr std::array<uint8_t, 2> TMP117_ADDRS = { 0x48, 0x49 };
  static constexpr uint8_t NUM_MUX_CHANNELS = 8;
  static constexpr size_t SENSORS_PER_CHANNEL = TMP117_ADDRS.size();
  static constexpr size_t TOTAL_SENSORS = NUM_MUX_CHANNELS * SENSORS_PER_CHANNEL;

  Hardware();
  /// Initialize Serial, I²C bus, TCA9548 and all TMP117 sensors
  void begin();
  /// Read all active sensors into an internal buffer
  void readAllTemperatures();
  /// Get the last reading for sensor [0 .. TOTAL_SENSORS)
  float getTemperature(size_t index) const;
  /// Legacy API stubs
  float getHoneyAmount() const;
  void setHeater(uint8_t dutyCycle);
  void setTargetTemperature(float temp);
  void enableFeedbackControl(bool enable);
  void updateTemperatureControl();
  bool isFeedbackControlEnabled() const { return feedbackControlEnabled_; }
  float getTargetTemperature() const { return targetTemperature_; }

private:
  static constexpr uint8_t HEATER_PIN_1 = 1;
  static constexpr uint8_t HEATER_PIN_2 = 2;
  static constexpr uint16_t HEATER_PWM_FREQ = 5000; // 5 kHz
  static constexpr uint8_t HEATER_PWM_RESOLUTION = 8; // 8-bit resolution (0-255)

  TCA9548 tca_;
  std::array<Adafruit_TMP117, TOTAL_SENSORS> sensors_;
  std::array<bool, TOTAL_SENSORS> initialized_;
  std::array<float, TOTAL_SENSORS> temperatures_;

  float targetTemperature_;
  bool feedbackControlEnabled_;
  float Kp_;
  float Ki_;
  float integral_;
  uint8_t lastDutyCycle_;
};

#endif  // HARDWARE_H
