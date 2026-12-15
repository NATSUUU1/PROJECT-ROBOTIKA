// ================= INTEGRASI BLYNK (WAJIB DI PALING ATAS) =================
#define BLYNK_TEMPLATE_ID "TMPL6WgUGGibf"
#define BLYNK_TEMPLATE_NAME "RC AUTOMATION"
// Klik kotak AuthToken di Blynk Console untuk menyalin token lengkapnya (tidak terpotong titik-titik)
#define BLYNK_AUTH_TOKEN "bg7SOJUwfndrGmrz4HgHKYc_MAakVX5H"
#define BLYNK_PRINT Serial

#include <WiFi.h>
#include <WiFiClient.h>
#include <BlynkSimpleEsp32.h>
#include <FirebaseESP32.h>
#include <DHT.h>
#include <ESP32Servo.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>

// ================= PENGATURAN WI-FI & FIREBASE =================
const char* ssid = "chika";
const char* password = "chiki2816";

// URL Firebase (TANPA https:// dan TANPA garis miring / di akhir)
#define FIREBASE_HOST "rc-telementri-default-rtdb.asia-southeast1.firebasedatabase.app"
// Kunci Rahasia / Database Secret
#define FIREBASE_AUTH "y4KdPtOZOokvMWl8qdZuSUpeOla0NAXgQsOW5a02"

// Objek Firebase
FirebaseData fbdo;
FirebaseAuth auth;
FirebaseConfig config;

// ================= PENGATURAN NOTIFIKASI WHATSAPP (Fonnte) =================
const char* FONNTE_TOKEN = "Y8mWSxgJR6F4Kpru2YTz";
const char* WA_PHONE  = "6287789175820,6285921733671,6289604357073,628988020919"; // nomor tujuan notifikasi

const unsigned long WA_COOLDOWN = 10000; // 60 detik
unsigned long lastWaSent = 0;

// ================= DEKLARASI PIN & SENSOR =================
#define DHTPIN 15
#define DHTTYPE DHT22
DHT dht(DHTPIN, DHTTYPE);

#define TRIG_PIN 5
#define ECHO_PIN 18
#define SERVO_PIN 4
#define BUZZER_PIN 21
#define MQ2_PIN 36

// Pin Motor L298N
#define IN1 25
#define IN2 26
#define IN3 27
#define IN4 14

// ENA/ENB dikendalikan murni lewat digitalWrite (tidak ada ledcAttach/ledcWrite sama
// sekali di program ini), supaya timer LEDC tetap 100% bebas untuk ESP32Servo.
#define ENA 32  // Enable OUT1/OUT2 = motor kanan
#define ENB 33  // Enable OUT3/OUT4 = motor kiri

// ===================================================================
// ===== PENGATURAN KECEPATAN MOBIL (TANPA PWM, MURNI PEMROGRAMAN) =====
const int MOTOR_SPEED_PERCENT = 59;          // <-- UBAH ANGKA INI UNTUK ATUR KECEPATAN
const unsigned long SIKLUS_KECEPATAN_MS = 20; // panjang satu siklus nyala-mati (ms)
// ===================================================================

bool motorSedangBergerak = false;
unsigned long siklusKecepatanMillis = 0;

const unsigned long MOTOR_CONTROL_INTERVAL = 1500;

int motorPercent = 50;
bool motorStopLatch = false;
unsigned long motorControlMillis = 0;

Servo radarServo;

// ================= VARIABEL GLOBAL =================
float humidity = -999.0;
float temperature = -999.0;
int gasValue = 0;
long distance = 0;
bool isAlarm = false;

unsigned long previousMillis = 0;
unsigned long dhtMillis = 0;
unsigned long heartbeatMillis = 0;
unsigned long wifiRetryMillis = 0;
unsigned long blynkReconnectMillis = 0; // Timer reconnect Blynk non-blocking
const unsigned long HEARTBEAT_INTERVAL = 5000;
const unsigned long WIFI_RETRY_INTERVAL = 10000;
const unsigned long BLYNK_RETRY_INTERVAL = 10000;
unsigned long buzzerMillis = 0;
bool buzzerState = LOW;
bool firstSensorRead = true;

