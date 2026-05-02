#include <DHT.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>
#include <WiFi.h>

#define DHTPIN 17 
#define DHTTYPE DHT22 
DHT dht(DHTPIN, DHTTYPE);

#define DEVICE_BT_SERVICE  "4fafc201-1fb5-459e-8fcc-c5c9c331914b"
#define WIFI_CRED_CHAR  "beb5483e-36e1-4688-b7f5-ea07361b26a8"
#define READINGS_CHAR     "cba1d466-344c-4be3-ab3f-189f80dd7510"
#define ACTION_CHAR       "cba1d466-344c-4be3-ab3f-189f80dd7511"

String receivedSSID = "";
String receivedPassword = "";

class WiFiCredentialsCallback : public BLECharacteristicCallbacks {
    void onWrite(BLECharacteristic* pCharacteristic) {
        String value = pCharacteristic->getValue().c_str();

        int separator = value.indexOf("::");
        if (separator != -1) {
            receivedSSID     = value.substring(0, separator);
            receivedPassword = value.substring(separator + 2);

            Serial.println("Received SSID: " + receivedSSID);
            Serial.println("Connecting to WiFi...");

            WiFi.begin(receivedSSID.c_str(), receivedPassword.c_str());
        }
    }
};

BLECharacteristic* pCharacteristic;

void setup() {
    Serial.begin(115200);
    dht.begin();

    BLEDevice::init("Aqua-Sensor");
    BLEServer* pServer = BLEDevice::createServer();
    BLEService* pService = pServer->createService(DEVICE_BT_SERVICE);

    pCharacteristic = pService->createCharacteristic(
        WIFI_CRED_CHAR,
        BLECharacteristic::PROPERTY_READ |
        BLECharacteristic::PROPERTY_WRITE |
        BLECharacteristic::PROPERTY_NOTIFY
    );

    pCharacteristic->addDescriptor(new BLE2902());
    pCharacteristic->setCallbacks(new WiFiCredentialsCallback());
    pService->start();

    BLEAdvertising* pAdvertising = BLEDevice::getAdvertising();
    pAdvertising->addServiceUUID(DEVICE_BT_SERVICE);
    pAdvertising->start();

    Serial.println("BLE ready, waiting for credentials...");
}

void loop() {
    // delay(2000);

    if (receivedSSID != "" && WiFi.status() == WL_CONNECTED) {
        Serial.println("WiFi Connected! IP: " + WiFi.localIP().toString());

        String response = "CONNECTED::AKUA-" + String((uint32_t)ESP.getEfuseMac(), HEX);
        pCharacteristic->setValue(response.c_str());
        pCharacteristic->notify();

        receivedSSID = "";
    }

    float humidity = dht.readHumidity();
    float temperature = dht.readTemperature();

    if (isnan(temperature) || isnan(humidity)) {
        Serial.println("Failed to read from DHT sensor!");
        return;
    }

    Serial.print("Temperature: ");
    Serial.print(temperature);
    Serial.print(" *C, Humidity: ");
    Serial.print(humidity);
    Serial.println(" %");

    delay(2000);
}