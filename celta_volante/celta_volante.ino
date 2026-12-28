/*
 * Auto Hub Volante - ESP32 (WROOM-32)  (antes "Celta Volante")
 *
 * VERSION: ver FIRMWARE_VERSION abajo. Subirla en cada cambio y anotarla en
 * el historial de esp32/README.md. Se ve en el Monitor serie al arrancar y
 * en el celular (Celta Hub > ⚙ > Volante ESP32).
 *
 * Lee los comandos del volante Chevrolet (Onix / Tracker) y los manda por
 * Bluetooth (BLE) a Auto Hub, que ejecuta la accion configurada en el
 * celular (Volante > perfiles).
 *
 * COMANDOS DEL VOLANTE (desde 1.5.0): cada lado es una "escalera de
 * resistencias": un solo cable de senal y cada tecla da otra resistencia.
 *   Izquierdo (conector blanco): GRIS -> GPIO 34, NEGRO -> GND,
 *     4,7 kOhm entre GPIO 34 y 3,3 V, 100 nF entre GPIO 34 y GND.
 *     Reposo 8,78k | RES+ 5,38k (1) | SET- 3,64k (2) | Crucero 2,59k (3) | Cancelar 1,40k (4)
 *   Derecho (conector negro): VIOLETA -> GPIO 35, NEGRO -> GND,
 *     2,2 kOhm entre GPIO 35 y 3,3 V, 100 nF entre GPIO 35 y GND.
 *     Reposo abierto | Vol+ 0,31k (5) | Vol- 0,63k (6) | SRC arriba 1,01k (7)
 *     | SRC abajo 1,50k (8) | SRC apretado 2,31k (9) | Telefono 3,82k (10) | Silencio 8,88k (11)
 *   Luz de las teclas: VERDE (+) y MARRON (-), no pasa por el ESP32.
 *   Una lectura cuenta solo si queda a +-12 % del valor de la tecla y estable
 *   30 ms: los valores intermedios (tecla apretada a medias) se ignoran.
 *
 * APP VEHICULO (desde 1.6.0; los botones digitales de la etapa 1 ya no estan,
 * esos pines ahora se usan para el auto):
 *   Entradas por modulo PC817 (12 V del auto -> salida a GND = activa en LOW):
 *     D16 posicion, D17 bajas, D18 altas, D19 giro izq, D21 giro der,
 *     D22 marcha atras, D23 contacto.
 *   Entradas que el auto pone a masa (diodo 1N5819 + 10 kOhm a 3,3 V, activa en LOW):
 *     D27 puerta del conductor (tambien despierta al ESP32), D14 freno de mano, D13 baul.
 *   D33 bateria: divisor 100 kOhm / 22 kOhm (12 V -> ~2,2 V).
 *   Salidas:
 *     D25 luz del panel y aire (PWM): BC547 -> IRF9540N del lado de +12 V.
 *     D26 luz de las teclas del volante (PWM): IRLZ44N del lado de masa.
 *     D32 rele de seguridad HK19F: SIN energia sus contactos NC puentean los
 *       MOSFET (luces al 100 %, como de fabrica). El ESP32 lo energiza solo
 *       cuando regula la intensidad; si se apaga o falla, vuelve a fabrica.
 *     D4  rele de la pantalla (sistema CarPlay) por Q5.
 *   Pantalla: se enciende al abrir la puerta del conductor o con el contacto.
 *   Con el contacto apagado y la puerta cerrada se apaga a los `off` segundos;
 *   si se abrio la puerta y no se da contacto, a los `noign` segundos. Al
 *   apagarla, el ESP32 pasa a bajo consumo y despierta al abrir la puerta.
 *   Mensaje de estado (caracteristica de botones, tipo 5):
 *     [bits 0-7, 5, bits 8-15, bateria en decimas de volt]
 *     bits: 0 posicion, 1 bajas, 2 altas, 3 giro izq, 4 giro der, 5 marcha
 *     atras, 6 freno de mano, 7 puerta del conductor, 8 baul, 9 contacto.
 *   Configuracion desde Auto Hub (caracteristica VEHICLE, texto):
 *     "CFG p=60 ps=1 w=35 ws=0 night=0 off=30 noign=180 lowv=0"
 *     p/w = intensidad del panel / teclas (5-100 %), ps/ws = estilo (0 fijo,
 *     1 automatico dia/noche, 2 encendido suave, 3 bienvenida), night = de
 *     noche, off / noign = segundos, lowv = bateria minima (0 = sin funcion).
 *     Desde 1.7.0 tambien: al = alarma conectada (0 / 1), ld / la = segundos de
 *     luces de posicion al desarmar / al armar (0 = no encender).
 *   Bajo consumo (desde 1.7.0): solo si alguna vez se vieron el contacto (D23)
 *   y la puerta (D27). Sin esos cables el ESP32 queda siempre despierto, para
 *   que las teclas del volante no dejen de andar. Desde 1.7.1, con la alarma
 *   activada y sin esos cables, duerme solo mientras esta armada.
 *
 * ALARMA KUBE (desde 1.7.0; apagada hasta activarla en Auto Hub):
 *   Entradas por H11L1 con 10 kOhm a 3,3 V (activas en LOW):
 *     D39 Naranja (en LOW todo el tiempo que esta armada; despierta al ESP32),
 *     D36 Verde (pulso: cierra los seguros), D5 Azul (pulso: abre los seguros).
 *   Salida: D12 -> ULN2003 -> rele de las luces de posicion.
 *   Al desarmar enciende las luces `ld` segundos (o hasta dar contacto) y al
 *   armar `la` segundos. La tecla de seguros NO modifica las luces. El ESP32
 *   solo LEE los seguros: no los acciona ni los bloquea.
 *   Bits del estado: 10 alarma conectada, 11 armada, 12 seguros cerrados,
 *   13 el dato de los seguros es conocido.
 *
 * Toque o mantener: si se suelta antes de 0,6 s se manda "toque" al soltar;
 * si se mantiene 0,6 s se manda "mantener" en ese momento (sin esperar a
 * soltar). Cada uno hace su propia accion en Auto Hub. Volumen + y - siguen
 * mandando "repetir" cada 0,2 s mientras se mantienen.
 *
 * Mensaje (caracteristica de botones): [numero, tipo]. Tipo 1 = toque,
 * 2 = mantener, 3 = repetir (mantenido), 4 = aviso del comando (numero 1 =
 * izquierdo desconectado, 2 = izquierdo conectado de nuevo).
 *
 * LED azul de la placa (GPIO 2): parpadea lento = esperando a Celta Hub,
 * fijo = conectado, apagado un instante = boton enviado, parpadeo rapido =
 * actualizando.
 *
 * ACTUALIZACION POR BLUETOOTH (desde 1.3.0): Celta Hub manda el programa
 * nuevo (.bin) y el ESP32 lo graba en el otro espacio de memoria; si llega
 * completo y su huella SHA-256 coincide, se reinicia con el nuevo. Si algo
 * falla (se corta, se apaga), sigue con el actual. Para que haya lugar,
 * cargar UNA VEZ por cable con Herramientas > Partition Scheme >
 * "Minimal SPIFFS (1.9MB APP with OTA/190KB SPIFFS)".
 *   Control (escribir texto / notifica respuesta):
 *     "BEGIN <bytes> <sha256 hex>" -> "OK" | "ERR ..."
 *     "END"                        -> "DONE" (y se reinicia) | "ERR ..."
 *     "ABORT"                      -> "ABORTED"
 *   Datos: pedazos del .bin, en orden (escritura con respuesta).
 *
 * Usa la libreria BLE que ya viene con el paquete de placas ESP32 de
 * Arduino (no hay que instalar nada mas).
 */

