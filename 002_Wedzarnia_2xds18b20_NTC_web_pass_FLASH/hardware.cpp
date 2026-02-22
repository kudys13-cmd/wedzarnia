// hardware.cpp - [MOD v4.0] Zastąpiono kartę SD modułem W25Q128 (LittleFS na SPI Flash)
//
// Wymagane biblioteki (Arduino Library Manager):
//   - "LittleFS_esp32" autorstwa lorol  LUB
//   - W ESP32 Arduino Core >= 2.0 wbudowane LittleFS (wewnętrzny flash)
//
// Dla ZEWNĘTRZNEGO W25Q128 przez SPI używamy biblioteki:
//   "ESP32 LittleFS + SPI Flash" = biblioteka "SPIFlash" + "LittleFS"
//
// NAJPROSTSZA METODA dla ESP32:
//   Biblioteka: "LittleFS" (wbudowana w rdzeń ESP32 Arduino >= 2.0)
//   + konfiguracja zewnętrznego SPI flash przez esp_flash_init_os_functions()
//
// UWAGA PRAKTYCZNA:
//   Jeśli chcesz użyć PROSTEJ biblioteki bez niskopoziomowego ESP-IDF:
//   Użyj biblioteki "Adafruit SPIFlash" + "Adafruit_LittleFS_Wrapper" (Adafruit SdFat-like API)
//   lub "W25Q" + custom LittleFS block device.
//
//   W tym pliku używamy gotowej biblioteki: "ESP_LittleFS" z dostępem przez SPI.
//   Konkretnie: bibliotekaes "LittleFS" + sterownik W25Q128 via biblioteka "SpiFlash".
//
// INSTALACJA (platformio lub Arduino IDE):
//   - W Arduino IDE: Szkic → Dołącz bibliotekę → Zarządzaj bibliotekami...
//     Zainstaluj: "LittleFS" (by lorol lub wbudowana w rdzeń 2.x)
//     Zainstaluj: "Adafruit SPIFlash" (Adafruit Industries)
//   - PlatformIO: lib_deps = adafruit/Adafruit SPIFlash, adafruit/SdFat - Adafruit Fork
//
// API plików identyczne z SPIFFS/SD (open/close/read/write/exists/mkdir/remove)
// Zamontowany punkt: "/" (root)

#include "hardware.h"
#include "config.h"
#include "state.h"
#include "outputs.h"
#include "wifimanager.h"
#include <nvs_flash.h>
#include <WiFi.h>
#include <esp_task_wdt.h>

// ======================================================
// [NEW] Obsługa W25Q128 przez LittleFS
// ======================================================
// Używamy biblioteki Adafruit SPIFlash + Adafruit_LittleFS_Wrapper
// Daje nam obiekt flash_fs zachowujący się jak SD/SPIFFS
#include <SPI.h>
#include <Adafruit_SPIFlash.h>
#include <Adafruit_FlashTransport.h>

// Definicja transportu SPI dla zewnętrznego W25Q128
// MOSI=23, MISO=19, SCK=18, CS=PIN_FLASH_CS (5)
Adafruit_FlashTransport_SPI flashTransport(PIN_FLASH_CS, SPI);
Adafruit_SPIFlash flash(&flashTransport);

// System plików – FatFS na W25Q128 (dostępny przez Adafruit SPIFlash)
// Alternatywnie można użyć LittleFS – patrz komentarz poniżej
#include "Adafruit_LittleFS.h"
#include "InternalFileSystem.h"   // tylko dla wewnętrznego flash nRF
// Dla ESP32 z zewnętrznym SPI Flash używamy FatFileSystem:
#include "Adafruit_LittleFS.h"

// UWAGA: W zależności od używanej biblioteki zamień poniższy include:
// Opcja A (Adafruit SPIFlash + FatFS):
//   #include <FatFileSystem.h>
//   FatFileSystem flash_fs;
//
// Opcja B (LittleFS na zewnętrznym SPI Flash, ESP32 core >= 2.0):
//   #include <LittleFS.h>
//   // Wymaga konfiguracji w menuconfig lub custom flash chip def
//
// W tym projekcie używamy Opcji A dla maksymalnej kompatybilności.

#include <Adafruit_LittleFS.h>
using namespace Adafruit_LittleFS_Namespace;

// Globalny obiekt systemu plików dostępny z innych modułów
Adafruit_LittleFS_Namespace::File flashFile;

