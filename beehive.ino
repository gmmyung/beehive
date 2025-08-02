#include <WiFi.h>
#include <esp_wifi.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <ArduinoJson.h>
#include <NTPClient.h>  // Include for NTPClient
#include <WiFiUdp.h>    // Include for WiFiUDP
#include "hardware.h"

// --- Hardware instance ---
Hardware hw;

// --- WiFi, NTP, and Web Server ---
AsyncWebServer server(80);
WiFiUDP ntpUDP;
NTPClient timeClient(ntpUDP, "pool.ntp.org", 3600, 60000);  // NTP server, GMT offset, update interval

// --- Application State ---
StaticJsonDocument<1024> todoList;
bool heatTreatmentOn = false;
unsigned long heatTreatmentStart = 0;
const int heatTreatmentHour = 2;
const int heatTreatmentMinute = 0;
const unsigned long heatTreatmentDuration = 60UL * 60UL * 1000UL;  // 1 hour
unsigned long lastSensorRead = 0;
const unsigned long sensorReadInterval = 5UL * 1000UL;  // 5 s

// --- Function Prototypes ---
void handleStatus(AsyncWebServerRequest *req);
void handleAllSensors(AsyncWebServerRequest *req);
void handleSingleSensor(AsyncWebServerRequest *req);
void handleHeatTreatment(AsyncWebServerRequest *req);
void handleTodoList(AsyncWebServerRequest *req);
void handleTodoAdd(AsyncWebServerRequest *req);
void handleTodoUpdate(AsyncWebServerRequest *req);
void handleTodoDelete(AsyncWebServerRequest *req);
void handleTemperatureControl(AsyncWebServerRequest *req);  // Added prototype
void handleNotFound(AsyncWebServerRequest *req);            // Added prototype
void checkScheduledTasks();

void setup() {
  // --- init hardware ---
  hw.begin();

  // --- Wi-Fi Manager ---
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  esp_wifi_set_ps(WIFI_PS_NONE);
  WiFi.begin("mr AP", "mr3831777");  // Replace with your WiFi credentials
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println();
  Serial.printf("WiFi connected, IP=%s\n", WiFi.localIP().toString().c_str());

  // --- NTP Client ---
  timeClient.begin();
  timeClient.update();
  Serial.printf("Current time: %s\n", timeClient.getFormattedTime().c_str());

  delay(500);  // Give network stack a moment to settle
  Serial.println("Starting HTTP server...");
  // --- HTTP endpoints ---
  server.on("/status", HTTP_GET, handleStatus);
  server.on("/sensors", HTTP_GET, handleAllSensors);
  server.on("^/sensors/([0-9]+)$", HTTP_GET, handleSingleSensor);
  server.on("/heat-treatment", HTTP_POST, handleHeatTreatment);            // Added
  server.on("/todo", HTTP_GET, handleTodoList);                            // Added
  server.on("/todo/add", HTTP_POST, handleTodoAdd);                        // Added
  server.on("/todo/update", HTTP_POST, handleTodoUpdate);                  // Added
  server.on("/todo/delete", HTTP_POST, handleTodoDelete);                  // Added
  server.on("/temperature-control", HTTP_POST, handleTemperatureControl);  // Added
  server.onNotFound(handleNotFound);
  server.begin();
  Serial.println("HTTP server started");
}

void loop() {
  timeClient.update();
  checkScheduledTasks();

  if (millis() - lastSensorRead > sensorReadInterval) {
    hw.readAllTemperatures();
    lastSensorRead = millis();
    hw.updateTemperatureControl();  // Call the hardware's temperature control logic
  }

  // If heat treatment was manually started or scheduled, and feedback control is not active,
  // then the heat treatment duration logic still applies.
  if (heatTreatmentOn && !hw.isFeedbackControlEnabled() && (millis() - heatTreatmentStart > heatTreatmentDuration)) {
    hw.setHeater(0);  // Turn off heater
    heatTreatmentOn = false;
    Serial.println("Heat treatment automatically stopped");
  }
}

// ————— Route Handlers —————

void handleStatus(AsyncWebServerRequest *req) {
  Serial.println("handleStatus called!");
  StaticJsonDocument<256> doc;
  doc["temperature"] = hw.getTemperature(0);
  doc["honey_amount"] = hw.getHoneyAmount();
  doc["heat_treatment_on"] = heatTreatmentOn;  // This now indicates any heater activity
  doc["feedback_control_enabled"] = hw.isFeedbackControlEnabled();
  doc["target_temperature"] = hw.getTargetTemperature();
  String s;
  serializeJson(doc, s);
  req->send(200, "application/json", s);
}

void handleAllSensors(AsyncWebServerRequest *req) {
  StaticJsonDocument<1024> doc;
  JsonArray arr = doc.to<JsonArray>();
  for (size_t i = 0; i < Hardware::TOTAL_SENSORS; ++i) {
    arr.add(hw.getTemperature(i));
  }
  String s;
  serializeJson(doc, s);
  req->send(200, "application/json", s);
}

void handleSingleSensor(AsyncWebServerRequest *req) {
  int id = req->pathArg(0).toInt();
  if (id >= 0 && id < (int)Hardware::TOTAL_SENSORS) {
    float t = hw.getTemperature(id);
    req->send(200, "text/plain", String(t));
  } else {
    req->send(404, "text/plain", "Sensor not found");
  }
}