const int GAS_THRESHOLD = 2000;
const float HUMIDITY_THRESHOLD = 80.0;
const float SUHU_THRESHOLD = 40.0;

// ================= INTEGRASI BLYNK: PEMETAAN VIRTUAL PIN =================
// Sesuaikan nomor Virtual Pin di bawah ini dengan Datastream di Blynk Console:
#define VPIN_POLUSI_UDARA  V0  // Gauge Polusi Udara (0 - 500 AQI)
#define VPIN_KELEMBAPAN    V1  // Gauge Kelembapan (%)
#define VPIN_TEMPERATURE   V2  // Gauge Temperature
#define VPIN_GAS           V3  // Gauge Gas (ppm / ADC)
#define VPIN_JARAK         V4  // Gauge Jarak (cm)
#define VPIN_STOP_MOTOR    V5  // Opsional: Switch ON/OFF motor dari aplikasi Blynk

// ================= VARIABEL SERVO SEDERHANA (kiri - tengah - kanan) =================
unsigned long servoMillis = 0;
const unsigned long SERVO_STEP_DELAY = 500;
const int SERVO_SUDUT_LURUS_DEPAN = 90;
bool servoSudahDiarahkanLurus = false;

// ================= PENGATURAN PENGHINDARAN RINTANGAN (MOTOR DC) =================
const unsigned long ULTRASONIC_POLL_INTERVAL = 100; // ms -- baca jarak tiap 100ms
unsigned long ultrasonicPollMillis = 0;

const int OBSTACLE_THRESHOLD_CM = 35;
const unsigned long DURASI_MUNDUR = 400;
const unsigned long DURASI_BELOK  = 400;
const unsigned long DURASI_JEDA_BALIK_ARAH = 150;

const int SUDUT_AWAS_KANAN = 160;
const int SUDUT_AWAS_KIRI  = 20;
const int JARAK_AWAS_SAMPING_CM = 10;
bool servoAwasSudahDiarahkan = false;

const unsigned long MAJU_MAX_DURATION_MS = 6000;
unsigned long majuMulaiMillis = 0;
bool majuBaruMulai = true;

enum StatusGerak { MAJU, JEDA_SEBELUM_MUNDUR, MUNDUR, SCAN, JEDA_SEBELUM_BELOK, BELOK };
StatusGerak statusGerak = MAJU;
unsigned long gerakMillis = 0;

const int JUMLAH_CHECKPOINT_SCAN = 5;
const int SUDUT_CHECKPOINT_SCAN[JUMLAH_CHECKPOINT_SCAN] = {20, 55, 90, 125, 160};
const unsigned long SCAN_SETTLE_MS = 200;
int scanIndex = 0;
long scanJarakHasil[JUMLAH_CHECKPOINT_SCAN];
unsigned long scanMillis = 0;
bool scanServoSudahDiarahkan = false;
bool belokKeKanan = true;

// ================= KONTROL ARAH MOTOR =================
void motorMaju() {
  digitalWrite(IN3, LOW); digitalWrite(IN4, HIGH);
  digitalWrite(IN1, HIGH); digitalWrite(IN2, LOW);
  motorSedangBergerak = true;
}

void motorMundur() {
  digitalWrite(IN3, HIGH); digitalWrite(IN4, LOW);
  digitalWrite(IN1, LOW); digitalWrite(IN2, HIGH);
  motorSedangBergerak = true;
}

void motorBelokKanan() {
  digitalWrite(IN3, LOW); digitalWrite(IN4, HIGH);
  digitalWrite(IN1, LOW); digitalWrite(IN2, HIGH);
  motorSedangBergerak = true;
}

void motorBelokKiri() {
  digitalWrite(IN3, HIGH); digitalWrite(IN4, LOW);
  digitalWrite(IN1, HIGH); digitalWrite(IN2, LOW);
  motorSedangBergerak = true;
}