#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLE2902.h>
#include <Update.h>
#include <Preferences.h>
#include "mbedtls/sha256.h"
#include "esp_sleep.h"
#include "driver/rtc_io.h"

// Mismos UUID que en Celta Hub (WheelBle.kt). No cambiarlos.
#define SERVICE_UUID "c3a1e8b0-4f2d-4c6a-9b1e-7d5f0a1c2e30"
#define BUTTON_UUID  "c3a1e8b1-4f2d-4c6a-9b1e-7d5f0a1c2e30"
#define VERSION_UUID "c3a1e8b2-4f2d-4c6a-9b1e-7d5f0a1c2e30"  // version del programa (texto, solo lectura)

// Version de este programa (Celta Hub la lee y avisa si hay una mas nueva).
#define OTA_CONTROL_UUID "c3a1e8b3-4f2d-4c6a-9b1e-7d5f0a1c2e30"  // actualizacion: ordenes y respuestas
#define OTA_DATA_UUID    "c3a1e8b4-4f2d-4c6a-9b1e-7d5f0a1c2e30"  // actualizacion: el programa en pedazos

#define VEHICLE_UUID "c3a1e8b5-4f2d-4c6a-9b1e-7d5f0a1c2e30"  // app Vehiculo: configuracion (texto, escritura)

#define FIRMWARE_VERSION "1.7.1"

const int LED_PIN = 2;
const unsigned long LONG_PRESS_MS = 600;  // mantener apretado este tiempo = "mantener"

// Tipo de pulsacion que se manda (segundo byte del mensaje).
const uint8_t PRESS_TAP = 1;
const uint8_t PRESS_HOLD = 2;
const uint8_t PRESS_REPEAT = 3;
const uint8_t PAD_STATUS = 4;
const uint8_t VEHICLE_STATE = 5;

// ---- Comandos del volante (escaleras de resistencias) ----

struct LadderKey {
  float ohms;      // resistencia medida de la tecla
  uint8_t number;  // boton que se manda a Auto Hub
};

struct Ladder {
  const char* name;
  int pin;
  float pullUp;          // resistencia entre el pin y 3,3 V
  float restOhms;        // reposo (0 = abierto)
  const LadderKey* keys;
  int keyCount;
  // Estado (rebote, toque / mantener / repetir).
  uint8_t candidate;
  unsigned long candidateSince;
  uint8_t stable;
  unsigned long pressedAt;
  bool holdSent;
  unsigned long lastRepeat;
  bool open;
  unsigned long openSince;
  bool reportedOpen;
};

const LadderKey LEFT_KEYS[] = {{5380, 1}, {3641, 2}, {2594, 3}, {1397, 4}};
const LadderKey RIGHT_KEYS[] = {{310, 5}, {631, 6}, {1006, 7}, {1503, 8}, {2310, 9}, {3820, 10}, {8880, 11}};

Ladder ladders[] = {
  {"izquierdo", 34, 4700, 8780, LEFT_KEYS, 4},
  {"derecho", 35, 2200, 0, RIGHT_KEYS, 7},
};
const int LADDER_COUNT = sizeof(ladders) / sizeof(ladders[0]);

const float KEY_TOLERANCE = 0.12;            // +-12 % del valor de la tecla
const uint32_t OPEN_MV = 2950;               // mas que esto = nada conectado / nada apretado (el ADC no llega a 3,3 V)
const unsigned long STUCK_MS = 300;          // valor intermedio tanto tiempo con una tecla apretada = se solto
const unsigned long BOOT_IGNORE_MS = 800;    // al arrancar se ignoran las lecturas (cargan los capacitores)
bool diagnostics = true;                     // muestra en el Monitor serie lo que lee cada comando
const unsigned long LADDER_STABLE_MS = 30;   // lectura estable antes de aceptarla
const unsigned long REPEAT_MS = 200;         // volumen mantenido: cada 0,2 s
const unsigned long OPEN_REPORT_MS = 2000;   // comando izquierdo sin senal tanto tiempo = desconectado

bool repeats(uint8_t number) { return number == 5 || number == 6; }

BLECharacteristic* buttonCharacteristic = nullptr;
volatile bool connected = false;
volatile bool stateDirty = true;  // App Vehiculo: mandar el estado del auto en la proxima vuelta
void setScreen(bool on);
void alarmSetup(unsigned long now);

// Actualizacion por Bluetooth.
BLECharacteristic* otaControl = nullptr;
bool otaActive = false;
size_t otaSize = 0;
size_t otaReceived = 0;
String otaExpectedSha = "";
mbedtls_sha256_context otaSha;
unsigned long restartAt = 0;
unsigned long lastOtaLog = 0;

