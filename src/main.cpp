#include <DHT.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>
#include <WiFi.h>
#include <Preferences.h>
#include <iostream>
#include <ctime> 

#include <OneWire.h>
#include <DallasTemperature.h>

#define PIN_PH         35
#define PIN_TDS        39
#define PIN_TURBIDITY  34
#define PIN_TEMP       14 

#define ADC_RESOLUTION  4095.0f
#define VREF            3.3f
#define NUM_SAMPLES     10
#define SAMPLE_DELAY_MS 10

#define PH_VOLTAGE_AT_7   1.702f
#define PH_SLOPE          16.67f 

#define TDS_FACTOR        0.5f

#define TURBIDITY_MAX_NTU 3000.0f

using namespace std;

#define DHTPIN 5
#define DHTTYPE DHT11 
DHT dht(DHTPIN, DHTTYPE);

#define DEVICE_BT_SERVICE "4fafc201-1fb5-459e-8fcc-c5c9c331914b"

#define BT_CONNECTION_CHAR    "beb5483e-36e1-4688-b7f5-ea07361b26a8"
#define WIFI_CONNECTION_CHAR    "c30e41ae-10c7-4208-b531-c0c74c1ad031"
#define DATA_READINGS_CHAR     "461b434b-3d65-4d8a-9584-83eb33806a8a"
#define ACTION_CHAR       "83264c91-9912-49cc-ac89-7fd9a26890d9"


String receivedSSID = "";
String receivedPassword = "";
String btKey = "";

BLECharacteristic* pBTCharacteristic;
BLECharacteristic* pWiFiCharacteristic;
BLECharacteristic* pDataCharacteristic;
Preferences config;

OneWire           oneWire(PIN_TEMP);
DallasTemperature tempSensor(&oneWire);

float pH        = 0;
float tds       = 0;
float turbidity = 0;
float tempC = 0;

float readADC_Avg(uint8_t pin) {
  long sum = 0;
  for (int i = 0; i < NUM_SAMPLES; i++) {
    sum += analogRead(pin);
    delay(SAMPLE_DELAY_MS);
  }
  return (float)sum / NUM_SAMPLES;
}

float convertToPH(float rawADC) {
  float voltage = (rawADC / ADC_RESOLUTION) * VREF;
  float pH = 7.0f + ((PH_VOLTAGE_AT_7 - voltage) * PH_SLOPE);
  return constrain(pH, 0.0f, 14.0f);
}

float convertToTDS(float rawADC, float tempC) {
  float voltage      = (rawADC / ADC_RESOLUTION) * VREF;
  float tempCoeff    = 1.0f + 0.02f * (tempC - 25.0f); 
  float compVoltage  = voltage / tempCoeff;
  float tds = (133.42f * compVoltage * compVoltage * compVoltage
              - 255.86f * compVoltage * compVoltage
              + 857.39f * compVoltage) * TDS_FACTOR;
  return max(tds, 0.0f);
}

float convertToTurbidity(float rawADC) {
  float voltage = (rawADC / ADC_RESOLUTION) * VREF;
  float ntu = TURBIDITY_MAX_NTU * (1.0f - (voltage / VREF));
  return constrain(ntu, 0.0f, TURBIDITY_MAX_NTU);
}

class BTConnectionCallback : public BLECharacteristicCallbacks {
    void onWrite(BLECharacteristic* pCharacteristic) {
        String pairKey = pCharacteristic->getValue().c_str();
        if (pairKey == "PING"){
            Serial.println("Recieved Ping");
        };
        
        config.begin("akua", false);
        config.putString("BTKEY", pairKey);
        btKey = pairKey;
        config.end();

        String response = "SUCCESS::null::KEY-SAVED";
        pBTCharacteristic->setValue(response.c_str());
        pBTCharacteristic->notify();
        Serial.println("Status: " + response);
    }
};

class ServerCallbacks : public BLEServerCallbacks {
    void onConnect(BLEServer* pServer) {
        Serial.println("Client connected");
        BLEDevice::getAdvertising()->stop();
    }

    void onDisconnect(BLEServer* pServer) {
        Serial.println("Client disconnected, restarting advertising...");
        delay(500);
        BLEDevice::getAdvertising()->start();
    }
};

class DataReadingsCallback : public BLECharacteristicCallbacks {
    void onWrite(BLECharacteristic* pDataCharacteristic) {
        Serial.println("PLEASE WORK");
        String authKey = pDataCharacteristic->getValue().c_str();
        String responseMessage;
        boolean sendReadings = false;
        Serial.println("Auth key" + authKey);
        if (btKey == ""){
            config.begin("akua", false);
            btKey = config.getString("BTKEY");
            config.end();
        }
        Serial.println("BT key" + btKey);
        if(!btKey.equals(authKey)){
            responseMessage = "false::null::Devices are not connected... reconnect devices";
            return;
        } else {
            // float ph = dht.readHumidity() || 50.0; 
            // float temp = dht.readTemperature() || 24.0;
            // float turb = 3.0;
            // float tds = 500.0;

            // if (isnan(temp) || isnan(ph)) {
            //     Serial.println("Failed to read from DHT sensor!");
            //     return;
            // }

            responseMessage = "ph=" + String(pH) + "::temp=" + String(tempC) + "::turb=" + String(turbidity) + "::tds=" + String(tds);
        }

        Serial.println(responseMessage);
        
        pDataCharacteristic->setValue(responseMessage.c_str());
    }
};