void motorBerhenti() {
  digitalWrite(IN1, LOW);
  digitalWrite(IN2, LOW);
  digitalWrite(IN3, LOW);
  digitalWrite(IN4, LOW);
  digitalWrite(ENA, LOW);
  digitalWrite(ENB, LOW);
  motorSedangBergerak = false;
}

// ===== PENGATUR KECEPATAN TANPA PWM (software duty-cycle berbasis millis) =====
void prosesKecepatanMotor() {
  if (!motorSedangBergerak) {
    digitalWrite(ENA, LOW);
    digitalWrite(ENB, LOW);
    return;
  }

  unsigned long posisiDalamSiklus = millis() % SIKLUS_KECEPATAN_MS;
  unsigned long durasiNyala = (SIKLUS_KECEPATAN_MS * (unsigned long)MOTOR_SPEED_PERCENT) / 100UL;

  if (posisiDalamSiklus < durasiNyala) {
    digitalWrite(ENA, HIGH);
    digitalWrite(ENB, HIGH);
  } else {
    digitalWrite(ENA, LOW);
    digitalWrite(ENB, LOW);
  }
}

// ================= INTEGRASI BLYNK: KONTROL DARI DASHBOARD (OPSIONAL) =================
BLYNK_WRITE(VPIN_STOP_MOTOR) {
  int nilaiTombol = param.asInt(); // 1 = Stop, 0 = Jalan
  motorStopLatch = (nilaiTombol == 1);
  if (motorStopLatch) {
    motorBerhenti();
  }
  Serial.printf("[BLYNK] Perintah Stop Motor diubah menjadi: %s\n", motorStopLatch ? "ON" : "OFF");
}

void bacaKontrolMotorFirebase() {
  int persenBaru = motorPercent;
  bool stopBaru = motorStopLatch;

  if (Firebase.getJSON(fbdo, "/Motor")) {
    FirebaseJson *json = fbdo.jsonObjectPtr();
    FirebaseJsonData hasil;

    if (json->get(hasil, "SpeedPercent") && hasil.success) {
      persenBaru = constrain(hasil.intValue, 10, 100);
    }
    if (json->get(hasil, "Stop") && hasil.success) {
      stopBaru = hasil.boolValue;
    }
  }

  if (persenBaru != motorPercent || stopBaru != motorStopLatch) {
    motorPercent = persenBaru;
    motorStopLatch = stopBaru;

    FirebaseJson statusJson;
    statusJson.set("SpeedPercent", MOTOR_SPEED_PERCENT);
    statusJson.set("Stop", motorStopLatch);
    statusJson.set("Catatan", "Kecepatan diatur via software duty-cycle, bukan PWM/LEDC");
    Firebase.setJSON(fbdo, "/MotorStatus", statusJson);

    // Sinkronkan status Stop ke Blynk jika terhubung
    if (Blynk.connected()) {
      Blynk.virtualWrite(VPIN_STOP_MOTOR, motorStopLatch ? 1 : 0);
    }

    Serial.printf("Motor (duty-cycle software, %d%%) | STOP=%s\n", MOTOR_SPEED_PERCENT, motorStopLatch ? "ON" : "OFF");
  }
}

const bool MOTOR_SELF_TEST = false;

void jalankanTesMotor() {
  Serial.println("=== TES MOTOR DIMULAI ===");
  Serial.println("[TES] MAJU 1.5 detik...");
  motorMaju(); delay(1500);
  motorBerhenti(); delay(800);
  Serial.println("[TES] MUNDUR 1.5 detik...");
  motorMundur(); delay(1500);
  motorBerhenti(); delay(800);
  Serial.println("[TES] BELOK KANAN 1.5 detik...");
  motorBelokKanan(); delay(1500);
  motorBerhenti(); delay(800);
  Serial.println("[TES] BELOK KIRI 1.5 detik...");
  motorBelokKiri(); delay(1500);
  motorBerhenti();
  Serial.println("=== TES MOTOR SELESAI ===");
}