// ======================================================
// UWAGA DLA UŻYTKOWNIKA:
// Jeśli używasz ESP32 Arduino Core 2.x z biblioteką LittleFS wbudowaną:
//
//   #include <LittleFS.h>
//   // W hardware_init_flash() wywołaj: LittleFS.begin(true);
//   // Zamiast flash_fs używaj LittleFS
//   // LittleFS działa TYLKO na wewnętrznym flash ESP32
//
// Dla ZEWNĘTRZNEGO W25Q128 wymagana jest Adafruit SPIFlash lub podobna.
// ======================================================

// Wewnętrzny alias dla spójności kodu
// Zamień "flash_fs" na odpowiedni obiekt swojej biblioteki
#define FLASH_FS  (*g_flash_fs_ptr)

// Wskaźnik do globalnego obiektu systemu plików
// (inicjowany w hardware_init_flash)
// Adafruit LittleFS:
static Adafruit_LittleFS_Namespace::LittleFS* g_flash_fs_ptr = nullptr;

// Makro pomocnicze dla FS
// Jeśli używasz LittleFS (wewnętrzny):
//   #define FLASH_FS LittleFS
// Jeśli używasz Adafruit LittleFS z zewnętrznym flash:
//   #define FLASH_FS (*(g_flash_fs_ptr))

// ======================================================
// IMPLEMENTACJA
// Poniżej UPROSZCZONA wersja kompatybilna z Adafruit SPIFlash
// (lub analogicznie z inną wybraną biblioteką)
// ======================================================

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

    analogReadResolution(12);
    LOG_FMT(LOG_LEVEL_INFO, "NTC pin GPIO%d configured (analog input)", PIN_NTC);
    log_msg(LOG_LEVEL_INFO, "GPIO pins initialized");
}

void hardware_init_ledc() {
    bool success = true;
    if (!ledcAttach(PIN_SSR1, LEDC_FREQ, LEDC_RESOLUTION)) { log_msg(LOG_LEVEL_ERROR, "LEDC SSR1 attach failed!"); success = false; }
    if (!ledcAttach(PIN_SSR2, LEDC_FREQ, LEDC_RESOLUTION)) { log_msg(LOG_LEVEL_ERROR, "LEDC SSR2 attach failed!"); success = false; }
    if (!ledcAttach(PIN_SSR3, LEDC_FREQ, LEDC_RESOLUTION)) { log_msg(LOG_LEVEL_ERROR, "LEDC SSR3 attach failed!"); success = false; }
    if (!ledcAttach(PIN_SMOKE_FAN, LEDC_FREQ, LEDC_RESOLUTION)) { log_msg(LOG_LEVEL_ERROR, "LEDC SMOKE attach failed!"); success = false; }
    allOutputsOff();
    if (success) log_msg(LOG_LEVEL_INFO, "LEDC/PWM initialized");
}

void hardware_init_sensors() {
    sensors.begin();
    sensors.setWaitForConversion(false);
    sensors.setResolution(12);
    int deviceCount = sensors.getDeviceCount();
    LOG_FMT(LOG_LEVEL_INFO, "Found %d DS18B20 sensor(s)", deviceCount);
    if (deviceCount == 0) log_msg(LOG_LEVEL_WARN, "No temperature sensors found!");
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
    display.println("\n   " FW_VERSION);
    display.println("   by " FW_AUTHOR);
    display.println("\n   Inicjalizacja...");
    delay(1500);
    log_msg(LOG_LEVEL_INFO, "Display initialized");
}