void otaReply(const String& text) {
  otaControl->setValue(text.c_str());
  otaControl->notify();
  Serial.println(String("Actualizacion: ") + text);
}

void otaAbort(const char* why) {
  if (otaActive) {
    Update.abort();
    mbedtls_sha256_free(&otaSha);
  }
  otaActive = false;
  Serial.printf("Actualizacion cancelada: %s\n", why);
}

String bytesToText(BLECharacteristic* c) {
  String text = "";
  uint8_t* data = c->getData();
  size_t length = c->getLength();
  for (size_t i = 0; i < length; i++) text += (char)data[i];
  text.trim();
  return text;
}

class OtaControlCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* c) override {
    String command = bytesToText(c);
    if (command.startsWith("BEGIN ")) {
      int space = command.indexOf(' ', 6);
      if (space < 0) {
        otaReply("ERR orden incompleta");
        return;
      }
      size_t size = (size_t)command.substring(6, space).toInt();
      String sha = command.substring(space + 1);
      sha.toLowerCase();
      if (size == 0 || sha.length() != 64) {
        otaReply("ERR datos invalidos");
        return;
      }
      if (otaActive) otaAbort("nueva actualizacion");
      if (!Update.begin(size)) {
        otaReply("ERR no hay lugar (cargar una vez por cable con Partition Scheme: Minimal SPIFFS)");
        return;
      }
      mbedtls_sha256_init(&otaSha);
      mbedtls_sha256_starts(&otaSha, 0);
      otaSize = size;
      otaReceived = 0;
      otaExpectedSha = sha;
      otaActive = true;
      Serial.printf("Actualizacion: recibiendo %u bytes\n", (unsigned)size);
      otaReply("OK");
    } else if (command == "END") {
      if (!otaActive) {
        otaReply("ERR no habia actualizacion");
        return;
      }
      uint8_t digest[32];
      mbedtls_sha256_finish(&otaSha, digest);
      mbedtls_sha256_free(&otaSha);
      char hex[65];
      for (int i = 0; i < 32; i++) sprintf(hex + i * 2, "%02x", digest[i]);
      hex[64] = 0;
      otaActive = false;
      if (otaReceived != otaSize) {
        Update.abort();
        otaReply("ERR faltan datos");
      } else if (otaExpectedSha != String(hex)) {
        Update.abort();
        otaReply("ERR huella distinta (archivo danado)");
      } else if (!Update.end(true)) {
        otaReply(String("ERR al grabar: ") + Update.errorString());
      } else {
        otaReply("DONE");
        restartAt = millis() + 1500;  // reiniciar con el programa nuevo
      }
    } else if (command == "ABORT") {
      otaAbort("pedido de Auto Hub");
      otaReply("ABORTED");
    } else {
      otaReply("ERR orden desconocida");
    }
  }
};

class OtaDataCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* c) override {
    if (!otaActive) return;
    uint8_t* data = c->getData();
    size_t length = c->getLength();
    if (otaReceived + length > otaSize) {
      otaAbort("llegaron datos de mas");
      otaReply("ERR datos de mas");
      return;
    }
    if (Update.write(data, length) != length) {
      otaAbort("error al grabar");
      otaReply(String("ERR al grabar: ") + Update.errorString());
      return;
    }
    mbedtls_sha256_update(&otaSha, data, length);
    otaReceived += length;
    if (millis() - lastOtaLog > 2000) {
      lastOtaLog = millis();
      Serial.printf("Actualizacion: %u%%\n", (unsigned)(otaReceived * 100 / otaSize));
    }
  }
};

class ServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer* server) override {
    connected = true;
    stateDirty = true;  // el estado del auto se manda enseguida
    Serial.println("Auto Hub conectado (Auto Hub Volante v" FIRMWARE_VERSION ")");
  }
  void onDisconnect(BLEServer* server) override {
    connected = false;
    if (otaActive) otaAbort("se corto la conexion");
    Serial.println("Auto Hub desconectado, esperando de nuevo...");
    delay(200);
    BLEDevice::startAdvertising();  // vuelve a quedar visible
  }
};

void sendButton(int number, uint8_t kind) {
  // Mensaje: [numero de boton (1..11), 1 = toque / 2 = mantener / 3 = repetir]
  uint8_t message[2] = {(uint8_t)number, kind};
  buttonCharacteristic->setValue(message, 2);
  if (connected) {
    buttonCharacteristic->notify();
  }
  Serial.printf("Boton %d %s %s\n", number,
                kind == PRESS_HOLD ? "MANTENER" : kind == PRESS_REPEAT ? "repetir" : "toque",
                connected ? "enviado" : "(sin conexion)");
  if (kind == PRESS_REPEAT) return;  // sin parpadeo (no frena la repeticion)
  digitalWrite(LED_PIN, LOW);
  delay(80);
  digitalWrite(LED_PIN, connected ? HIGH : LOW);
}

void sendPadStatus(uint8_t number) {
  uint8_t message[2] = {number, PAD_STATUS};
  buttonCharacteristic->setValue(message, 2);
  if (connected) buttonCharacteristic->notify();
}

uint32_t lastMv[2] = {0, 0};
unsigned long midSince[2] = {0, 0};  // desde cuando se lee un valor intermedio

/** Resistencia que ve el pin (ohms), o -1 si esta abierto (sin nada conectado). */
float readOhms(const Ladder& l, uint32_t& mvOut) {
  uint32_t mv = 0;
  for (int i = 0; i < 8; i++) mv += analogReadMilliVolts(l.pin);
  mv /= 8;
  mvOut = mv;
  if (mv >= OPEN_MV) return -1;  // cerca de 3,3 V: abierto (el ADC del ESP32 llega a ~3,1 V)
  return l.pullUp * mv / (3300.0 - mv);
}

