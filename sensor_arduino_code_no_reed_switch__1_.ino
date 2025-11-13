// Fume hood height sensor + buzzer
// Now sends data to InfluxDB instead of Adafruit IO MQTT

#include "WiFiS3.h"

// ================== WiFi CONFIG ==================
#define WLAN_SSID  "Caltech Visitor"      // change to your real WiFi
// #define WLAN_PASS "your_password"     // uncomment if needed

// ================== INFLUXDB CONFIG ==================
// Change ALL of these to match your InfluxDB setup
#define INFLUX_HOST   "https://us-east-1-1.aws.cloud2.influxdata.com/"     // InfluxDB server IP or hostname
#define INFLUX_PORT   443                // InfluxDB HTTP port (default 8086)
#define INFLUX_ORG    "GreenLabs"          // InfluxDB org
#define INFLUX_BUCKET "FUME_HOOD"       // InfluxDB bucket
#define INFLUX_TOKEN  "q9Bt8NaDKmjGeeIdfMWRz2kA4nn9VJHKbxMn6KERPugYiZzpkvnYe_e08TrgzZ3SabRXO1Hgg5wDXjUsbbvFXg=="   // InfluxDB API token

// Measurement/tag config
#define INFLUX_MEASUREMENT "fume_hood"
#define INFLUX_SENSOR_TAG  "sensor19"     // distinguish between hoods

WiFiSSLClient influxClient;

// ================== PINS ==================
const int motionPin = 2;   // Motion sensor pin
const int buzzerPin = 10;  // Buzzer pin
const int trigPin   = 4;   // Ultrasonic trigger
const int echoPin   = 8;   // Ultrasonic echo

// ================== LOGIC STATE ==================
unsigned long motionLastDetectedTime = 0;
const unsigned long delayTime = 5000; // ms; use 300000 for real 5 min
bool motionDetected = false;
unsigned long openTime = 0;
bool sashOpen = false;

// Height publish timing
unsigned long lastHeightPublishTime = 0;
const unsigned long heightPublishInterval = 30000; // 30 s

// Buzzer aggregate publish timing (still used locally; not sent to Adafruit now)
unsigned long lastBuzzerPublishCheckTime = 0;
const long buzzerPublishInterval = 20000;   // 20 s window
const float BUZZER_THRESHOLD = 0.01;        // Fraction of time buzzer is on
unsigned long buzzesInCurrentInterval = 0;
bool lastIntervalAverage = LOW;
unsigned long sensorReadCount = 0;

// WiFi reconnect timing
const unsigned long WIFI_RETRY_INTERVAL = 10000;  // 10 s between WiFi attempts
unsigned long lastWifiAttempt = 0;

// ================== FORWARD DECLARATIONS ==================
bool connectWiFiOnce();
void readSensorsAndUpdateBuzzer();
void publishHeightData();
void sendToInflux(long inches, bool buzzerOn, bool motionOn);
long microsecondsToInches(long microseconds);

// ================== WIFI CONNECT (ONE SHOT) ==================
bool connectWiFiOnce() {
  Serial.println();
  Serial.print(F("Connecting to "));
  Serial.println(WLAN_SSID);

  WiFi.disconnect();
  // If you have a password, use: WiFi.begin(WLAN_SSID, WLAN_PASS);
  WiFi.begin(WLAN_SSID);

  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 10000) { // max 10 s
    delay(500);
    Serial.print(F("."));
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println();
    Serial.println(F("WiFi connected"));
    Serial.print(F("IP: "));
    Serial.println(WiFi.localIP());
    return true;
  } else {
    Serial.println();
    Serial.println(F("WiFi connect TIMEOUT"));
    return false;
  }
}

// ================== SETUP ==================
void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println(F("BOOT"));

  pinMode(trigPin, OUTPUT);
  pinMode(echoPin, INPUT);
  pinMode(motionPin, INPUT);
  pinMode(buzzerPin, OUTPUT);
  digitalWrite(buzzerPin, LOW);

  connectWiFiOnce();
}

// ================== MAIN LOOP ==================
void loop() {
  unsigned long now = millis();

  // Always read sensors and drive buzzer
  readSensorsAndUpdateBuzzer();

  // Periodic height publish to Influx
  if (now - lastHeightPublishTime >= heightPublishInterval) {
    publishHeightData();
    lastHeightPublishTime = now;
  }

  // WiFi background reconnect
  if (WiFi.status() != WL_CONNECTED) {
    if (now - lastWifiAttempt >= WIFI_RETRY_INTERVAL) {
      lastWifiAttempt = now;
      connectWiFiOnce();
    }
  }

  delay(50);
}

