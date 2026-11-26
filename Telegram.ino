
#include <ESP8266WiFi.h>
#include <WiFiClientSecure.h>
#include <ESP8266HTTPClient.h>
#include <SoftwareSerial.h>
#include <time.h>

#define WIFI_SSID       "internet"
#define WIFI_PASSWORD   "123456789"

#define BOT_TOKEN       "9119326288:AAHyVmSo8q2bhG42nbttb1brNNRzyEKg8KI"
#define CHAT_ID         "-1003872781707"

#define GPS_RX          D5

#define TRIG_PIN        D2
#define ECHO_PIN        D1

#define BUZZER_PIN      D7
#define SOS_PIN         D6

#define DISTANCE_LIMIT  30
#define BUZZER_INTERVAL 200

SoftwareSerial gpsSerial(GPS_RX, -1);

WiFiClientSecure secureClient;

String gpsLine = "";

double latitude = 0.0;
double longitude = 0.0;
double gpsSpeed = 0.0;

bool gpsValid = false;

bool lastSwitchState = HIGH;
bool buzzerState = false;

unsigned long lastBuzzerTime = 0;
unsigned long lastSwitchTime = 0;

const unsigned long DEBOUNCE_TIME = 50;

String urlEncode(String text) {
  String encoded = "";

  char c;
  char code0;
  char code1;

  for (int i = 0; i < text.length(); i++) {
    c = text.charAt(i);

    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
      encoded += c;
    } else {
      code1 = (c & 0x0F) + '0';
      if ((c & 0x0F) > 9) code1 = (c & 0x0F) - 10 + 'A';

      code0 = ((c >> 4) & 0x0F) + '0';
      if (((c >> 4) & 0x0F) > 9) code0 = ((c >> 4) & 0x0F) - 10 + 'A';

      encoded += '%';
      encoded += code0;
      encoded += code1;
    }
  }

  return encoded;
}

double convertCoordinate(String value, String direction) {
  if (value.length() < 4) return 0.0;

  double raw = value.toDouble();

  int degrees = (int)(raw / 100);
  double minutes = raw - (degrees * 100);

  double result = degrees + (minutes / 60.0);

  if (direction == "S" || direction == "W") {
    result = -result;
  }

  return result;
}

String getField(String data, int fieldNumber) {
  int start = 0;
  int end = -1;

  for (int i = 0; i <= fieldNumber; i++) {
    start = end + 1;
    end = data.indexOf(',', start);

    if (end == -1) {
      if (i == fieldNumber) {
        return data.substring(start);
      }
      return "";
    }
  }

  return data.substring(start, end);
}

void readGPS() {
  while (gpsSerial.available()) {
    char c = gpsSerial.read();

    if (c == '\n') {
      if (gpsLine.startsWith("$GPRMC") || gpsLine.startsWith("$GNRMC")) {

        String status = getField(gpsLine, 2);

        if (status == "A") {
          String lat = getField(gpsLine, 3);
          String latDir = getField(gpsLine, 4);

          String lon = getField(gpsLine, 5);
          String lonDir = getField(gpsLine, 6);

          String speed = getField(gpsLine, 7);

          latitude = convertCoordinate(lat, latDir);
          longitude = convertCoordinate(lon, lonDir);

          gpsSpeed = speed.toFloat() * 1.852;

          if (latitude != 0.0 && longitude != 0.0) {
            gpsValid = true;
          }
        } else {
          gpsValid = false;
        }
      }

      gpsLine = "";
    } else if (c != '\r') {
      if (gpsLine.length() < 120) {
        gpsLine += c;
      } else {
        gpsLine = "";
      }
    }
  }
}

float readDistance() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);

  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);

  digitalWrite(TRIG_PIN, LOW);

  unsigned long duration = pulseIn(ECHO_PIN, HIGH, 30000);

  if (duration == 0) {
    return -1;
  }

  return duration * 0.0343 / 2.0;
}

void controlBuzzer(float distance) {
  if (distance > 0 && distance < DISTANCE_LIMIT) {

    if (millis() - lastBuzzerTime >= BUZZER_INTERVAL) {
      lastBuzzerTime = millis();

      buzzerState = !buzzerState;

      digitalWrite(BUZZER_PIN, buzzerState ? HIGH : LOW);
    }

  } else {
    buzzerState = false;
    digitalWrite(BUZZER_PIN, LOW);
  }
}

String getDateTime() {
  time_t now = time(nullptr);

  if (now < 100000) {
    return "Time not synchronized";
  }

  struct tm timeInfo;
  localtime_r(&now, &timeInfo);

  char buffer[30];

  strftime(buffer, sizeof(buffer), "%d/%m/%Y %H:%M:%S", &timeInfo);

  return String(buffer);
}