/** Diagnostico: lo que lee el comando, cuando cambia (para ajustar los valores de las teclas). */
void logReading(const Ladder& l, int index, uint32_t mv, float ohms, uint8_t key) {
  if (!diagnostics) return;
  uint32_t prev = lastMv[index];
  if ((mv > prev ? mv - prev : prev - mv) < 60) return;  // cambio chico: no se muestra
  lastMv[index] = mv;
  if (ohms < 0) {
    Serial.printf("  [%s] %u mV = abierto (nada apretado)\n", l.name, (unsigned)mv);
  } else if (key == 255) {
    Serial.printf("  [%s] %u mV = %.2f kOhm -> valor intermedio (se ignora)\n", l.name, (unsigned)mv, ohms / 1000.0);
  } else if (key == 0) {
    Serial.printf("  [%s] %u mV = %.2f kOhm -> reposo\n", l.name, (unsigned)mv, ohms / 1000.0);
  } else {
    Serial.printf("  [%s] %u mV = %.2f kOhm -> boton %d\n", l.name, (unsigned)mv, ohms / 1000.0, key);
  }
}

/** Tecla que corresponde a esa resistencia: numero, 0 = ninguna, 255 = valor intermedio (se ignora). */
uint8_t matchKey(const Ladder& l, float ohms) {
  if (ohms < 0) return 0;
  // Comando sin resistencia de reposo (derecho): muy por encima de la tecla mas alta = nada apretado.
  if (l.restOhms == 0) {
    float highest = 0;
    for (int i = 0; i < l.keyCount; i++) highest = max(highest, l.keys[i].ohms);
    if (ohms > highest * 1.5) return 0;
  }
  for (int i = 0; i < l.keyCount; i++) {
    float k = l.keys[i].ohms;
    if (ohms > k * (1 - KEY_TOLERANCE) && ohms < k * (1 + KEY_TOLERANCE)) return l.keys[i].number;
  }
  if (l.restOhms > 0 && ohms > l.restOhms * (1 - KEY_TOLERANCE) && ohms < l.restOhms * (1 + KEY_TOLERANCE)) return 0;
  return 255;
}

void pollLadder(Ladder& l, int index, unsigned long now) {
  uint32_t mv = 0;
  float ohms = readOhms(l, mv);
  if (now < BOOT_IGNORE_MS) return;
  // Comando izquierdo: en reposo marca 8,78k; abierto = cable suelto.
  if (l.restOhms > 0) {
    bool isOpen = ohms < 0;
    if (isOpen && !l.open) l.openSince = now;
    l.open = isOpen;
    if (isOpen && !l.reportedOpen && now - l.openSince > OPEN_REPORT_MS) {
      l.reportedOpen = true;
      Serial.printf("Comando %s desconectado (revisar el cable de senal)\n", l.name);
      sendPadStatus(1);
    } else if (!isOpen && l.reportedOpen) {
      l.reportedOpen = false;
      Serial.printf("Comando %s conectado de nuevo\n", l.name);
      sendPadStatus(2);
    }
  }
  uint8_t key = matchKey(l, ohms);
  logReading(l, index, mv, ohms, key);
  if (key == 255) {
    // Valor intermedio: no cambia nada, salvo que dure (la tecla ya se solto).
    if (midSince[index] == 0) midSince[index] = now;
    if (l.stable != 0 && now - midSince[index] > STUCK_MS) key = 0;
    else return;
  } else {
    midSince[index] = 0;
  }
  if (key != l.candidate) {
    l.candidate = key;
    l.candidateSince = now;
  }
  if (now - l.candidateSince >= LADDER_STABLE_MS && l.candidate != l.stable) {
    // Se solto (o se paso directo a otra tecla): toque si no llego a mantener.
    if (l.stable != 0 && !l.holdSent) sendButton(l.stable, PRESS_TAP);
    l.stable = l.candidate;
    if (l.stable != 0) {
      l.pressedAt = now;
      l.holdSent = false;
    }
  }
  if (l.stable != 0 && !l.holdSent && now - l.pressedAt >= LONG_PRESS_MS) {
    l.holdSent = true;
    l.lastRepeat = now;
    sendButton(l.stable, PRESS_HOLD);
  } else if (l.stable != 0 && l.holdSent && repeats(l.stable) && now - l.lastRepeat >= REPEAT_MS) {
    l.lastRepeat = now;
    sendButton(l.stable, PRESS_REPEAT);
  }
}

// ============================ App Vehiculo ============================

// Entradas: pin, bit del mensaje.
struct Signal {
  int pin;
  uint16_t bit;
};
const Signal SIGNALS[] = {
  {16, 1 << 0},  // posicion (PC817)
  {17, 1 << 1},  // bajas
  {18, 1 << 2},  // altas
  {19, 1 << 3},  // giro izquierdo
  {21, 1 << 4},  // giro derecho
  {22, 1 << 5},  // marcha atras
  {14, 1 << 6},  // freno de mano (a masa)
  {27, 1 << 7},  // puerta del conductor (a masa, despierta al ESP32)
  {13, 1 << 8},  // baul (a masa)
  {23, 1 << 9},  // contacto (PC817)
};
const int SIGNAL_COUNT = sizeof(SIGNALS) / sizeof(SIGNALS[0]);
const uint16_t BIT_POSITION = 1 << 0, BIT_TURNS = (1 << 3) | (1 << 4), BIT_DOOR = 1 << 7, BIT_IGNITION = 1 << 9;
const gpio_num_t DOOR_WAKE_PIN = GPIO_NUM_27;

const int BATTERY_PIN = 33;
const float BATTERY_RATIO = (100.0 + 22.0) / 22.0;  // divisor 100k / 22k

const int PANEL_PIN = 25;   // PWM, alto = luz
const int WHEEL_PIN = 26;   // PWM, alto = luz
const int SAFETY_PIN = 32;  // alto = el ESP32 regula (rele energizado)
const int SCREEN_PIN = 4;   // alto = pantalla encendida
const int PWM_FREQ = 500;
const int PWM_BITS = 8;

const unsigned long SIGNAL_STABLE_MS = 40;   // rebote de las entradas
const unsigned long TURN_HOLD_MS = 800;      // el giro titila: sigue "encendido" entre destellos
const unsigned long HEARTBEAT_MS = 2000;     // estado cada 2 s aunque no cambie
const unsigned long SMOOTH_MS = 1500;        // encendido suave
const unsigned long WELCOME_MS = 2500;       // bienvenida al dar contacto