// ================== SENSOR + BUZZER LOGIC ==================
void readSensorsAndUpdateBuzzer() {
  long duration, inches;

  // Ultrasonic trigger pulse
  digitalWrite(trigPin, LOW);
  delayMicroseconds(2);
  digitalWrite(trigPin, HIGH);
  delayMicroseconds(10);
  digitalWrite(trigPin, LOW);

  // Echo read
  duration = pulseIn(echoPin, HIGH);
  inches = microsecondsToInches(duration);

  // Motion sensor
  bool currentMotionState = digitalRead(motionPin);

  if (currentMotionState == HIGH) {
    motionLastDetectedTime = millis();
    motionDetected = true;
    digitalWrite(buzzerPin, LOW);
  } else {
    motionDetected = false;
  }

  // Sash open if height above threshold and no motion
  if (inches > 2 && !motionDetected) {   // tweak threshold as needed
    sashOpen = true;
  } else {
    sashOpen = false;
    openTime = millis();
  }

  // Buzzer activation
  if (sashOpen &&
      !motionDetected &&
      (millis() - openTime > delayTime) &&
      (millis() - motionLastDetectedTime > delayTime)) {
    digitalWrite(buzzerPin, HIGH);
  } else {
    digitalWrite(buzzerPin, LOW);
  }

  // Buzzer aggregate (same idea as original)
  bool currentBuzzerState = digitalRead(buzzerPin);
  buzzesInCurrentInterval += currentBuzzerState;
  sensorReadCount++;

  if (millis() - lastBuzzerPublishCheckTime > buzzerPublishInterval) {
    bool currentIntervalAverage =
      (bool)(((float)buzzesInCurrentInterval / sensorReadCount) >= BUZZER_THRESHOLD);

    // You were publishing this to Adafruit; now you can log it or ignore it
    if (currentIntervalAverage != lastIntervalAverage) {
      Serial.print(F("Buzzer aggregated state changed to "));
      Serial.println(currentIntervalAverage);
      lastIntervalAverage = currentIntervalAverage;
    }

    buzzesInCurrentInterval = 0;
    sensorReadCount = 0;
    lastBuzzerPublishCheckTime = millis();
  }

  // Debug
  Serial.print(F("Motion Detected: "));
  Serial.println(currentMotionState);
  Serial.print(F("Buzzer State: "));
  Serial.println(currentBuzzerState);
  Serial.print(F("Height: "));
  Serial.println(inches);
  Serial.print(F("millis() - openTime: "));
  Serial.println(millis() - openTime);
}

// ================== HEIGHT PUBLISH (CALLS INFLUX) ==================
void publishHeightData() {
  long duration, inches;

  // Fresh ultrasonic measurement
  digitalWrite(trigPin, LOW);
  delayMicroseconds(2);
  digitalWrite(trigPin, HIGH);
  delayMicroseconds(10);
  digitalWrite(trigPin, LOW);

  duration = pulseIn(echoPin, HIGH);
  inches = microsecondsToInches(duration);

  bool buzzerOn = digitalRead(buzzerPin);
  bool motionOn = motionDetected;

  Serial.print(inches);
  Serial.println(F(" in"));

  // Send to InfluxDB (if WiFi is up)
  if (WiFi.status() == WL_CONNECTED) {
    sendToInflux(inches, buzzerOn, motionOn);
  } else {
    Serial.println(F("Skip Influx: WiFi down"));
  }
}

// ================== INFLUXDB WRITE ==================
void sendToInflux(long inches, bool buzzerOn, bool motionOn) {
  // Build Influx line protocol:
  // fume_hood,sensor=sensor19 height=12i,buzzer=0i,motion=1i
  String line = "";
  line.reserve(80);

  line += INFLUX_MEASUREMENT;
  line += ",sensor=";
  line += INFLUX_SENSOR_TAG;
  line += " height=";
  line += String(inches);
  line += "i,buzzer=";
  line += String(buzzerOn ? 1 : 0);
  line += "i,motion=";
  line += String(motionOn ? 1 : 0);
  line += "i";

  String postData = line + "\n";

  if (!influxClient.connect(INFLUX_HOST, INFLUX_PORT)) {
    Serial.println(F("Influx connect failed"));
    return;
  }

  // HTTP POST /api/v2/write?bucket=...&org=...
  influxClient.print(F("POST /api/v2/write?bucket="));
  influxClient.print(INFLUX_BUCKET);
  influxClient.print(F("&org="));
  influxClient.print(INFLUX_ORG);
  influxClient.println(F(" HTTP/1.1"));

  influxClient.print(F("Host: "));
  influxClient.println(INFLUX_HOST);
  influxClient.println(F("User-Agent: Arduino-UNO-R4"));
  influxClient.println(F("Connection: close"));
  influxClient.println(F("Content-Type: text/plain; charset=utf-8"));
  influxClient.print(F("Authorization: Token "));
  influxClient.println(INFLUX_TOKEN);
  influxClient.print(F("Content-Length: "));
  influxClient.println(postData.length());
  influxClient.println();
  influxClient.print(postData);

  // Optional: read and dump response (or just close)
  unsigned long start = millis();
  while (influxClient.connected() && millis() - start < 1000) {
    while (influxClient.available()) {
      char c = influxClient.read();
      // Serial.write(c); // uncomment to see HTTP response
      start = millis();
    }
  }
  influxClient.stop();

  Serial.println(F("Influx write sent"));
}

// ================== HELPER ==================
long microsecondsToInches(long microseconds) {
  return microseconds / 74 / 2;
}
