#include <ESP8266WiFi.h>
#include "EspMQTTClient.h"

#define LUT_VALUES 101

#define PWM_FREQ 200
#define PWM_RANGE 1023

#define ledPIN 2
#define potPIN A0

#define SAMPLE_INTERVAL 100  // 100 ms between readings
#define SAMPLE_COUNT 10      // store last 10 samples → 1 second
#define DEVIATION_THRESHOLD 7
#define INVERT_POTENTIOMETER true

#define SETTLE_TIME 5000  // 2000 ms to consider potentiometer settled
#define SETTLE_INTERVAL 1000
#define SETTLE_COUNT 5
#define SETTLE_SENSITIVITY 4


const uint16_t dimmingLUT[LUT_VALUES] = {
  0, 1, 2, 3, 4, 5, 6, 7, 8, 9,
  10, 11, 12, 13, 14, 15, 16, 17, 18, 19,
  21, 24, 27, 30, 33, 36, 40, 44, 48, 52,
  56, 61, 66, 71, 76, 82, 88, 94, 100, 106,
  113, 120, 127, 134, 142, 150, 158, 167, 175, 184,
  193, 203, 212, 222, 233, 243, 254, 265, 276, 288,
  300, 312, 324, 337, 350, 363, 377, 391, 405, 419,
  434, 449, 465, 480, 496, 512, 529, 546, 563, 581,
  598, 616, 635, 654, 673, 692, 712, 732, 752, 773,
  794, 815, 837, 859, 881, 904, 927, 950, 974, 998,
  1023
};


// WiFi settings
const char *ssid = "dubita_sri";
const char *password = "#785_beta";

// MQTT Broker settings
const char *mqtt_broker = "rpetrovan2.go.ro";                             // EMQX broker endpoint
const char *mqtt_username = "pedroSmartHome";                             // MQTT username for authentication
const char *mqtt_password = "paradiseIsSomethingYouHaveToBuildYourself";  // MQTT password for authentication
const int mqtt_port = 1883;                                               // MQTT port (TCP)

String clientId;
EspMQTTClient *client;

int potentiometerValue = 0;
int potSamples[SAMPLE_COUNT];
int settleSamples[SETTLE_COUNT];
int sampleIndex = 0;
int settleIndex = 0;
bool samplesFilled = false;
bool settleFilled = false;
unsigned long lastSampleTime = 0;
unsigned long lastSettleSampleTime = 0;
bool potActive = false;
bool settled = false;
int lastBrightnessSent = -1;
int currentBrightness = -1;

void setup() {
  // put your setup code here, to run once:
  pinMode(ledPIN, OUTPUT);
  analogWriteRange(PWM_RANGE);
  analogWriteFreq(PWM_FREQ);
  Serial.begin(9600);

  clientId = "esp8266-" + WiFi.macAddress();
  client = new EspMQTTClient(
    ssid,
    password,
    mqtt_broker,      // MQTT Broker server ip
    mqtt_username,    // Can be omitted if not needed
    mqtt_password,    // Can be omitted if not needed
    clientId.c_str()  // Client name that uniquely identify your device
  );
}

void loop() {
  // put your main code here, to run repeatedly:
  client->loop();
  handlePotentiometerReading();

  delay(1);
}

void onConnectionEstablished() {
  Serial.println("\n\nConnection was established\n");
  String subTopic = "device/" + clientId;
  String pubTopic = "init/" + clientId;

  client->publish(pubTopic, "[CONNECTED]");
  client->subscribe(subTopic, onDeviceTopicReceive);
}

void onDeviceTopicReceive(const String &payload) {
  int brightnessPos = payload.indexOf("[BRIGHTNESS]");
  if (brightnessPos != -1) {
    brightnessPos += 12;
    int brightness = payload.substring(brightnessPos, brightnessPos + 3).toInt();

    // Set LED to received brightness
    setBrightness(brightness);

    // Disable potentiometer until next trigger
    potActive = false;
    samplesFilled = false;  // reset buffer
    sampleIndex = 0;
  }
}

void handlePotentiometerReading() {
  unsigned long currentTime = millis();

  if (currentTime - lastSampleTime >= SAMPLE_INTERVAL) {
    lastSampleTime = currentTime;

    int potValue = floor((float)analogRead(potPIN) / 10.24);
    if (INVERT_POTENTIOMETER) {
      potValue = 100 - potValue;
    }

    // Serial.println(potValue);

    // Store in circular buffer
    potSamples[sampleIndex] = potValue;
    sampleIndex = (sampleIndex + 1) % SAMPLE_COUNT;
    if (sampleIndex == 0 && !samplesFilled) samplesFilled = true;

    // Check activation trigger if potentiometer is not active
    if (!potActive && samplesFilled) {
      int start = potSamples[sampleIndex];
      int end = potSamples[(sampleIndex - 1) % SAMPLE_COUNT];
      if (abs(start - end) > DEVIATION_THRESHOLD) {
        potActive = true;
      }
    }

    // Update LED if active
    if (potActive) {
      setBrightness(potValue);

      if (currentTime - lastSettleSampleTime >= SETTLE_INTERVAL) {
        settleSamples[settleIndex] = potValue;
        settleIndex = (settleIndex + 1) % SETTLE_COUNT;
        if (settleIndex == 0 && !settleFilled) settleFilled = true;

        bool settled = true;
        for (int i = 0; i < SETTLE_COUNT - 1; i++) {
          if (abs(settleSamples[i] - settleSamples[i + 1]) >= SETTLE_SENSITIVITY) {
            settled = false;
          }
        }

        if (settled && abs(lastBrightnessSent - potValue) >= SETTLE_SENSITIVITY || (potValue == 0 && lastBrightnessSent != 0) || (potValue == 100 && lastBrightnessSent != 100)) {
          String pubTopic = "device/" + clientId + "/update";
          client->publish(pubTopic, "[BRIGHTNESS]" + String(potValue));
          lastBrightnessSent = potValue;
        }
      }
    }
  }
}

void setBrightness(int brightness) {
  if ((brightness == 0 && currentBrightness != 0) || (brightness == 100 && currentBrightness != 100) || abs(brightness - currentBrightness) >= SETTLE_SENSITIVITY) {
    if (brightness >= 0 && brightness <= 100) {
      analogWrite(ledPIN, dimmingLUT[brightness]);
      currentBrightness = brightness;
      // Serial.println(currentBrightness);
    }
  }
}