// Configuracion (la manda Auto Hub y queda guardada).
int cfgPanel = 60, cfgPanelStyle = 1, cfgWheel = 35, cfgWheelStyle = 0;
bool cfgNight = false;
unsigned long cfgOffS = 30, cfgNoIgnS = 180;
volatile bool cfgAlarm = false;                // alarma conectada (se activa en Auto Hub)
unsigned long cfgDisarmS = 30, cfgArmS = 5;    // luces de posicion al desarmar / armar (s)
bool ignitionSeen = false, doorSeen = false;   // cables vistos alguna vez (ver canSleep)
Preferences prefs;

uint16_t rawBits = 0, stableBits = 0, sentBits = 0xFFFF;
unsigned long rawSince[SIGNAL_COUNT];
unsigned long turnSeen[2] = {0, 0};
uint8_t sentBattery = 0;
unsigned long lastStateSent = 0;

bool screenOn = false;
unsigned long doorClosedAt = 0, ignitionOffAt = 0, doorOpenedAt = 0;
unsigned long welcomeAt = 0;
float panelNow = 0, wheelNow = 0;  // intensidad aplicada (0..1), para las transiciones suaves
unsigned long lastLightStep = 0;

// ---- Alarma (desde 1.7.0) ----
const int ARMED_PIN = 39;     // Naranja: LOW = armada (sin resistencia interna: 10 kOhm a 3,3 V)
const int LOCK_PIN = 36;      // Verde: pulso en LOW = cerro los seguros (idem)
const int UNLOCK_PIN = 5;     // Azul: pulso en LOW = abrio los seguros
const int COURTESY_PIN = 12;  // alto = rele de las luces de posicion energizado
const uint16_t BIT_ALARM = 1 << 10, BIT_ARMED = 1 << 11, BIT_LOCKED = 1 << 12, BIT_LOCK_KNOWN = 1 << 13;
const unsigned long ARMED_STABLE_MS = 100;       // rebote del Naranja
const unsigned long LOCK_STABLE_MS = 30;         // pulso minimo de los seguros
const unsigned long COURTESY_ECHO_MS = 300;      // al apagar el rele, D16 tarda en soltarse
const unsigned long ALARM_SETTLE_MS = 1500;      // despierto al menos esto tras un aviso de la alarma
const unsigned long DISARM_AWAKE_MS = 180000UL;  // tras desarmar espera el contacto

// Se conservan en bajo consumo (no al cortar la corriente): -1 = todavia no se sabe.
RTC_DATA_ATTR int8_t rtcArmed = -1;
RTC_DATA_ATTR int8_t rtcLocked = -1;

bool alarmReady = false;                        // pines de la alarma ya preparados
bool armedRaw = false;
unsigned long armedSince = 0;
int lockRaw = -1;                               // -1 sin pulso, 1 cerrar, 0 abrir
unsigned long lockSince = 0;
bool courtesyOn = false;
unsigned long courtesyAt = 0, courtesyMs = 0, courtesyOffAt = 0;
unsigned long awakeAt = 0, awakeMs = 0;         // no dormir hasta awakeAt + awakeMs

void loadConfig() {
  prefs.begin("vehiculo", true);
  cfgPanel = prefs.getInt("p", cfgPanel);
  cfgPanelStyle = prefs.getInt("ps", cfgPanelStyle);
  cfgWheel = prefs.getInt("w", cfgWheel);
  cfgWheelStyle = prefs.getInt("ws", cfgWheelStyle);
  cfgOffS = prefs.getULong("off", cfgOffS);
  cfgNoIgnS = prefs.getULong("noign", cfgNoIgnS);
  cfgAlarm = prefs.getBool("al", cfgAlarm);
  cfgDisarmS = prefs.getULong("ld", cfgDisarmS);
  cfgArmS = prefs.getULong("la", cfgArmS);
  ignitionSeen = prefs.getBool("vioign", false);
  doorSeen = prefs.getBool("viopta", false);
  prefs.end();
}

void saveConfig() {
  prefs.begin("vehiculo", false);
  prefs.putInt("p", cfgPanel);
  prefs.putInt("ps", cfgPanelStyle);
  prefs.putInt("w", cfgWheel);
  prefs.putInt("ws", cfgWheelStyle);
  prefs.putULong("off", cfgOffS);
  prefs.putULong("noign", cfgNoIgnS);
  prefs.putBool("al", cfgAlarm);
  prefs.putULong("ld", cfgDisarmS);
  prefs.putULong("la", cfgArmS);
  prefs.end();
}

/** "CFG p=60 ps=1 ..." -> valores (lo que no venga queda como estaba). */
void applyConfig(const String& text) {
  if (!text.startsWith("CFG")) return;
  int from = 3;
  while (from < (int)text.length()) {
    int space = text.indexOf(' ', from + 1);
    if (space < 0) space = text.length();
    String part = text.substring(from, space);
    part.trim();
    int eq = part.indexOf('=');
    if (eq > 0) {
      String key = part.substring(0, eq);
      long value = part.substring(eq + 1).toInt();
      if (key == "p") cfgPanel = constrain(value, 5, 100);
      else if (key == "ps") cfgPanelStyle = constrain(value, 0, 3);
      else if (key == "w") cfgWheel = constrain(value, 5, 100);
      else if (key == "ws") cfgWheelStyle = constrain(value, 0, 3);
      else if (key == "night") cfgNight = value != 0;
      else if (key == "off") cfgOffS = constrain(value, 5, 3600);
      else if (key == "noign") cfgNoIgnS = constrain(value, 30, 3600);
      else if (key == "al") cfgAlarm = value != 0;
      else if (key == "ld") cfgDisarmS = constrain(value, 0, 120);
      else if (key == "la") cfgArmS = constrain(value, 0, 60);
      // lowv: sin funcion por ahora.
    }
    from = space;
  }
  saveConfig();
  Serial.printf("Vehiculo: panel %d%% (estilo %d), teclas %d%% (estilo %d), noche %d, apagado %lus, sin contacto %lus\n",
                cfgPanel, cfgPanelStyle, cfgWheel, cfgWheelStyle, cfgNight, cfgOffS, cfgNoIgnS);
}

class VehicleCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* c) override { applyConfig(bytesToText(c)); }
};