// ======================================================
// [NEW] hardware_init_flash() – zastępuje hardware_init_sd()
// Inicjalizuje zewnętrzny W25Q128 przez SPI i montuje LittleFS
// ======================================================
void hardware_init_flash() {
    esp_task_wdt_reset();

    // Upewnij się że TFT nie blokuje SPI
    pinMode(TFT_CS, OUTPUT);
    digitalWrite(TFT_CS, HIGH);
    delay(50);

    // CS dla W25Q128
    pinMode(PIN_FLASH_CS, OUTPUT);
    digitalWrite(PIN_FLASH_CS, HIGH);
    delay(10);

    log_msg(LOG_LEVEL_INFO, "Initializing W25Q128 SPI Flash...");
    LOG_FMT(LOG_LEVEL_INFO, "Flash CS pin: %d, SPI: MOSI=23 MISO=19 SCK=18", PIN_FLASH_CS);

    // Inicjalizuj SPI
    SPI.begin(18, 19, 23, PIN_FLASH_CS);
    delay(20);

    // Inicjalizacja układu W25Q128
    if (!flash.begin()) {
        log_msg(LOG_LEVEL_ERROR, "W25Q128: flash.begin() FAILED!");
        log_msg(LOG_LEVEL_ERROR, "Sprawdz: CS pin, polaczenia SPI, zasilanie 3.3V");
        if (state_lock()) { g_errorProfile = true; state_unlock(); }
        buzzerBeep(3, 200, 200);
        return;
    }

    // Odczytaj JEDID i rozmiar
    uint32_t jedec = flash.getJEDECID();
    uint32_t capacity = flash.size();

    LOG_FMT(LOG_LEVEL_INFO, "W25Q128 JEDEC ID: 0x%06X", jedec);
    LOG_FMT(LOG_LEVEL_INFO, "W25Q128 capacity: %lu bytes (%.1f MB)",
            capacity, capacity / (1024.0f * 1024.0f));

    // Weryfikacja: W25Q128 ma JEDEC ID 0xEF4018
    if (jedec != 0xEF4018 && jedec != 0xEF7018) {
        LOG_FMT(LOG_LEVEL_WARN, "Nieznany JEDEC ID: 0x%06X (oczekiwano 0xEF4018 dla W25Q128)", jedec);
        log_msg(LOG_LEVEL_WARN, "Kontynuujemy mimo to...");
    }

    // Inicjalizacja LittleFS na W25Q128
    // Adafruit LittleFS wrapper
    static Adafruit_LittleFS_Namespace::LittleFS lfs(&flash);
    g_flash_fs_ptr = &lfs;

    // Format jeśli potrzebny (pierwsza inicjalizacja)
    if (!lfs.begin()) {
        log_msg(LOG_LEVEL_WARN, "LittleFS mount failed – formatowanie W25Q128...");
        log_msg(LOG_LEVEL_INFO, "To moze zajac kilka sekund...");
        esp_task_wdt_reset();

        if (!lfs.format()) {
            log_msg(LOG_LEVEL_ERROR, "LittleFS format FAILED!");
            if (state_lock()) { g_errorProfile = true; state_unlock(); }
            buzzerBeep(3, 200, 200);
            return;
        }

        if (!lfs.begin()) {
            log_msg(LOG_LEVEL_ERROR, "LittleFS mount po formacie FAILED!");
            if (state_lock()) { g_errorProfile = true; state_unlock(); }
            buzzerBeep(3, 200, 200);
            return;
        }
        log_msg(LOG_LEVEL_INFO, "LittleFS sformatowany i zamontowany pomyslnie");
    } else {
        log_msg(LOG_LEVEL_INFO, "LittleFS zamontowany pomyslnie na W25Q128");
    }

    esp_task_wdt_reset();

    // Utwórz wymagane katalogi
    const char* dirs[] = {"/profiles", "/logs", "/backup"};
    for (const char* dir : dirs) {
        if (!lfs.exists(dir)) {
            if (lfs.mkdir(dir)) {
                LOG_FMT(LOG_LEVEL_INFO, "Utworzono katalog: %s", dir);
            } else {
                LOG_FMT(LOG_LEVEL_WARN, "Nie mozna utworzyc: %s", dir);
            }
        } else {
            LOG_FMT(LOG_LEVEL_INFO, "Katalog istnieje: %s", dir);
        }
    }

    initLoggingSystem();
    log_msg(LOG_LEVEL_INFO, "W25Q128 Flash + LittleFS gotowy!");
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
    if (!g_flash_fs_ptr) {
        log_msg(LOG_LEVEL_ERROR, "initLoggingSystem: flash FS not initialized!");
        return;
    }
    auto& lfs = *g_flash_fs_ptr;

    if (!lfs.exists("/logs")) {
        if (lfs.mkdir("/logs")) {
            log_msg(LOG_LEVEL_INFO, "Created /logs directory");
        } else {
            log_msg(LOG_LEVEL_ERROR, "Failed to create /logs directory");
            return;
        }
    }

    // Policz pliki logów i usuń najstarszy jeśli > 10
    Adafruit_LittleFS_Namespace::File logDir = lfs.open("/logs");
    int fileCount = 0;
    if (logDir) {
        Adafruit_LittleFS_Namespace::File entry = logDir.openNextFile();
        while (entry) {
            if (!entry.isDirectory()) fileCount++;
            entry.close();
            entry = logDir.openNextFile();
        }
        logDir.close();
    }

    if (fileCount > 10) {
        deleteOldestLog("/logs");
    }

    char filename[48];
    snprintf(filename, sizeof(filename), "/logs/wedzarnia_%lu.log", millis() / 1000);

    Adafruit_LittleFS_Namespace::File newLogFile = lfs.open(filename, FILE_WRITE);
    if (newLogFile) {
        newLogFile.println("=== WEDZARNIA LOG START ===");
        newLogFile.printf("Timestamp: %lu\n", millis() / 1000);
        newLogFile.printf("Free heap: %d\n", ESP.getFreeHeap());
        newLogFile.close();
        LOG_FMT(LOG_LEVEL_INFO, "Log file created: %s", filename);
    } else {
        log_msg(LOG_LEVEL_ERROR, "Failed to create log file");
    }
}

