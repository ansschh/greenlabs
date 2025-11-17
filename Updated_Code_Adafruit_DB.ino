// This code is for the fume hood height sensors. It activates the buzzer if there is no motion detected and the fume hood is open for over 5 minutes. 
// This code does not use the reed switch. It determines if the fume hood is open based off of the height state (line 141)
// Written by: Genevieve Gandara, Summer 2024
#include "WiFiS3.h"
#include "Adafruit_MQTT.h"
#include "Adafruit_MQTT_Client.h"

// WiFi parameters
#define WLAN_SSID       "Caltech VASAA"
//#define WLAN_PASS       no password

// Adafruit IO
#define AIO_SERVER      "io.adafruit.com"
#define AIO_SERVERPORT  1883
#define AIO_USERNAME    "greenlabs"
#define AIO_KEY         "API_Key" 

// Lines of code to change for each sensor:
// 27 & 28: change the number
// 150: change the height limit, but 2 inches tends to be good
// 38: can change the delay time if you are testing it to be less than 5 minutes
// 32: might need to change to a different digital port if the buzzer is plugged into a different port

WiFiClient client;
// Setup the MQTT client class by passing in the WiFi client and MQTT server and login details.
Adafruit_MQTT_Client mqtt(&client, AIO_SERVER, AIO_SERVERPORT, AIO_USERNAME, AIO_KEY);
Adafruit_MQTT_Publish buzzerState = Adafruit_MQTT_Publish(&mqtt, AIO_USERNAME "/feeds/buzzerState19"); // Update name of feed
Adafruit_MQTT_Publish heightState = Adafruit_MQTT_Publish(&mqtt, AIO_USERNAME "/feeds/height.heightstate19"); // Update name of feed

// Define pin numbers
const int motionPin = 2; // Motion sensor pin
const int buzzerPin = 10; // Buzzer pin
const int trigPin = 4; // Ultrasonic sensor trigger pin
const int echoPin = 8; // Ultrasonic sensor echo pin

// Variables to manage timing
unsigned long motionLastDetectedTime = 0;
const unsigned long delayTime = 5000; // 5 seconds in milliseconds, can change to 5 seconds for testing
bool motionDetected = false;
unsigned long openTime = 0;
bool sashOpen = false;


// ************* Updates **************

static unsigned long lastReconnectAttempt = 0;
const unsigned long reconnectInterval = 20000; // 20 seconds

void setup() {
  Serial.begin(115200);
  
  pinMode(trigPin, OUTPUT);
  pinMode(echoPin, INPUT);
  pinMode(motionPin, INPUT); // Motion sensor pin set as input
  pinMode(buzzerPin, OUTPUT);
  digitalWrite(buzzerPin, LOW); // Ensure buzzer is off initially

  // Connect to WiFi access point (with timeout)
  Serial.println();
  Serial.print(F("Connecting to "));
  Serial.println(WLAN_SSID);
  WiFi.begin(WLAN_SSID);

  unsigned long wifiStart = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - wifiStart < 5000) { // 5 sec timeout
    delay(500);
    Serial.print(F("."));
  }
  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println(F("WiFi connected"));
    Serial.print(F("IP address: "));
    Serial.println(WiFi.localIP());
    connect();
  } else {
    Serial.println(F("WiFi connection failed. Will retry later."));
  }
}

// Connect to Adafruit IO via MQTT
void connect() {
  Serial.print(F("Connecting to Adafruit IO... "));
  int8_t ret;
  while ((ret = mqtt.connect()) != 0) {
    switch (ret) {
      case 1: Serial.println(F("Wrong protocol")); break;
      case 2: Serial.println(F("ID rejected")); break;
      case 3: Serial.println(F("Server unavailable")); break;
      case 4: Serial.println(F("Bad user/pass")); break;
      case 5: Serial.println(F("Not authorized")); break;
      case 6: Serial.println(F("Failed to subscribe")); break;
      default: Serial.println(F("Connection failed")); break;
    }

    if(ret >= 0)
      mqtt.disconnect();

    Serial.println(F("Retrying connection..."));
    delay(10000);
  }
  Serial.println(F("Adafruit IO Connected!"));
}

unsigned long lastHeightPublishTime = 0;  // Stores the last time the height was published
const long heightPublishInterval = 30000; // Interval at which to publish height data (30 seconds)