void pwmAttach(int pin) {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcAttach(pin, PWM_FREQ, PWM_BITS);
#else
  static int channel = 0;
  ledcSetup(channel, PWM_FREQ, PWM_BITS);
  ledcAttachPin(pin, channel);
  channel++;
#endif
}

void pwmWrite(int pin, float level) {
  uint32_t duty = (uint32_t)(constrain(level, 0.0f, 1.0f) * ((1 << PWM_BITS) - 1) + 0.5f);
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWrite(pin, duty);
#else
  ledcWrite(pin == PANEL_PIN ? 0 : 1, duty);
#endif
}

void vehicleSetup() {
  // Lo que estaba retenido durante el bajo consumo se libera.
  gpio_hold_dis((gpio_num_t)SCREEN_PIN);
  gpio_hold_dis((gpio_num_t)SAFETY_PIN);
  gpio_hold_dis((gpio_num_t)PANEL_PIN);
  gpio_hold_dis((gpio_num_t)WHEEL_PIN);
  gpio_hold_dis((gpio_num_t)COURTESY_PIN);
  gpio_deep_sleep_hold_dis();
  pinMode(SCREEN_PIN, OUTPUT);
  pinMode(SAFETY_PIN, OUTPUT);
  digitalWrite(SAFETY_PIN, LOW);  // luces como de fabrica hasta saber que regular
  pwmAttach(PANEL_PIN);
  pwmAttach(WHEEL_PIN);
  pwmWrite(PANEL_PIN, 0);
  pwmWrite(WHEEL_PIN, 0);
  for (int i = 0; i < SIGNAL_COUNT; i++) {
    pinMode(SIGNALS[i].pin, INPUT_PULLUP);
    rawSince[i] = 0;
  }
  analogSetPinAttenuation(BATTERY_PIN, ADC_11db);
  loadConfig();
  // Al encender o despertar (puerta abierta): pantalla encendida.
  bool byDoor = esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT0;
  bool byAlarm = esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT1;
  Serial.printf("Vehiculo: %s\n", byDoor ? "desperto por la puerta" : byAlarm ? "desperto por la alarma" : "arranque");
  if (!byAlarm) setScreen(true);  // la alarma solo maneja las luces
  unsigned long now = millis();
  if (cfgAlarm) alarmSetup(now);
  doorClosedAt = now;
  ignitionOffAt = now;
  doorOpenedAt = now;
}

void setScreen(bool on) {
  if (screenOn == on) return;
  screenOn = on;
  digitalWrite(SCREEN_PIN, on ? HIGH : LOW);
  Serial.printf("Pantalla %s\n", on ? "encendida" : "apagada");
}

uint8_t readBattery() {
  uint32_t mv = 0;
  for (int i = 0; i < 8; i++) mv += analogReadMilliVolts(BATTERY_PIN);
  mv /= 8;
  float volts = mv / 1000.0 * BATTERY_RATIO;
  return (uint8_t)constrain((int)(volts * 10 + 0.5), 0, 255);
}

/** Intensidad objetivo (0..1) de un grupo segun su estilo. */
float targetLevel(int percent, int style, bool lightsOn, unsigned long now) {
  if (!lightsOn) return 0;
  float level = percent / 100.0;
  if (style == 1 && cfgNight) level *= 0.55;  // automatico: menos de noche
  if (style == 3 && welcomeAt != 0 && now - welcomeAt < WELCOME_MS) {
    // Bienvenida: sube hasta el 100 % y baja a la intensidad elegida.
    float t = (now - welcomeAt) / (float)WELCOME_MS;
    level = t < 0.5 ? t * 2 : 1.0 - (1.0 - level) * (t - 0.5) * 2;
  }
  return level;
}

/** Acerca la intensidad aplicada a la objetivo (suave en el estilo 2). */
float stepLevel(float current, float target, int style, unsigned long dt) {
  if (style != 2) return target;
  float step = dt / (float)SMOOTH_MS;
  if (target > current) return min(target, current + step);
  return max(target, current - step);
}

void sendState(unsigned long now) {
  uint8_t battery = readBattery();
  uint8_t message[4] = {(uint8_t)(stableBits & 0xFF), VEHICLE_STATE, (uint8_t)(stableBits >> 8), battery};
  buttonCharacteristic->setValue(message, 4);
  if (connected) buttonCharacteristic->notify();
  sentBits = stableBits;
  sentBattery = battery;
  lastStateSent = now;
  stateDirty = false;
}

void alarmSetup(unsigned long now) {
  pinMode(ARMED_PIN, INPUT);
  pinMode(LOCK_PIN, INPUT);
  pinMode(UNLOCK_PIN, INPUT_PULLUP);
  digitalWrite(COURTESY_PIN, LOW);
  pinMode(COURTESY_PIN, OUTPUT);
  digitalWrite(COURTESY_PIN, LOW);
  armedRaw = digitalRead(ARMED_PIN) == LOW;
  armedSince = now;
  lockRaw = -1;
  awakeAt = now;
  awakeMs = ALARM_SETTLE_MS;
  alarmReady = true;
  Serial.println("Alarma: activada");
}

void setCourtesy(bool on, unsigned long now) {
  if (courtesyOn == on) return;
  courtesyOn = on;
  if (!on) courtesyOffAt = now;
  digitalWrite(COURTESY_PIN, on ? HIGH : LOW);
  Serial.printf("Luces de posicion %s\n", on ? "encendidas" : "apagadas");
}

/**
 * Alarma: luces de posicion al desarmar y al armar, y estado de los seguros.
 * Solo el Naranja mueve las luces; los pulsos de los seguros (llave o tecla
 * interna) solo se anotan.
 */