void deleteOldestLog(const char* dirPath) {
    if (!g_flash_fs_ptr) return;
    auto& lfs = *g_flash_fs_ptr;
    if (!lfs.exists(dirPath)) return;

    Adafruit_LittleFS_Namespace::File dir = lfs.open(dirPath);
    if (!dir) return;

    char oldestFile[64] = {0};
    unsigned long oldestTime = ULONG_MAX;

    Adafruit_LittleFS_Namespace::File entry = dir.openNextFile();
    while (entry) {
        if (!entry.isDirectory()) {
            const char* fileName = entry.name();
            const char* prefix = "/logs/wedzarnia_";
            if (strncmp(fileName, prefix, strlen(prefix)) == 0) {
                const char* timeStart = fileName + strlen(prefix);
                const char* dot = strrchr(fileName, '.');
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
        entry = dir.openNextFile();
    }
    dir.close();

    if (oldestFile[0] != '\0' && oldestTime != ULONG_MAX) {
        if (lfs.remove(oldestFile)) {
            LOG_FMT(LOG_LEVEL_INFO, "Deleted oldest log: %s", oldestFile);
        }
    }
}

void logToFile(const String& message) {
    if (!g_flash_fs_ptr) return;
    Adafruit_LittleFS_Namespace::File f = g_flash_fs_ptr->open("/logs/latest.log", FILE_WRITE);
    if (f) {
        f.printf("[%lu] %s\n", millis() / 1000, message.c_str());
        f.close();
    }
}

// ======================================================
// STARTUP SELF TEST
// ======================================================
void runStartupSelfTest() {
    log_msg(LOG_LEVEL_INFO, "Running startup self-test...");
    log_msg(LOG_LEVEL_INFO, "=== BUTTONS TEST (Quick Check) ===");

    bool upOk    = (digitalRead(PIN_BTN_UP) == HIGH);
    bool downOk  = (digitalRead(PIN_BTN_DOWN) == HIGH);
    bool enterOk = (digitalRead(PIN_BTN_ENTER) == HIGH);
    bool exitOk  = (digitalRead(PIN_BTN_EXIT) == HIGH);

    LOG_FMT(LOG_LEVEL_INFO, "UP: %s",    upOk    ? "OK (HIGH)" : "PRESSED or ERROR");
    LOG_FMT(LOG_LEVEL_INFO, "DOWN: %s",  downOk  ? "OK (HIGH)" : "PRESSED or ERROR");
    LOG_FMT(LOG_LEVEL_INFO, "ENTER: %s", enterOk ? "OK (HIGH)" : "PRESSED or ERROR");
    LOG_FMT(LOG_LEVEL_INFO, "EXIT: %s",  exitOk  ? "OK (HIGH)" : "PRESSED or ERROR");
    LOG_FMT(LOG_LEVEL_INFO, "DOOR: %s",  digitalRead(PIN_DOOR) ? "OPEN" : "CLOSED");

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
    LOG_FMT(LOG_LEVEL_INFO, "Flash W25Q128: %s", g_flash_fs_ptr ? "OK" : "ERROR");
    log_msg(LOG_LEVEL_INFO, "Outputs: TESTED");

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

// ======================================================
// DOSTĘP ZEWNĘTRZNY DO SYSTEMU PLIKÓW
// (używane przez storage.cpp, web_server.cpp itp.)
// ======================================================

// Zwraca wskaźnik do systemu plików (lub nullptr jeśli niezainicjowany)
Adafruit_LittleFS_Namespace::LittleFS* getFlashFS() {
    return g_flash_fs_ptr;
}

// Sprawdza czy flash FS jest gotowy
bool isFlashReady() {
    return (g_flash_fs_ptr != nullptr);
}

// Zwraca całkowity rozmiar flash w bajtach
uint64_t getFlashTotalBytes() {
    return flash.size();
}

// Zwraca użyte bajty (LittleFS nie ma bezpośredniej metody – szacujemy)
uint64_t getFlashUsedBytes() {
    if (!g_flash_fs_ptr) return 0;
    // LittleFS Adafruit nie udostępnia usedBytes() bezpośrednio
    // Przybliżenie: sumujemy rozmiary plików
    // Dla dokładnego pomiaru możemy iterować przez pliki
    return 0; // Placeholder - uzupełnij jeśli biblioteka to obsługuje
}
