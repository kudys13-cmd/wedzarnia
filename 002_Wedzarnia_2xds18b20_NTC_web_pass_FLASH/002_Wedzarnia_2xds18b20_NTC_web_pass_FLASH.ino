// 002_Wedzarnia_2xds18b20_NTC_web_pass.ino - [MOD v4.0]
// [MOD] Zastąpiono kartę SD modułem W25Q128 (SPI Flash 16MB + LittleFS)
#include "config.h"
#include "state.h"
#include "hardware.h"
#include "storage.h"
#include "web_server.h"
#include "tasks.h"
#include "outputs.h"
#include "ui.h"
#include <esp_task_wdt.h>

void setup() {
    Serial.begin(115200);
    delay(100);
    
    Serial.println("\n==========================================================");
    Serial.println("     WEDZARNIA ESP32 v4.0 (W25Q128 Flash)      ");
    Serial.println("     by Wojtek - SPI Flash zamiast karty SD     ");
    Serial.println("==========================================================\n");
    
    log_msg(LOG_LEVEL_INFO, "Starting initialization sequence...");
    
    // 1. Inicjalizacja NVS
    nvs_init();
    esp_task_wdt_reset();
    
    // 2. Inicjalizacja mutexow stanu
    init_state();
    esp_task_wdt_reset();
    
    // 3. Inicjalizacja pinow GPIO
    hardware_init_pins();
    esp_task_wdt_reset();

    // 4. Inicjalizacja UI
    ui_init();
    esp_task_wdt_reset();
   
    // 5. Inicjalizacja PWM/LEDC
    hardware_init_ledc();
    esp_task_wdt_reset();
    
    // 6. Inicjalizacja wyswietlacza
    hardware_init_display();
    esp_task_wdt_reset();
    
    // 7. Inicjalizacja czujnikow temperatury
    hardware_init_sensors();
    esp_task_wdt_reset();
    
    // 8. [MOD] Inicjalizacja W25Q128 SPI Flash + LittleFS (zamiast karty SD)
    hardware_init_flash();
    esp_task_wdt_reset();

    // 9. Wczytaj konfiguracje z NVS
    storage_load_config_nvs();
    esp_task_wdt_reset();
    
    // 10. Uruchom uproszczona diagnostyke startowa
    runStartupSelfTest();
    esp_task_wdt_reset();
    
    // 11. Inicjalizacja WiFi
    hardware_init_wifi();
    esp_task_wdt_reset();
    
    if (WiFi.status() == WL_CONNECTED) {
        Serial.printf("\nWiFi Connected! IP: %s\n", WiFi.localIP().toString().c_str());
    } else {
        Serial.println("\nWiFi in AP mode only");
        Serial.printf("AP IP: %s\n", WiFi.softAPIP().toString().c_str());
    }
    esp_task_wdt_reset();
    
    // 12. Inicjalizacja serwera WWW
    web_server_init();
    esp_task_wdt_reset();
    
    // Sygnal dzwiekowy - gotowe
    buzzerBeep(2, 100, 100);
    
    Serial.println("\n==========================================================");
    Serial.println("     SYSTEM READY                               ");
    Serial.println("==========================================================");
    Serial.printf("Free heap: %d bytes\n", ESP.getFreeHeap());
    Serial.printf("CPU freq: %d MHz\n", ESP.getCpuFreqMHz());
    Serial.printf("W25Q128 Flash: %s\n", isFlashReady() ? "OK" : "ERROR");
    Serial.printf("Sensors found: %d\n", sensors.getDeviceCount());
    Serial.printf("WiFi: %s\n", WiFi.status() == WL_CONNECTED ? "CONNECTED" : "AP MODE");
    Serial.println("==========================================================\n");
    
    log_msg(LOG_LEVEL_INFO, "[SYS] Free heap: " + String(ESP.getFreeHeap()) + " bytes");
    log_msg(LOG_LEVEL_INFO, "[SYS] W25Q128: " + String(isFlashReady() ? "OK" : "ERROR"));
    log_msg(LOG_LEVEL_INFO, "[SYS] Sensors: " + String(sensors.getDeviceCount()));
    log_msg(LOG_LEVEL_INFO, "[SYS] WiFi: " + String(WiFi.status() == WL_CONNECTED ? "CONNECTED" : "AP MODE"));
    
    // 13. Uruchom zadania FreeRTOS
    tasks_create_all();
    
    Serial.println("\nV System initialization complete!");
    Serial.println("V ESP32 Wedzarnia v4.0 Ready!");
    Serial.println("\nWeb: http://" + WiFi.softAPIP().toString());
    Serial.println("Flash manager: http://" + WiFi.softAPIP().toString() + "/files");
    
    buzzerBeep(3, 150, 100);
}

void loop() {
    static unsigned long lastButtonDebug = 0;
    if (millis() - lastButtonDebug > 60000) {
        lastButtonDebug = millis();
        log_msg(LOG_LEVEL_DEBUG, 
            "Button States: UP=" + String(digitalRead(PIN_BTN_UP)) +
            " DOWN=" + String(digitalRead(PIN_BTN_DOWN)) +
            " ENTER=" + String(digitalRead(PIN_BTN_ENTER)) +
            " EXIT=" + String(digitalRead(PIN_BTN_EXIT)) +
            " DOOR=" + String(digitalRead(PIN_DOOR)));
    }
    
    vTaskDelay(pdMS_TO_TICKS(1000));
    
    static unsigned long loopCounter = 0;
    loopCounter++;
    if (loopCounter % 10 == 0) {
        uint32_t freeHeap = ESP.getFreeHeap();
        if (freeHeap < 20000) {
            log_msg(LOG_LEVEL_WARN, "Low heap memory: " + String(freeHeap) + " bytes");
        }
    }
}
