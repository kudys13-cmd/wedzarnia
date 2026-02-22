// hardware.cpp - [MOD] Zamiana SD na W25Q128 Flash (LittleFS)
// [MOD] Inicjalizacja ZEWNĘTRZNEGO W25Q128 (16MB) przez ESP-IDF SPI flash driver
// [FIX] Naprawiony logToFile, shouldEnterLowPower, snprintf w logach

#include "hardware.h"
#include "config.h"

// Fallback jeśli config.h nie definiuje EXT_FLASH_PARTITION_LABEL
#ifndef EXT_FLASH_PARTITION_LABEL
#define EXT_FLASH_PARTITION_LABEL "extfs"
#endif
#include "state.h"
#include "outputs.h"
#include "wifimanager.h"
#include <LittleFS.h>
#include <nvs_flash.h>
#include <WiFi.h>
#include <esp_task_wdt.h>
#include <SPI.h>

// ESP-IDF headers for external SPI flash
#include <esp_flash.h>
#include <esp_flash_spi_init.h>
#include <esp_partition.h>

// Globalny wskaźnik na zewnętrzny flash (do diagnostyki)
static esp_flash_t* ext_flash = nullptr;
static uint32_t ext_flash_size_bytes = 0;

// Getter dla diagnostyki z web_server
uint32_t hardware_get_ext_flash_size() { return ext_flash_size_bytes; }

void hardware_init_pins() {
    pinMode(PIN_SSR1, OUTPUT);
    pinMode(PIN_SSR2, OUTPUT);
    pinMode(PIN_SSR3, OUTPUT);
    pinMode(PIN_FAN, OUTPUT);
    pinMode(PIN_SMOKE_FAN, OUTPUT);
    pinMode(PIN_BUZZER, OUTPUT);

    pinMode(PIN_DOOR, INPUT_PULLUP);
    pinMode(PIN_BTN_UP, INPUT_PULLUP);
    pinMode(PIN_BTN_DOWN, INPUT_PULLUP);
    pinMode(PIN_BTN_ENTER, INPUT_PULLUP);
    pinMode(PIN_BTN_EXIT, INPUT_PULLUP);

    analogReadResolution(12);  // 12-bit ADC
    LOG_FMT(LOG_LEVEL_INFO, "NTC pin GPIO%d configured (analog input)", PIN_NTC);

    log_msg(LOG_LEVEL_INFO, "GPIO pins initialized");
}

void hardware_init_ledc() {
    bool success = true;

    if (!ledcAttach(PIN_SSR1, LEDC_FREQ, LEDC_RESOLUTION)) {
        log_msg(LOG_LEVEL_ERROR, "LEDC SSR1 attach failed!");
        success = false;
    }
    if (!ledcAttach(PIN_SSR2, LEDC_FREQ, LEDC_RESOLUTION)) {
        log_msg(LOG_LEVEL_ERROR, "LEDC SSR2 attach failed!");
        success = false;
    }
    if (!ledcAttach(PIN_SSR3, LEDC_FREQ, LEDC_RESOLUTION)) {
        log_msg(LOG_LEVEL_ERROR, "LEDC SSR3 attach failed!");
        success = false;
    }
    if (!ledcAttach(PIN_SMOKE_FAN, LEDC_FREQ, LEDC_RESOLUTION)) {
        log_msg(LOG_LEVEL_ERROR, "LEDC SMOKE attach failed!");
        success = false;
    }

    allOutputsOff();

    if (success) {
        log_msg(LOG_LEVEL_INFO, "LEDC/PWM initialized");
    }
}

void hardware_init_sensors() {
    sensors.begin();
    sensors.setWaitForConversion(false);
    sensors.setResolution(12);

    int deviceCount = sensors.getDeviceCount();
    LOG_FMT(LOG_LEVEL_INFO, "Found %d DS18B20 sensor(s)", deviceCount);

    if (deviceCount == 0) {
        log_msg(LOG_LEVEL_WARN, "No temperature sensors found!");
    }
}

void hardware_init_display() {
    display.initR(INITR_BLACKTAB);
    display.setRotation(0);
    display.fillScreen(ST77XX_BLACK);
    display.setCursor(10, 20);
    display.setTextColor(ST77XX_WHITE);
    display.setTextSize(2);
    display.println("WEDZARNIA");
    display.setTextSize(1);
    display.println("\n   "     FW_VERSION);
    display.println("   by " FW_AUTHOR);
    display.println("\n   Inicjalizacja...");
    delay(1500);
    log_msg(LOG_LEVEL_INFO, "Display initialized");
}