void alarmLoop(unsigned long now, bool ignition) {
  if (!cfgAlarm) {
    if (alarmReady) {
      setCourtesy(false, now);
      alarmReady = false;
      rtcArmed = -1;
      rtcLocked = -1;
      stableBits &= ~(BIT_ALARM | BIT_ARMED | BIT_LOCKED | BIT_LOCK_KNOWN);
      Serial.println("Alarma: desactivada");
    }
    return;
  }
  if (!alarmReady) alarmSetup(now);

  // Seguros: cada pulso cuenta una vez; los dos a la vez no valen.
  bool locking = digitalRead(LOCK_PIN) == LOW, unlocking = digitalRead(UNLOCK_PIN) == LOW;
  int pulse = locking == unlocking ? -1 : (locking ? 1 : 0);
  if (pulse != lockRaw) {
    lockRaw = pulse;
    lockSince = now;
  }
  if (lockRaw >= 0 && now - lockSince >= LOCK_STABLE_MS) rtcLocked = lockRaw;

  // Naranja.
  bool armed = digitalRead(ARMED_PIN) == LOW;
  if (armed != armedRaw) {
    armedRaw = armed;
    armedSince = now;
  }
  if (now - armedSince >= ARMED_STABLE_MS && rtcArmed != (armedRaw ? 1 : 0)) {
    bool known = rtcArmed != -1;  // recien conectado: se anota, sin encender nada
    rtcArmed = armedRaw ? 1 : 0;
    if (known) {
      Serial.printf("Alarma %s\n", armedRaw ? "armada" : "desarmada");
      // La alarma tambien mueve los seguros (si el ESP32 dormia, no vio el pulso).
      if (lockRaw < 0) rtcLocked = rtcArmed;
      setCourtesy(false, now);
      courtesyMs = (armedRaw ? cfgArmS : cfgDisarmS) * 1000UL;
      if (!ignition && courtesyMs > 0) {
        courtesyAt = now;
        setCourtesy(true, now);
      }
      awakeAt = now;
      awakeMs = armedRaw ? ALARM_SETTLE_MS : DISARM_AWAKE_MS;
    }
  }
  if (courtesyOn && (ignition || now - courtesyAt >= courtesyMs)) setCourtesy(false, now);

  // Las luces que enciende este rele no cuentan como llave de luces (D16).
  if (courtesyOn || (courtesyOffAt != 0 && now - courtesyOffAt < COURTESY_ECHO_MS)) stableBits &= ~BIT_POSITION;

  stableBits |= BIT_ALARM;
  stableBits = rtcArmed == 1 ? (stableBits | BIT_ARMED) : (stableBits & ~BIT_ARMED);
  stableBits = rtcLocked == 1 ? (stableBits | BIT_LOCKED) : (stableBits & ~BIT_LOCKED);
  stableBits = rtcLocked >= 0 ? (stableBits | BIT_LOCK_KNOWN) : (stableBits & ~BIT_LOCK_KNOWN);
}

/** Guarda que ese cable existe (una sola vez). */
void markSeen(const char* key, bool& seen) {
  if (seen) return;
  seen = true;
  Preferences own;  // propio: la configuracion puede llegar por Bluetooth al mismo tiempo
  own.begin("vehiculo", false);
  own.putBool(key, true);
  own.end();
}

/**
 * Bajo consumo permitido: contacto y puerta conectados, y nada de la alarma en
 * curso. Sin esos cables (instalacion basica), solo mientras la alarma esta
 * armada: despierta al desarmar, asi las teclas del volante andan siempre.
 */
bool canSleep(unsigned long now) {
  bool wired = ignitionSeen && doorSeen;
  if (!wired && !(cfgAlarm && rtcArmed == 1)) return false;
  if (!cfgAlarm) return true;
  if (!alarmReady || courtesyOn || now - awakeAt < awakeMs) return false;
  // El Naranja tiene que estar quieto y anotado: de eso depende como despierta.
  return rtcArmed == (armedRaw ? 1 : 0) && (digitalRead(ARMED_PIN) == LOW) == armedRaw;
}

void goToSleep() {
  Serial.println("Bajo consumo: despierta al abrir la puerta del conductor");
  pwmWrite(PANEL_PIN, 0);
  pwmWrite(WHEEL_PIN, 0);
  digitalWrite(SAFETY_PIN, LOW);
  digitalWrite(SCREEN_PIN, LOW);
  // Las salidas quedan fijas en bajo mientras duerme (que el rele no se active solo).
  gpio_hold_en((gpio_num_t)SCREEN_PIN);
  gpio_hold_en((gpio_num_t)SAFETY_PIN);
  gpio_hold_en((gpio_num_t)PANEL_PIN);
  gpio_hold_en((gpio_num_t)WHEEL_PIN);
  gpio_deep_sleep_hold_en();
  if (alarmReady) {
    digitalWrite(COURTESY_PIN, LOW);
    gpio_hold_en((gpio_num_t)COURTESY_PIN);
    // Despierta cuando el Naranja cambia: armada (LOW) espera HIGH, y al reves.
    esp_sleep_enable_ext1_wakeup(1ULL << ARMED_PIN,
                                 rtcArmed == 1 ? ESP_EXT1_WAKEUP_ANY_HIGH : ESP_EXT1_WAKEUP_ALL_LOW);
  }
  esp_sleep_enable_ext0_wakeup(DOOR_WAKE_PIN, 0);  // puerta abierta = a masa
  rtc_gpio_pullup_en(DOOR_WAKE_PIN);
  delay(50);
  esp_deep_sleep_start();
}

