// web_server_files.h - [NEW v4.0] Deklaracja funkcji rejestracji tras file managera
#pragma once

// Rejestruje wszystkie trasy /files i /files/api/* w serwerze HTTP
// Wywołać z web_server_init() PO zarejestrowaniu reszty tras
void registerFileManagerRoutes();