void kendalikanNavigasiRobot() {
  unsigned long currentMillis = millis();
  if (motorStopLatch) { motorBerhenti(); return; }

  bool adaRintanganDekat = (distance > 0 && distance <= OBSTACLE_THRESHOLD_CM);

  switch (statusGerak) {
    case MAJU:
      if (majuBaruMulai) {
        majuMulaiMillis = currentMillis;
        majuBaruMulai = false;
      }

      if (adaRintanganDekat) {
        statusGerak = JEDA_SEBELUM_MUNDUR;
        gerakMillis = currentMillis;
        motorBerhenti();
        majuBaruMulai = true;
        Serial.println("[MOTOR] Rintangan dekat -> JEDA sebelum MUNDUR");
      } else if (currentMillis - majuMulaiMillis >= MAJU_MAX_DURATION_MS) {
        Serial.println("[FAILSAFE] MAJU terlalu lama tanpa deteksi rintangan. Berhenti sejenak.");
        statusGerak = JEDA_SEBELUM_MUNDUR;
        gerakMillis = currentMillis;
        motorBerhenti();
        majuBaruMulai = true;
      } else {
        motorMaju();
      }
      break;

    case JEDA_SEBELUM_MUNDUR:
      if (currentMillis - gerakMillis >= DURASI_JEDA_BALIK_ARAH) {
        statusGerak = MUNDUR;
        gerakMillis = currentMillis;
        motorMundur();
        Serial.println("[MOTOR] MUNDUR");
      }
      break;

    case MUNDUR:
      if (currentMillis - gerakMillis >= DURASI_MUNDUR) {
        statusGerak = SCAN;
        scanIndex = 0;
        scanServoSudahDiarahkan = false;
        motorBerhenti();
        Serial.println("[MOTOR] Mulai SCAN servo cari jalan lapang...");
      }
      break;

    case SCAN:
      if (!scanServoSudahDiarahkan) {
        radarServo.write(SUDUT_CHECKPOINT_SCAN[scanIndex]);
        scanMillis = currentMillis;
        scanServoSudahDiarahkan = true;
      } else if (currentMillis - scanMillis >= SCAN_SETTLE_MS) {
        long jarakTerbaca = readUltrasonic();
        scanJarakHasil[scanIndex] = (jarakTerbaca == -999) ? 400 : jarakTerbaca;
        Serial.printf("[SCAN] Sudut %d derajat -> jarak %ld cm\n",
                      SUDUT_CHECKPOINT_SCAN[scanIndex], scanJarakHasil[scanIndex]);

        scanIndex++;
        scanServoSudahDiarahkan = false;

        if (scanIndex >= JUMLAH_CHECKPOINT_SCAN) {
          int indexTerbaik = 0;
          for (int i = 1; i < JUMLAH_CHECKPOINT_SCAN; i++) {
            if (scanJarakHasil[i] > scanJarakHasil[indexTerbaik]) indexTerbaik = i;
          }
          int sudutTerbaik = SUDUT_CHECKPOINT_SCAN[indexTerbaik];
          belokKeKanan = (sudutTerbaik < 90);

          Serial.printf("[SCAN] Jalan paling lapang di sudut %d derajat -> %s\n",
                        sudutTerbaik, belokKeKanan ? "BELOK KANAN" : "BELOK KIRI");

          statusGerak = JEDA_SEBELUM_BELOK;
          gerakMillis = currentMillis;
          motorBerhenti();
          Serial.println("[MOTOR] JEDA sebelum BELOK");
        }
      }
      break;

    case JEDA_SEBELUM_BELOK:
      if (currentMillis - gerakMillis >= DURASI_JEDA_BALIK_ARAH) {
        statusGerak = BELOK;
        gerakMillis = currentMillis;
        servoAwasSudahDiarahkan = false;
        if (belokKeKanan) motorBelokKanan(); else motorBelokKiri();
        Serial.println(belokKeKanan ? "[MOTOR] BELOK KANAN" : "[MOTOR] BELOK KIRI");
      }
      break;

    case BELOK: {
      if (!servoAwasSudahDiarahkan) {
        radarServo.write(belokKeKanan ? SUDUT_AWAS_KANAN : SUDUT_AWAS_KIRI);
        servoAwasSudahDiarahkan = true;
      }

      bool terlaluDekatSaatBelok = (distance > 0 && distance <= JARAK_AWAS_SAMPING_CM);

      if (terlaluDekatSaatBelok) {
        Serial.println("[AWAS] Jarak samping terlalu dekat saat BELOK -> potong putaran lebih awal");
        belokKeKanan = !belokKeKanan;
        statusGerak = MAJU;
        majuBaruMulai = true;
        motorBerhenti();
      } else if (currentMillis - gerakMillis >= DURASI_BELOK) {
        belokKeKanan = !belokKeKanan;
        statusGerak = MAJU;
        majuBaruMulai = true;
        Serial.println("[MOTOR] Selesai belok -> MAJU lagi");
      }
      break;
    }
  }
}

