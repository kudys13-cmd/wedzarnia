// storage.h - [MOD v4.0] Obsługa LittleFS na W25Q128 zamiast karty SD
#pragma once
#include <Arduino.h>

// Podstawowe funkcje
const char* storage_get_profile_path();
const char* storage_get_wifi_ssid();
const char* storage_get_wifi_pass();
bool storage_load_profile();
void storage_load_config_nvs();
void storage_save_wifi_nvs(const char* ssid, const char* pass);
void storage_save_profile_path_nvs(const char* path);
void storage_save_manual_settings_nvs();
String storage_list_profiles_json();
bool storage_reinit_flash();               // [MOD] było: storage_reinit_sd()
String storage_get_profile_as_json(const char* profileName);

// Funkcje GitHub
String storage_list_github_profiles_json();
bool storage_load_github_profile(const char* profileName);

// Funkcje backup
void storage_backup_config();
bool storage_restore_backup(const char* backupPath);
String storage_list_backups_json();
void cleanupOldBackups();

// ======================================================
// Autoryzacja – dane logowania w NVS
// ======================================================
const char* storage_get_auth_user();
const char* storage_get_auth_pass();
void storage_save_auth_nvs(const char* user, const char* pass);
void storage_reset_auth_nvs();

// ======================================================
// [NEW] Zarządzanie plikami na W25Q128
// ======================================================
// Listuje zawartość katalogu jako JSON: [{name, size, isDir}]
String storage_list_dir_json(const char* dirPath);

// Odczytuje zawartość pliku tekstowego (do edycji przez www)
String storage_read_file(const char* path);

// Zapisuje/nadpisuje plik tekstowy
bool storage_write_file(const char* path, const String& content);

// Usuwa plik lub pusty katalog
bool storage_delete_file(const char* path);

// Tworzy katalog
bool storage_mkdir(const char* path);

// Zmienia nazwę/przenosi plik
bool storage_rename_file(const char* oldPath, const char* newPath);

// Sprawdza czy ścieżka istnieje
bool storage_file_exists(const char* path);

// Zwraca rozmiar pliku w bajtach (-1 jeśli nie istnieje)
int32_t storage_file_size(const char* path);

// Kopiuje plik
bool storage_copy_file(const char* src, const char* dst);