void vehicleLoop(unsigned long now) {
  // Entradas con rebote; los giros titilan: siguen "encendidos" TURN_HOLD_MS.
  for (int i = 0; i < SIGNAL_COUNT; i++) {
    bool active = digitalRead(SIGNALS[i].pin) == LOW;
    uint16_t bit = SIGNALS[i].bit;
    if (active != ((rawBits & bit) != 0)) {
      rawBits = active ? (rawBits | bit) : (rawBits & ~bit);
      rawSince[i] = now;
    }
    if (now - rawSince[i] < SIGNAL_STABLE_MS) continue;
    if (bit & BIT_TURNS) {
      int t = bit == (1 << 3) ? 0 : 1;
      if (active) turnSeen[t] = now;
      active = turnSeen[t] != 0 && now - turnSeen[t] < TURN_HOLD_MS;
    }
    stableBits = active ? (stableBits | bit) : (stableBits & ~bit);
  }

  bool ignition = stableBits & BIT_IGNITION;
  bool door = stableBits & BIT_DOOR;
  static bool lastIgnition = false, lastDoor = false;
  if (ignition && !lastIgnition) welcomeAt = now;
  if (!ignition && lastIgnition) ignitionOffAt = now;
  if (door && !lastDoor) doorOpenedAt = now;
  if (!door && lastDoor) doorClosedAt = now;
  lastIgnition = ignition;
  lastDoor = door;
  if (ignition) markSeen("vioign", ignitionSeen);
  if (door) markSeen("viopta", doorSeen);
  alarmLoop(now, ignition);

  // Pantalla (sistema CarPlay).
  if (ignition) {
    setScreen(true);
  } else if (door) {
    // Puerta abierta sin contacto: encendida, salvo que pase el tiempo de espera
    // (puerta que quedo abierta: no descargar la bateria).
    if (now - doorOpenedAt < cfgNoIgnS * 1000UL) setScreen(true);
    else setScreen(false);
  } else if (screenOn) {
    unsigned long sinceClose = now - doorClosedAt;
    unsigned long sinceOff = now - ignitionOffAt;
    unsigned long sinceOpen = now - doorOpenedAt;
    bool closedLongEnough = sinceClose > cfgOffS * 1000UL && sinceOff > cfgOffS * 1000UL;
    bool neverStarted = sinceOpen > cfgNoIgnS * 1000UL && sinceOff > cfgNoIgnS * 1000UL;
    if (closedLongEnough || neverStarted) setScreen(false);
  }
  if (!screenOn && !ignition && !door && !otaActive && restartAt == 0 && canSleep(now)) goToSleep();

  // Luces: el rele de seguridad solo se energiza si hay algo que regular.
  bool lightsOn = stableBits & BIT_POSITION;
  unsigned long dt = lastLightStep == 0 ? 0 : now - lastLightStep;
  lastLightStep = now;
  float panelTarget = targetLevel(cfgPanel, cfgPanelStyle, lightsOn, now);
  float wheelTarget = targetLevel(cfgWheel, cfgWheelStyle, lightsOn, now);
  panelNow = stepLevel(panelNow, panelTarget, cfgPanelStyle, dt);
  wheelNow = stepLevel(wheelNow, wheelTarget, cfgWheelStyle, dt);
  bool regulate = lightsOn && (panelNow < 0.995 || wheelNow < 0.995 || cfgPanelStyle != 0 || cfgWheelStyle != 0);
  digitalWrite(SAFETY_PIN, regulate ? HIGH : LOW);
  pwmWrite(PANEL_PIN, regulate ? panelNow : 0);
  pwmWrite(WHEEL_PIN, regulate ? wheelNow : 0);

  // Estado a Auto Hub: al cambiar algo y cada 2 s.
  if (connected && (stateDirty || stableBits != sentBits || now - lastStateSent > HEARTBEAT_MS)) sendState(now);
}

void setup() {
  Serial.begin(115200);
  pinMode(LED_PIN, OUTPUT);
  for (int i = 0; i < LADDER_COUNT; i++) {
    pinMode(ladders[i].pin, INPUT);
    analogSetPinAttenuation(ladders[i].pin, ADC_11db);  // hasta ~3,1 V
    ladders[i].candidate = 0;
    ladders[i].candidateSince = 0;
    ladders[i].stable = 0;
    ladders[i].pressedAt = 0;
    ladders[i].holdSent = false;
    ladders[i].lastRepeat = 0;
    ladders[i].open = false;
    ladders[i].openSince = 0;
    ladders[i].reportedOpen = false;
  }
  vehicleSetup();

  BLEDevice::init("Auto Hub Volante");  // nombre Bluetooth (desde 1.4.0; antes "Celta Volante")
  BLEDevice::setMTU(517);  // pedazos grandes: la actualizacion tarda menos
  BLEServer* server = BLEDevice::createServer();
  server->setCallbacks(new ServerCallbacks());

  BLEService* service = server->createService(SERVICE_UUID);
  buttonCharacteristic = service->createCharacteristic(
      BUTTON_UUID, BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY);
  buttonCharacteristic->addDescriptor(new BLE2902());  // permite las notificaciones
  uint8_t initial[2] = {0, 0};
  buttonCharacteristic->setValue(initial, 2);

  BLECharacteristic* versionCharacteristic = service->createCharacteristic(
      VERSION_UUID, BLECharacteristic::PROPERTY_READ);
  versionCharacteristic->setValue(FIRMWARE_VERSION);

  otaControl = service->createCharacteristic(
      OTA_CONTROL_UUID, BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_NOTIFY);
  otaControl->addDescriptor(new BLE2902());
  otaControl->setCallbacks(new OtaControlCallbacks());
  BLECharacteristic* otaData = service->createCharacteristic(
      OTA_DATA_UUID, BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
  otaData->setCallbacks(new OtaDataCallbacks());
  BLECharacteristic* vehicle = service->createCharacteristic(
      VEHICLE_UUID, BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
  vehicle->setCallbacks(new VehicleCallbacks());
  service->start();

  BLEAdvertising* advertising = BLEDevice::getAdvertising();
  advertising->addServiceUUID(SERVICE_UUID);
  advertising->setScanResponse(true);
  BLEDevice::startAdvertising();

  Serial.println("Auto Hub Volante v" FIRMWARE_VERSION " listo. Esperando a Auto Hub...");
}

void loop() {
  unsigned long now = millis();
  // Actualizacion terminada: reiniciar con el programa nuevo.
  if (restartAt != 0 && now >= restartAt) {
    Serial.println("Reiniciando con el programa nuevo...");
    delay(100);
    ESP.restart();
  }
  // Comandos del volante (no durante una actualizacion: el Bluetooth va primero).
  if (!otaActive) {
    for (int i = 0; i < LADDER_COUNT; i++) pollLadder(ladders[i], i, now);
  }
  vehicleLoop(now);

  // LED: parpadeo rapido actualizando, fijo si hay conexion, parpadeo lento si no.
  if (otaActive) {
    digitalWrite(LED_PIN, (now / 100) % 2 ? HIGH : LOW);
  } else if (connected) {
    digitalWrite(LED_PIN, HIGH);
  } else {
    digitalWrite(LED_PIN, (now / 500) % 2 ? HIGH : LOW);
  }
  delay(5);
}