void kirimWhatsApp(String pesan) {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WiFi tidak terhubung, notifikasi WA dibatalkan.");
    return;
  }

  WiFiClientSecure client;
  client.setInsecure();
  client.setTimeout(4);

  HTTPClient http;
  http.setTimeout(4000);
  http.begin(client, "https://api.fonnte.com/send");
  http.addHeader("Authorization", FONNTE_TOKEN);
  http.addHeader("Content-Type", "application/x-www-form-urlencoded");

  String body = "target=" + String(WA_PHONE) + "&message=" + pesan;
  int httpCode = http.POST(body);

  if (httpCode > 0) {
    String response = http.getString();
    Serial.printf("Notifikasi WA terkirim, kode: %d\n", httpCode);
    Serial.println("Respon Fonnte: " + response);
  } else {
    Serial.printf("Gagal kirim WA, error: %s\n", http.errorToString(httpCode).c_str());
  }
  http.end();
}

void cekDanKirimNotifikasi() {
  unsigned long currentMillis = millis();
  if (currentMillis - lastWaSent < WA_COOLDOWN) return;

  bool gasBahaya  = (gasValue > GAS_THRESHOLD);
  bool suhuBahaya = (temperature > -100 && temperature > SUHU_THRESHOLD);
  bool humBahaya  = (humidity > -100 && humidity > HUMIDITY_THRESHOLD);

  if (gasBahaya || suhuBahaya || humBahaya) {
    String pesan = "PERINGATAN ROBOT!%0A";

    if (suhuBahaya) {
      pesan += "- Suhu tinggi: " + String(temperature, 1) + " C%0A";
    }
    if (gasBahaya) {
      pesan += "- Gas/asap terdeteksi: " + String(gasValue) + " ADC%0A";
    }
    if (humBahaya) {
      pesan += "- Kelembapan tinggi: " + String(humidity, 1) + " %25%0A";
    }
    pesan += "Segera periksa lokasi robot.";

    kirimWhatsApp(pesan);
    lastWaSent = currentMillis;
  }
}

long readUltrasonic() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);

  long duration = pulseIn(ECHO_PIN, HIGH, 25000);
  if (duration == 0) return -999;
  return duration * 0.034 / 2;
}