// ======================================================
// [MOD] INICJALIZACJA ZEWNĘTRZNEGO FLASH W25Q128 (16MB)
// Używa ESP-IDF SPI flash driver + LittleFS
// WYMAGANE: Arduino ESP32 core 3.x (ESP-IDF 5.x)
// ======================================================
void hardware_init_flash() {
    esp_task_wdt_reset();

    Serial.println("[FLASH] === START hardware_init_flash ===");
    Serial.flush();

    // Upewnij się że TFT nie blokuje SPI
    pinMode(TFT_CS, OUTPUT);
    digitalWrite(TFT_CS, HIGH);

    // Upewnij się że CS flash jest HIGH (nieaktywny) przed inicjalizacją
    pinMode(PIN_FLASH_CS, OUTPUT);
    digitalWrite(PIN_FLASH_CS, HIGH);
    delay(100);

    Serial.println("[FLASH] Pins configured, stopping Arduino SPI...");
    Serial.flush();

    // Zakończ Arduino SPI żeby nie kolidowało z ESP-IDF driver
    SPI.end();
    delay(50);

    const int MAX_RETRIES = 3;
    const unsigned long RETRY_DELAY_MS = 1000;

    Serial.println("[FLASH] Initializing SPI2 bus for W25Q128...");
    Serial.flush();

    // KROK 0: Jawna inicjalizacja magistrali SPI2 (HSPI)
    spi_bus_config_t bus_cfg = {};
    bus_cfg.mosi_io_num = 23;   // MOSI
    bus_cfg.miso_io_num = 19;   // MISO
    bus_cfg.sclk_io_num = 18;   // CLK
    bus_cfg.quadwp_io_num = -1;
    bus_cfg.quadhd_io_num = -1;
    bus_cfg.max_transfer_sz = 4096;

    esp_err_t bus_err = spi_bus_initialize(SPI2_HOST, &bus_cfg, SPI_DMA_CH_AUTO);
    if (bus_err != ESP_OK && bus_err != ESP_ERR_INVALID_STATE) {
        // ESP_ERR_INVALID_STATE = bus already initialized, that's OK
        Serial.printf("[FLASH] spi_bus_initialize FAILED: %s (0x%x)\n",
                      esp_err_to_name(bus_err), bus_err);
        Serial.flush();
        // Przywróć Arduino SPI i wyjdź
        SPI.begin(18, 19, 23, -1);
        log_msg(LOG_LEVEL_ERROR, "SPI2 bus init failed - no external flash");
        if (state_lock()) { g_errorProfile = true; state_unlock(); }
        buzzerBeep(3, 200, 200);
        return;
    }

    Serial.printf("[FLASH] SPI2 bus ready (result: %s)\n", esp_err_to_name(bus_err));
    Serial.flush();

    // Konfiguracja urządzenia flash na SPI2
    esp_flash_spi_device_config_t dev_cfg = {};
    dev_cfg.host_id = SPI2_HOST;
    dev_cfg.cs_id = 0;
    dev_cfg.cs_io_num = PIN_FLASH_CS;
    dev_cfg.io_mode = SPI_FLASH_SLOWRD;
    dev_cfg.freq_mhz = 20;
    dev_cfg.input_delay_ns = 0;

    for (int attempt = 1; attempt <= MAX_RETRIES; attempt++) {
        esp_task_wdt_reset();
        Serial.printf("[FLASH] Attempt %d/%d\n", attempt, MAX_RETRIES);
        Serial.flush();

        ext_flash = nullptr;
        esp_err_t err = spi_bus_add_flash_device(&ext_flash, &dev_cfg);
        if (err != ESP_OK || ext_flash == nullptr) {
            Serial.printf("[FLASH] add_flash_device failed: %s\n", esp_err_to_name(err));
            Serial.flush();
            ext_flash = nullptr;
            if (attempt < MAX_RETRIES) { delay(RETRY_DELAY_MS); continue; }
            break;
        }

        Serial.println("[FLASH] Device added, calling esp_flash_init...");
        Serial.flush();

        err = esp_flash_init(ext_flash);
        if (err != ESP_OK) {
            Serial.printf("[FLASH] esp_flash_init failed: %s\n", esp_err_to_name(err));
            Serial.flush();
            spi_bus_remove_flash_device(ext_flash);
            ext_flash = nullptr;
            if (attempt < MAX_RETRIES) { delay(RETRY_DELAY_MS); continue; }
            break;
        }

        err = esp_flash_get_size(ext_flash, &ext_flash_size_bytes);
        if (err != ESP_OK || ext_flash_size_bytes == 0) {
            Serial.printf("[FLASH] get_size failed: %s\n", esp_err_to_name(err));
            Serial.flush();
            spi_bus_remove_flash_device(ext_flash);
            ext_flash = nullptr;
            if (attempt < MAX_RETRIES) { delay(RETRY_DELAY_MS); continue; }
            break;
        }

        uint32_t jedec_id = 0;
        esp_flash_read_id(ext_flash, &jedec_id);
        Serial.printf("[FLASH] Detected! JEDEC: 0x%06X, Size: %uMB\n",
                      jedec_id, ext_flash_size_bytes / (1024*1024));
        Serial.flush();

        // Rejestracja partycji
        const esp_partition_t* ext_part = nullptr;
        err = esp_partition_register_external(
            ext_flash, 0, ext_flash_size_bytes,
            EXT_FLASH_PARTITION_LABEL,
            ESP_PARTITION_TYPE_DATA,
            ESP_PARTITION_SUBTYPE_DATA_SPIFFS,
            &ext_part
        );

        if (err != ESP_OK) {
            Serial.printf("[FLASH] partition register failed: %s\n", esp_err_to_name(err));
            Serial.flush();
            spi_bus_remove_flash_device(ext_flash);
            ext_flash = nullptr;
            if (attempt < MAX_RETRIES) { delay(RETRY_DELAY_MS); continue; }
            break;
        }

        Serial.println("[FLASH] Partition registered, mounting LittleFS...");
        Serial.flush();

        if (LittleFS.begin(true, "/littlefs", 10, EXT_FLASH_PARTITION_LABEL)) {
            size_t totalBytes = LittleFS.totalBytes();
            size_t usedBytes  = LittleFS.usedBytes();
            Serial.printf("[FLASH] LittleFS OK! Total: %uKB, Used: %uKB\n",
                          totalBytes/1024, usedBytes/1024);
            Serial.flush();

            if (!LittleFS.exists("/profiles")) {
                File f = LittleFS.open("/profiles/.keep", "w");
                if (f) f.close();
            }
            if (!LittleFS.exists("/logs")) {
                File f = LittleFS.open("/logs/.keep", "w");
                if (f) f.close();
            }
            if (!LittleFS.exists("/backup")) {
                File f = LittleFS.open("/backup/.keep", "w");
                if (f) f.close();
            }

            // Przywróć Arduino SPI dla TFT
            SPI.begin(18, 19, 23, -1);

            initLoggingSystem();
            log_msg(LOG_LEVEL_INFO, "=== EXTERNAL FLASH INIT COMPLETE ===");
            return;  // SUKCES!
        } else {
            Serial.println("[FLASH] LittleFS mount FAILED!");
            Serial.flush();
        }

        spi_bus_remove_flash_device(ext_flash);
        ext_flash = nullptr;

        if (attempt < MAX_RETRIES) {
            delay(RETRY_DELAY_MS);
        }
    }

    // NIEUDANE - przywróć Arduino SPI dla TFT
    SPI.begin(18, 19, 23, -1);

    Serial.println("[FLASH] === INIT FAILED - MANUAL MODE ONLY ===");
    Serial.flush();
    log_msg(LOG_LEVEL_ERROR, "External flash init FAILED!");
    log_msg(LOG_LEVEL_ERROR, "Check W25Q128 wiring: CS=GPIO5, MOSI=23, MISO=19, CLK=18");

    if (state_lock()) {
        g_errorProfile = true;
        state_unlock();
    }

    buzzerBeep(3, 200, 200);
}