class WiFiCredCallback: public BLECharacteristicCallbacks {
    void onWrite(BLECharacteristic* pWiFiCharacteristic){
        String credentials = pWiFiCharacteristic->getValue().c_str();    

        int separator = credentials.indexOf("::");
        if (separator != -1) {
            receivedSSID     = credentials.substring(0, separator);
            receivedPassword = credentials.substring(separator + 2);

            Serial.println("Received SSID: " + receivedSSID);
            Serial.println("Connecting to WiFi...");

            wl_status_t connection_status = WiFi.begin(receivedSSID.c_str(), receivedPassword.c_str());
            if (connection_status == WL_CONNECTED) {
                Serial.println("WiFi Connected! IP: " + WiFi.localIP().toString());
                config.begin("akua", false);
                config.putString("WiFi", credentials);
                config.end();
                String response = "CONNECTED::AKUA-" + String((uint32_t)ESP.getEfuseMac(), HEX);
                pBTCharacteristic->setValue(response.c_str());
                pBTCharacteristic->notify();
                
            } else {
                Serial.println("WiFi Connection Failed with status: " + String(connection_status));
                receivedSSID = "";
                receivedPassword = "";
            }
        }
    }
};


void setup() {
    Serial.begin(115200);
    dht.begin();

    config.begin("akua", false);
    config.remove("BTKEY");
    Serial.println("BT Key from config: " + config.getString("BTKEY"));
    config.end();


    analogReadResolution(12);
    analogSetAttenuation(ADC_11db); 

    tempSensor.begin();

    BLEDevice::init("Aqua-Sensor");
    BLEServer* pServer = BLEDevice::createServer();
    pServer->setCallbacks(new ServerCallbacks());
    BLEService* pService = pServer->createService(DEVICE_BT_SERVICE);

    pBTCharacteristic = pService->createCharacteristic(
        BT_CONNECTION_CHAR,
        BLECharacteristic::PROPERTY_READ |
        BLECharacteristic::PROPERTY_WRITE |
        BLECharacteristic::PROPERTY_NOTIFY
    );

    pBTCharacteristic->addDescriptor(new BLE2902());
    pBTCharacteristic->setCallbacks(new BTConnectionCallback());

    
    pWiFiCharacteristic = pService->createCharacteristic(
        WIFI_CONNECTION_CHAR,
        BLECharacteristic::PROPERTY_WRITE
    );
    pWiFiCharacteristic->addDescriptor(new BLE2902());
    pWiFiCharacteristic->setCallbacks(new WiFiCredCallback());


    pDataCharacteristic = pService->createCharacteristic(
        DATA_READINGS_CHAR,
        BLECharacteristic::PROPERTY_READ |
        BLECharacteristic::PROPERTY_WRITE |
        BLECharacteristic::PROPERTY_NOTIFY
    );
    pDataCharacteristic->addDescriptor(new BLE2902());
    pDataCharacteristic->setCallbacks(new DataReadingsCallback());

    pService->start();

    BLEAdvertising* pAdvertising = BLEDevice::getAdvertising();
    pAdvertising->addServiceUUID(DEVICE_BT_SERVICE);
    pAdvertising->start();

    Serial.println("BLE ready, waiting for credentials...");
}

void loop() {
    delay(2000);

    // if (receivedSSID != "" && WiFi.status() == WL_CONNECTED) {
    //     Serial.println("WiFi Connected! IP: " + WiFi.localIP().toString());
    //     String response = "CONNECTED::AKUA-" + String((uint32_t)ESP.getEfuseMac(), HEX);
    //     pBTCharacteristic->setValue(response.c_str());
    //     pBTCharacteristic->notify();
    //     receivedSSID = "";
    // }

    float humidity = dht.readHumidity() || 50.0;
    float temperature = dht.readTemperature() || 24.0;

    if (isnan(temperature) || isnan(humidity)) {
        Serial.println("Failed to read from DHT sensor!");
        return;
    }


    tempSensor.requestTemperatures();
    tempC = tempSensor.getTempCByIndex(0);

    if (tempC == DEVICE_DISCONNECTED_C) {
        Serial.println("[WARN] Temperature sensor not found — using 25 °C default");
        tempC = 25.0f;
    }

    float rawPH         = readADC_Avg(PIN_PH);
    float rawTDS        = readADC_Avg(PIN_TDS);
    float rawTurbidity  = readADC_Avg(PIN_TURBIDITY);

    pH        = convertToPH(rawPH);
    tds       = convertToTDS(rawTDS, tempC);
    turbidity = convertToTurbidity(rawTurbidity);

    Serial.printf("pH: %5.2f  |  TDS: %7.1f ppm  |  Turbidity: %7.1f NTU  |  Temp: %.1f °C\n", pH, tds, turbidity, tempC);

    // if (pH < 6.5f || pH > 8.5f)       Serial.println("  ⚠ pH out of safe drinking range (6.5–8.5)");
    // if (tds > 500.0f)                  Serial.println("  ⚠ TDS exceeds WHO guideline (500 ppm)");
    // if (turbidity > 4.0f)              Serial.println("  ⚠ Turbidity above WHO limit (4 NTU)");
    // if (tempC > 35.0f)                 Serial.println("  ⚠ High temperature detected");

    Serial.print("Temperature: ");
    Serial.print(temperature);
    Serial.print(" *C, Humidity: ");
    Serial.print(humidity);
    Serial.println(" %");

    delay(2000);
}