void setup() {
  Serial.begin(115200);
  Serial.printf("Mode motor: ON/OFF duty-cycle software, kecepatan tetap %d%%, TANPA PWM/LEDC.\n", MOTOR_SPEED_PERCENT);
  Serial.println("Timer LEDC sekarang bebas sepenuhnya untuk ESP32Servo.");

  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  pinMode(IN1, OUTPUT); pinMode(IN2, OUTPUT);
  pinMode(IN3, OUTPUT); pinMode(IN4, OUTPUT);
  pinMode(ENA, OUTPUT); pinMode(ENB, OUTPUT);

  motorBerhenti();

  dht.begin();

  // ===== INISIALISASI SERVO (SEDERHANA) =====
  radarServo.setPeriodHertz(50);
  radarServo.attach(SERVO_PIN, 1000, 2000);
  radarServo.write(90);
  delay(500);

  if (MOTOR_SELF_TEST) {
    jalankanTesMotor();
  }

  // ===== TES SENSOR HC-SR04 SAAT BOOT =====
  Serial.println("=== TES SENSOR HC-SR04 SAAT BOOT ===");
  for (int i = 0; i < 5; i++) {
    long tesJarak = readUltrasonic();
    Serial.printf("[TES HC-SR04] Percobaan %d -> %ld cm %s\n", i + 1, tesJarak,
                  (tesJarak == -999) ? "(TIDAK TERBACA! Cek wiring TRIG/ECHO)" : "(terbaca normal)");
    delay(300);
  }
  Serial.println("=== TES SENSOR HC-SR04 SELESAI ===");

  Serial.print("Menghubungkan ke Wi-Fi");
  WiFi.begin(ssid, password);
  unsigned long wifiStart = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - wifiStart < 20000) {
    delay(250);
    Serial.print(".");
  }
  if (WiFi.status() == WL_CONNECTED) Serial.println("\nWi-Fi Terhubung!");
  else Serial.println("\nWi-Fi belum terhubung. ESP32 tetap berjalan; mencoba reconnect berkala.");

  // ================= INTEGRASI BLYNK: KONFIGURASI NON-BLOCKING =================
  // Menggunakan Blynk.config() agar robot tetap bisa berjalan walau koneksi internet/Blynk terputus
  Blynk.config(BLYNK_AUTH_TOKEN);
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("Menghubungkan ke server Blynk...");
    Blynk.connect(3000); // Timeout maksimal 3 detik agar tidak macet
  }

  config.database_url = FIREBASE_HOST;
  config.signer.tokens.legacy_token = FIREBASE_AUTH;

  Firebase.begin(&config, &auth);
  Firebase.reconnectWiFi(true);

  if (WiFi.status() == WL_CONNECTED) {
    Firebase.setInt(fbdo, "/ESP32_Status/heartbeat", millis());
    Serial.println("Heartbeat awal dicoba dikirim.");
  }
  lastWaSent = millis();
  majuMulaiMillis = millis();
}