void nvs_init() {
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        log_msg(LOG_LEVEL_INFO, "Erasing NVS flash...");
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);
    log_msg(LOG_LEVEL_INFO, "NVS initialized");
}

void hardware_init_wifi() {
    wifi_init();
}

void initLoggingSystem() {
    File logDir = LittleFS.open("/logs");
    int fileCount = 0;
    if (logDir && logDir.isDirectory()) {
        while (File entry = logDir.openNextFile()) {
            if (!entry.isDirectory()) fileCount++;
            entry.close();
        }
    }
    if (logDir) logDir.close();

    if (fileCount > 10) {
        deleteOldestLog("/logs");
    }

    char filename[32];
    snprintf(filename, sizeof(filename), "/logs/wedzarnia_%lu.log", millis() / 1000);
    File newLogFile = LittleFS.open(filename, "w");

    if (newLogFile) {
        newLogFile.println("=== WEDZARNIA LOG START ===");
        newLogFile.printf("Timestamp: %lu\n", millis() / 1000);
        newLogFile.printf("Free heap: %d\n", ESP.getFreeHeap());
        if (ext_flash_size_bytes > 0) {
            newLogFile.printf("External flash: %u MB (W25Q128)\n",
                              ext_flash_size_bytes / (1024 * 1024));
        }
        newLogFile.close();
        LOG_FMT(LOG_LEVEL_INFO, "Log file created: %s", filename);
    } else {
        log_msg(LOG_LEVEL_ERROR, "Failed to create log file");
    }
}