void handleHeatTreatment(AsyncWebServerRequest *req) {
  Serial.printf("API Call: /heat-treatment (duty_cycle: %s)\n", req->hasParam("duty_cycle", true) ? req->getParam("duty_cycle", true)->value().c_str() : "N/A");
  if (!req->hasParam("duty_cycle", true)) { return req->send(400, "text/plain", "Missing 'duty_cycle' parameter"); }
  int dutyCycle = req->getParam("duty_cycle", true)->value().toInt();
  if (dutyCycle >= 0 && dutyCycle <= 255) {
    hw.enableFeedbackControl(false);  // Disable feedback control if manual control is used
    hw.setHeater(dutyCycle);
    heatTreatmentOn = (dutyCycle > 0);  // Heater is "on" if duty cycle is greater than 0
    if (heatTreatmentOn) {
      heatTreatmentStart = millis();
      req->send(200, "text/plain", "Heat treatment started with duty cycle " + String(dutyCycle));
    } else {
      req->send(200, "text/plain", "Heat treatment stopped");
    }
  } else {
    req->send(400, "text/plain", "Invalid duty cycle; use a value between 0 and 255");
  }
}

void handleTodoList(AsyncWebServerRequest *req) {
  String s;
  serializeJson(todoList, s);
  req->send(200, "application/json", s);
}

void handleTodoAdd(AsyncWebServerRequest *req) {
  Serial.printf("API Call: /todo (POST, task: %s)\n", req->hasParam("task", true) ? req->getParam("task", true)->value().c_str() : "N/A");
  if (!req->hasParam("task", true)) {
    return req->send(400, "text/plain", "Missing 'task' parameter");
  }
  String task = req->getParam("task", true)->value();
  todoList.add(task);
  req->send(200, "text/plain", "Task added");
}

void handleTodoUpdate(AsyncWebServerRequest *req) {
  Serial.printf("API Call: /todo/update (POST, id: %s, task: %s)\n",
                req->hasParam("id", true) ? req->getParam("id", true)->value().c_str() : "N/A",
                req->hasParam("task", true) ? req->getParam("task", true)->value().c_str() : "N/A");
  if (!req->hasParam("id", true) || !req->hasParam("task", true)) {
    return req->send(400, "text/plain", "Missing 'id' or 'task' parameter");
  }
  int id = req->getParam("id", true)->value().toInt();
  String task = req->getParam("task", true)->value();

  if (id >= 0 && id < todoList.size()) {
    todoList[id] = task;
    req->send(200, "text/plain", "Task updated");
  } else {
    req->send(404, "text/plain", "Task not found");
  }
}

void handleTodoDelete(AsyncWebServerRequest *req) {
  Serial.printf("API Call: /todo/delete (POST, id: %s)\n", req->hasParam("id", true) ? req->getParam("id", true)->value().c_str() : "N/A");
  if (!req->hasParam("id", true)) {
    return req->send(400, "text/plain", "Missing 'id' parameter");
  }
  int id = req->getParam("id", true)->value().toInt();

  if (id >= 0 && id < todoList.size()) {
    todoList.remove(id);
    req->send(200, "text/plain", "Task deleted");
  } else {
    req->send(404, "text/plain", "Task not found");
  }
}

void handleTemperatureControl(AsyncWebServerRequest *req) {
  Serial.printf("API Call: /temperature-control (target_temp: %s, enable_feedback: %s)\n",
                req->hasParam("target_temp", true) ? req->getParam("target_temp", true)->value().c_str() : "N/A",
                req->hasParam("enable_feedback", true) ? req->getParam("enable_feedback", true)->value().c_str() : "N/A");

  if (req->hasParam("target_temp", true)) {
    float targetTemp = req->getParam("target_temp", true)->value().toFloat();
    hw.setTargetTemperature(targetTemp);
  }

  if (req->hasParam("enable_feedback", true)) {
    bool enableFeedback = req->getParam("enable_feedback", true)->value().equalsIgnoreCase("true");
    hw.enableFeedbackControl(enableFeedback);
    req->send(200, "text/plain", "Feedback control " + String(enableFeedback ? "enabled" : "disabled"));
  }

  if (req->hasParam("enable_feedback", false) || req->hasParam("target_temp", false)) {
    req->send(400, "text/plain", "Missing 'target_temp' or 'enable_feedback' parameter");
  }
  return;
}

void handleNotFound(AsyncWebServerRequest *req) {
  Serial.printf("NOT FOUND: %s\n", req->url().c_str());
  req->send(404, "text/plain", "Not found");
}

// ————— Scheduled Task Checker —————

void checkScheduledTasks() {
  if (!heatTreatmentOn && timeClient.getHours() == heatTreatmentHour && timeClient.getMinutes() == heatTreatmentMinute && timeClient.getSeconds() < 2) {
    hw.setTargetTemperature(35.0);  // Example target for scheduled heat treatment
    hw.enableFeedbackControl(true);
    heatTreatmentOn = true;         // Indicate that some form of heating is active
    heatTreatmentStart = millis();  // Start duration timer for scheduled heat treatment
    Serial.println("Scheduled heat treatment started (feedback control).");
  }
}