void loop() {
  // Continuously check connection
  if (WiFi.status() != WL_CONNECTED) {
    unsigned long now = millis();
    if (now - lastReconnectAttempt >= reconnectInterval) {
      lastReconnectAttempt = now;
      Serial.println("Reconnecting WiFi...");
      WiFi.disconnect();
      WiFi.begin(WLAN_SSID);
    }
  }

  // Retry MQTT if Wi-Fi is connected but MQTT is down
  if (WiFi.status() == WL_CONNECTED && !mqtt.connected()) {
    unsigned long now = millis();
    if (now - lastReconnectAttempt >= reconnectInterval) {
      lastReconnectAttempt = now;
      connect(); // Reconnect to Adafruit IO
    }
  }

  // Sensor readings and buzzer logic
  readSensorsAndUpdateBuzzer();

  // Check if it's time to publish height data
  if (millis() - lastHeightPublishTime >= heightPublishInterval) {
    publishHeightData();
    lastHeightPublishTime = millis(); // Reset the timer
  }
  // Add a delay to reduce the loop rate
  delay(100); // Delay of 100 milliseconds
}

unsigned long lastBuzzerPublishCheckTime = 0;  // Timestamp of the last buzzer state publish
const long buzzerPublishInterval = 20000; // Minimum interval between buzzer state updates (20 seconds)
const float BUZZER_THRESHOLD = 0.01; // Threshold for how many buzzes count as "significant"  
unsigned long buzzesInCurrentInterval = 0;  // Number of buzzes in the last `buzzerPublishInterval` interval
bool lastIntervalAverage = LOW; // Initialize the last known state of the buzzer
unsigned long sensorReadCount = 0; // Number of times sensors are read within an interval of length `buzzerPublishInterval` (updated dynamically)


void readSensorsAndUpdateBuzzer() {
    long duration, inches;
    
    // Trigger the measurement
    digitalWrite(trigPin, LOW);
    delayMicroseconds(2);
    digitalWrite(trigPin, HIGH);
    delayMicroseconds(10);
    digitalWrite(trigPin, LOW);

    // Read the echo
    duration = pulseIn(echoPin, HIGH);
    
    // Convert to distance in inches
    inches = microsecondsToInches(duration);

    // Read the motion sensor
    bool currentMotionState = digitalRead(motionPin);

    if (currentMotionState == HIGH) {
        motionLastDetectedTime = millis();
        motionDetected = true;
        digitalWrite(buzzerPin, LOW); // Turn off the buzzer if motion is detected
    } else {
        motionDetected = false;
    }
    // read the height sensor
    if (inches > 2 && !motionDetected) {
        sashOpen = true;
    } else {
        sashOpen = false;
        openTime = millis();
    }


    // Buzzer activation logic
    if (sashOpen && 
        !motionDetected && 
        (millis() - openTime > delayTime) && (millis() - motionLastDetectedTime > delayTime)) {
        digitalWrite(buzzerPin, HIGH); // Sound the buzzer if conditions are met
    } else {
        digitalWrite(buzzerPin, LOW); // Otherwise, ensure the buzzer is off
    }

    // Buzzer state tracking logic
    bool currentBuzzerState = digitalRead(buzzerPin);
    buzzesInCurrentInterval += currentBuzzerState;
    sensorReadCount++;

    // Check if it's time to evaluate and publish the buzzer state
    if (millis() - lastBuzzerPublishCheckTime > buzzerPublishInterval) {
        bool currentIntervalAverage = (bool)(((float)buzzesInCurrentInterval / sensorReadCount) >= BUZZER_THRESHOLD);

        if (currentIntervalAverage != lastIntervalAverage) {
            if (mqtt.connected()) {
              if (!buzzerState.publish((int32_t)currentIntervalAverage)) {
                Serial.println("Failed to publish buzzer state.");
              } else {
                Serial.println("Buzzer state published.");
              }
            }
            lastIntervalAverage = currentIntervalAverage;
        }
        
        // Reset counters for the next interval
        buzzesInCurrentInterval = 0;
        sensorReadCount = 0;
        lastBuzzerPublishCheckTime = millis(); // Update the last publish time
    }

    // Print debug information
    Serial.print("Motion Detected: ");
    Serial.println(currentMotionState);
    Serial.print("Buzzer State: ");
    Serial.println(currentBuzzerState);
    Serial.print("Height: ");
    Serial.println(inches);
    Serial.print("millis() - openTime: ");
    Serial.println(millis() - openTime);
}

void publishHeightData() {
  long duration, inches;
  // Trigger the measurement
  digitalWrite(trigPin, LOW);
  delayMicroseconds(2);
  digitalWrite(trigPin, HIGH);
  delayMicroseconds(10);
  digitalWrite(trigPin, LOW);

  // Read the echo
  duration = pulseIn(echoPin, HIGH);

  // Convert to distance
  inches = microsecondsToInches(duration);

  // Print and publish
  Serial.print(inches); Serial.println("in");

  // Publish height data
  if (mqtt.connected()) {
    if (!heightState.publish((int32_t)inches)) {
      Serial.println("Failed to publish height data.");
    }
}
}

long microsecondsToInches(long microseconds) {
  return microseconds / 74 / 2;
}