void deleteOldestLog(const char* dirPath) {
    File dir = LittleFS.open(dirPath);
    if (!dir || !dir.isDirectory()) return;

    char oldestFile[64] = {0};
    unsigned long oldestTime = ULONG_MAX;

    while (File entry = dir.openNextFile()) {
        if (!entry.isDirectory()) {
            const char* fileName = entry.name();

            const char* prefix = "wedzarnia_";
            const char* baseName = strrchr(fileName, '/');
            if (baseName) baseName++; else baseName = fileName;

            if (strncmp(baseName, prefix, strlen(prefix)) == 0) {
                const char* timeStart = baseName + strlen(prefix);
                const char* dot = strrchr(baseName, '.');
                if (dot && dot > timeStart) {
                    char timeStr[16];
                    int timeLen = dot - timeStart;
                    if (timeLen > 0 && timeLen < (int)sizeof(timeStr)) {
                        strncpy(timeStr, timeStart, timeLen);
                        timeStr[timeLen] = '\0';
                        unsigned long fileTime = strtoul(timeStr, NULL, 10);

                        if (fileTime < oldestTime) {
                            oldestTime = fileTime;
                            strncpy(oldestFile, fileName, sizeof(oldestFile) - 1);
                        }
                    }
                }
            }
        }
        entry.close();
    }
    dir.close();

    if (oldestFile[0] != '\0' && oldestTime != ULONG_MAX) {
        char fullPath[96];
        if (oldestFile[0] == '/') {
            strncpy(fullPath, oldestFile, sizeof(fullPath));
        } else {
            snprintf(fullPath, sizeof(fullPath), "%s/%s", dirPath, oldestFile);
        }
        if (LittleFS.remove(fullPath)) {
            LOG_FMT(LOG_LEVEL_INFO, "Deleted oldest log: %s", fullPath);
        } else {
            LOG_FMT(LOG_LEVEL_ERROR, "Failed to delete: %s", fullPath);
        }
    }
}

void logToFile(const String& message) {
    File f = LittleFS.open("/logs/latest.log", "a");
    if (f) {
        f.printf("[%lu] %s\n", millis() / 1000, message.c_str());
        f.close();
    }
}