void loop() {
  unsigned long currentMillis = millis();

  if (WiFi.status() != WL_CONNECTED && currentMillis - wifiRetryMillis >= WIFI_RETRY_INTERVAL) {
    wifiRetryMillis = currentMillis;
    motorBerhenti();
    WiFi.disconnect();
    WiFi.begin(ssid, password);
  }

  // ================= INTEGRASI BLYNK: JALANKAN KONEKSI BLYNK =================
  if (WiFi.status() == WL_CONNECTED) {
    if (Blynk.connected()) {
      Blynk.run();
    } else if (currentMillis - blynkReconnectMillis >= BLYNK_RETRY_INTERVAL) {
      blynkReconnectMillis = currentMillis;
      motorBerhenti();
      Blynk.connect(2000);
    }
  }

  if (WiFi.status() == WL_CONNECTED && currentMillis - heartbeatMillis >= HEARTBEAT_INTERVAL) {
    heartbeatMillis = currentMillis;
    motorBerhenti();
    Firebase.setInt(fbdo, "/ESP32_Status/heartbeat", currentMillis);
  }

  if (WiFi.status() == WL_CONNECTED && currentMillis - motorControlMillis >= MOTOR_CONTROL_INTERVAL) {
    motorControlMillis = currentMillis;
    motorBerhenti();
    bacaKontrolMotorFirebase();
  }

  if (firstSensorRead || (currentMillis - dhtMillis >= 3000)) {
    dhtMillis = currentMillis;
    firstSensorRead = false;

    float h = dht.readHumidity();
    float t = dht.readTemperature();

    humidity = isnan(h) ? -999.0 : h;
    temperature = isnan(t) ? -999.0 : t;

    if (WiFi.status() == WL_CONNECTED) {
      motorBerhenti();
      FirebaseJson dhtJson;
      dhtJson.set("Kelembapan", humidity);
      dhtJson.set("Suhu", temperature);
      Firebase.updateNode(fbdo, "/Sensor", dhtJson);

      // ================= INTEGRASI BLYNK: KIRIM SUHU & KELEMBAPAN =================
      if (Blynk.connected()) {
        if (humidity > -100) {
          Blynk.virtualWrite(VPIN_KELEMBAPAN, humidity);
        }
        if (temperature > -100) {
          // Catatan: jika widget Temperature di Blynk memakai satuan Fahrenheit (°F),
          // ganti baris di bawah menjadi: Blynk.virtualWrite(VPIN_TEMPERATURE, (temperature * 1.8) + 32.0);
          Blynk.virtualWrite(VPIN_TEMPERATURE, temperature);
        }
      }
    }
  }

  // ===== POLLING JARAK CEPAT (setiap 100ms) =====
  if (currentMillis - ultrasonicPollMillis >= ULTRASONIC_POLL_INTERVAL) {
    ultrasonicPollMillis = currentMillis;
    distance = readUltrasonic();
  }

  if (currentMillis - previousMillis >= 2000) {
    previousMillis = currentMillis;

    gasValue = analogRead(MQ2_PIN);

    if (WiFi.status() == WL_CONNECTED) {
      motorBerhenti();
      FirebaseJson gasJarakJson;
      gasJarakJson.set("Gas", gasValue);
      gasJarakJson.set("Jarak", (double)distance);
      Firebase.updateNode(fbdo, "/Sensor", gasJarakJson);

      // ================= INTEGRASI BLYNK: KIRIM GAS, JARAK, & AQI =================
      if (Blynk.connected()) {
        Blynk.virtualWrite(VPIN_GAS, gasValue);
        Blynk.virtualWrite(VPIN_JARAK, distance > 0 ? distance : 0);

        // Estimasi skala AQI (0-500) dari pembacaan MQ-2 untuk widget POLUSI UDARA
        int estimasiAQI = map(constrain(gasValue, 0, 4095), 0, 4095, 0, 500);
        Blynk.virtualWrite(VPIN_POLUSI_UDARA, estimasiAQI);
      }
    }

    bool gasAlert = (gasValue > GAS_THRESHOLD);
    bool humAlert = (humidity > -100 && humidity > HUMIDITY_THRESHOLD);
    bool suhuAlert = (temperature > -100 && temperature > SUHU_THRESHOLD);
    isAlarm = (gasAlert || humAlert || suhuAlert);

    cekDanKirimNotifikasi();
  }

  static unsigned long statusLogMillis = 0;
  if (currentMillis - statusLogMillis >= 2000) {
    statusLogMillis = currentMillis;
    const char* namaStatus[] = {"MAJU", "JEDA_SEBELUM_MUNDUR", "MUNDUR", "SCAN", "JEDA_SEBELUM_BELOK", "BELOK"};
    Serial.printf("[STATUS] statusGerak=%s | motorStopLatch=%s | distance=%ld | Blynk=%s\n",
                  namaStatus[statusGerak], motorStopLatch ? "true" : "false", distance,
                  Blynk.connected() ? "ONLINE" : "OFFLINE");
  }

  kendalikanNavigasiRobot();
  prosesKecepatanMotor();

  if (isAlarm) {
    if (currentMillis - buzzerMillis >= 300) {
      buzzerMillis = currentMillis;
      buzzerState = !buzzerState;
      digitalWrite(BUZZER_PIN, buzzerState);
    }
  } else {
    digitalWrite(BUZZER_PIN, LOW);
    buzzerState = LOW;
  }

  // ===== SERVO DIAM LURUS DEPAN SAAT MAJU =====
  if (statusGerak == MAJU) {
    if (!servoSudahDiarahkanLurus) {
      radarServo.write(SERVO_SUDUT_LURUS_DEPAN);
      servoSudahDiarahkanLurus = true;
    }
  } else {
    servoSudahDiarahkanLurus = false;
  }
}