bool sendTelegramMessage(String message) {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WiFi disconnected");
    return false;
  }

  HTTPClient http;

  secureClient.setInsecure();

  String url = "https://api.telegram.org/bot";
  url += BOT_TOKEN;
  url += "/sendMessage";

  http.begin(secureClient, url);
  http.addHeader("Content-Type", "application/x-www-form-urlencoded");

  String body = "chat_id=" + urlEncode(CHAT_ID);
  body += "&text=" + urlEncode(message);

  int httpCode = http.POST(body);

  String response = http.getString();

  Serial.println("Telegram Message:");
  Serial.println(httpCode);
  Serial.println(response);

  http.end();

  return httpCode == 200;
}

bool sendTelegramLocation() {
  if (WiFi.status() != WL_CONNECTED || !gpsValid) {
    return false;
  }

  HTTPClient http;

  secureClient.setInsecure();

  String url = "https://api.telegram.org/bot";
  url += BOT_TOKEN;
  url += "/sendLocation";

  http.begin(secureClient, url);
  http.addHeader("Content-Type", "application/x-www-form-urlencoded");

  String body = "chat_id=" + urlEncode(CHAT_ID);
  body += "&latitude=" + String(latitude, 6);
  body += "&longitude=" + String(longitude, 6);

  int httpCode = http.POST(body);

  String response = http.getString();

  Serial.println("Telegram Location:");
  Serial.println(httpCode);
  Serial.println(response);

  http.end();

  return httpCode == 200;
}

void sendSOS() {
  Serial.println();
  Serial.println("========== SOS PRESSED ==========");

  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WiFi not connected");
    return;
  }

  if (gpsValid) {

    Serial.println("GPS Position:");
    Serial.println(latitude, 6);
    Serial.println(longitude, 6);

    sendTelegramLocation();

    String message = "SOS! REQUEST HELP\n\n";
    message += "Latitude: " + String(latitude, 6) + "\n";
    message += "Longitude: " + String(longitude, 6) + "\n";
    message += "Speed: " + String(gpsSpeed, 2) + " km/h\n";
    message += "Date/Time: " + getDateTime() + "\n";
    message += "Google Maps: https://www.google.com/maps?q=";
    message += String(latitude, 6);
    message += ",";
    message += String(longitude, 6);

    sendTelegramMessage(message);

  } else {

    String message = "SOS! REQUEST HELP\n\n";
    message += "GPS position not available\n";
    message += "Date/Time: " + getDateTime();

    sendTelegramMessage(message);
  }

  Serial.println("========== SOS FINISHED ==========");
}

void checkSOSButton() {
  bool currentState = digitalRead(SOS_PIN);

  if (currentState != lastSwitchState) {
    lastSwitchTime = millis();
    lastSwitchState = currentState;
  }

  static bool stableState = HIGH;

  if (millis() - lastSwitchTime >= DEBOUNCE_TIME) {

    if (currentState != stableState) {
      stableState = currentState;

      if (stableState == LOW) {
        sendSOS();
      }
    }
  }
}

void connectWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  Serial.print("Connecting WiFi");

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }

  Serial.println();
  Serial.println("WiFi Connected");
  Serial.print("IP Address: ");
  Serial.println(WiFi.localIP());
}

void setup() {
  Serial.begin(115200);

  gpsSerial.begin(9600);

  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);

  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);

  pinMode(SOS_PIN, INPUT_PULLUP);

  connectWiFi();

  configTime(7 * 3600, 0, "pool.ntp.org", "time.nist.gov");

  Serial.println();
  Serial.println("GPS SOS SYSTEM READY");
  Serial.println("Ultrasonic: D2 / D1");
  Serial.println("Buzzer: D7");
  Serial.println("SOS Switch: D6");
}

void loop() {
  readGPS();

  float distance = readDistance();

  controlBuzzer(distance);

  checkSOSButton();

  static unsigned long lastPrint = 0;

  if (millis() - lastPrint >= 1000) {
    lastPrint = millis();

    Serial.print("Distance: ");
    Serial.print(distance);
    Serial.print(" cm | GPS: ");

    if (gpsValid) {
      Serial.print(latitude, 6);
      Serial.print(", ");
      Serial.print(longitude, 6);
      Serial.print(" | Speed: ");
      Serial.print(gpsSpeed);
      Serial.print(" km/h");
    } else {
      Serial.print("Waiting");
    }

    Serial.println();
  }

  yield();
}