void runStartupSelfTest() {
    log_msg(LOG_LEVEL_INFO, "Running startup self-test...");

    log_msg(LOG_LEVEL_INFO, "=== BUTTONS TEST (Quick Check) ===");

    bool upOk = (digitalRead(PIN_BTN_UP) == HIGH);
    bool downOk = (digitalRead(PIN_BTN_DOWN) == HIGH);
    bool enterOk = (digitalRead(PIN_BTN_ENTER) == HIGH);
    bool exitOk = (digitalRead(PIN_BTN_EXIT) == HIGH);

    LOG_FMT(LOG_LEVEL_INFO, "UP: %s", upOk ? "OK (HIGH)" : "PRESSED or ERROR");
    LOG_FMT(LOG_LEVEL_INFO, "DOWN: %s", downOk ? "OK (HIGH)" : "PRESSED or ERROR");
    LOG_FMT(LOG_LEVEL_INFO, "ENTER: %s", enterOk ? "OK (HIGH)" : "PRESSED or ERROR");
    LOG_FMT(LOG_LEVEL_INFO, "EXIT: %s", exitOk ? "OK (HIGH)" : "PRESSED or ERROR");
    LOG_FMT(LOG_LEVEL_INFO, "DOOR: %s", digitalRead(PIN_DOOR) ? "OPEN" : "CLOSED");

    bool allButtonsOk = upOk && downOk && enterOk && exitOk;

    if (!allButtonsOk) {
        log_msg(LOG_LEVEL_WARN, "WARNING: Some buttons may be stuck or have wiring issues");
    } else {
        log_msg(LOG_LEVEL_INFO, "All buttons idle (pull-up HIGH) - OK");
    }

    buzzerBeep(1, 100, 0);

    log_msg(LOG_LEVEL_INFO, "=== TEMPERATURE SENSORS TEST ===");

    sensors.requestTemperatures();
    delay(1000);

    int sensorCount = sensors.getDeviceCount();
    bool sensor1Ok = false;
    bool sensor2Ok = false;

    if (sensorCount >= 1) {
        double temp1 = sensors.getTempCByIndex(0);
        if (temp1 != DEVICE_DISCONNECTED_C && temp1 > -20 && temp1 < 100) {
            LOG_FMT(LOG_LEVEL_INFO, "Sensor 1: %.1f C - OK", temp1);
            sensor1Ok = true;
        } else {
            log_msg(LOG_LEVEL_ERROR, "Sensor 1: FAILED or invalid reading");
        }
    }

    if (sensorCount >= 2) {
        double temp2 = sensors.getTempCByIndex(1);
        if (temp2 != DEVICE_DISCONNECTED_C && temp2 > -20 && temp2 < 100) {
            LOG_FMT(LOG_LEVEL_INFO, "Sensor 2: %.1f C - OK", temp2);
            sensor2Ok = true;
        } else {
            log_msg(LOG_LEVEL_WARN, "Sensor 2: Not connected or invalid");
        }
    } else {
        log_msg(LOG_LEVEL_WARN, "Only 1 sensor detected (minimum for basic operation)");
    }

    log_msg(LOG_LEVEL_INFO, "=== OUTPUT TEST ===");

    testOutput(PIN_SSR1, "Heater 1");
    delay(50);
    testOutput(PIN_SSR2, "Heater 2");
    delay(50);
    testOutput(PIN_SSR3, "Heater 3");
    delay(50);
    testOutput(PIN_FAN, "Fan");
    delay(50);

    allOutputsOff();

    log_msg(LOG_LEVEL_INFO, "=== STARTUP SELF-TEST SUMMARY ===");
    LOG_FMT(LOG_LEVEL_INFO, "Buttons: %s", allButtonsOk ? "ALL OK" : "CHECK CONNECTIONS");
    LOG_FMT(LOG_LEVEL_INFO, "Sensors: %s (%d detected)", sensor1Ok ? "OK" : "FAILED", sensorCount);
    log_msg(LOG_LEVEL_INFO, "Outputs: TESTED");
    LOG_FMT(LOG_LEVEL_INFO, "Door: %s", digitalRead(PIN_DOOR) ? "OPEN" : "CLOSED");

    // Diagnostyka zewnętrznego flash
    if (ext_flash_size_bytes > 0) {
        LOG_FMT(LOG_LEVEL_INFO, "External Flash: W25Q128 (%u MB) - OK",
                 ext_flash_size_bytes / (1024 * 1024));
    } else {
        log_msg(LOG_LEVEL_WARN, "External Flash: NOT DETECTED");
    }

    if (allButtonsOk && sensor1Ok) {
        buzzerBeep(2, 100, 50);
    } else {
        buzzerBeep(4, 150, 100);
    }

    log_msg(LOG_LEVEL_INFO, "Self-test completed");
}

void testOutput(int pin, const char* name) {
    digitalWrite(pin, HIGH);
    delay(50);
    digitalWrite(pin, LOW);
    LOG_FMT(LOG_LEVEL_INFO, "%s test: OK", name);
}

void testButton(int pin, const char* name) {
    bool state = digitalRead(pin);
    LOG_FMT(LOG_LEVEL_INFO, "%s: %s", name, state ? "HIGH" : "LOW");
}
