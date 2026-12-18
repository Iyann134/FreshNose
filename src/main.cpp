#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <DHT.h>
#include <stdlib.h>
#include <time.h>
#include "secrets.h"

const char* THINGSPEAK_SERVER = "https://api.thingspeak.com/update";

#define DHTPIN 27
#define DHTTYPE DHT22
#define MQ135_PIN 34
#define MQ3_PIN 35
#define LED_HIJAU 18
#define LED_KUNING 19
#define LED_MERAH 23

const int BATAS_MQ135_SEDANG = 1200;
const int BATAS_MQ135_TINGGI = 2200;
const int BATAS_MQ3_SEDANG = 1200;
const int BATAS_MQ3_TINGGI = 2200;

const unsigned long INTERVAL_BACA_SENSOR = 5000;
const unsigned long INTERVAL_THINGSPEAK = 30000;
const unsigned long INTERVAL_KIRIM_ANTREAN = 16000;
const unsigned long INTERVAL_RECONNECT = 15000;
const unsigned long INTERVAL_KEDIP_LED = 400;
const unsigned long DURASI_TES_LED = 800;
const int JUMLAH_SAMPEL_AVG = 5;
const int MAX_ANTREAN = 30;

enum StatusKesegaran : uint8_t {
  SEGAR = 0,
  MENURUN = 1,
  SEGERA_PERIKSA = 2
};

struct DataRingkasan {
  unsigned long id;
  float suhu;
  float kelembapan;
  int mq135;
  int mq3;
  uint8_t status;
};

DHT dht(DHTPIN, DHTTYPE);

float bufferSuhu[JUMLAH_SAMPEL_AVG] = {0};
float bufferKelembapan[JUMLAH_SAMPEL_AVG] = {0};
int bufferMQ135[JUMLAH_SAMPEL_AVG] = {0};
int bufferMQ3[JUMLAH_SAMPEL_AVG] = {0};
int indeksBuffer = 0;
int jumlahSampel = 0;

float suhuRataRata = 0.0f;
float kelembapanRataRata = 0.0f;
int mq135RataRata = 0;
int mq3RataRata = 0;
bool dataValid = false;

unsigned long idPengukuranTerakhir = 0;
unsigned long idPengukuranTerkirim = 0;
uint8_t statusKesegaran = SEGAR;
uint8_t kandidatStatus = SEGAR;
int jumlahKonfirmasiStatus = 0;

DataRingkasan antreanOffline[MAX_ANTREAN];
int headAntrean = 0;
int tailAntrean = 0;
int jumlahAntrean = 0;

unsigned long waktuTerakhirSensor = 0;
unsigned long waktuTerakhirThingSpeak = 0;
unsigned long waktuTerakhirKirimAntrean = 0;
unsigned long waktuTerakhirReconnect = 0;
unsigned long waktuTerakhirKedip = 0;
unsigned long waktuMulaiTesLed = 0;
bool statusKedipKuning = false;
bool tesLedAktif = true;
bool wifiSebelumnyaTerkoneksi = false;
bool sinkronisasiNtpDimulai = false;
bool logMenungguNtp = false;

void setLedStatus(bool hijau, bool kuning, bool merah) {
  digitalWrite(LED_HIJAU, hijau ? HIGH : LOW);
  digitalWrite(LED_KUNING, kuning ? HIGH : LOW);
  digitalWrite(LED_MERAH, merah ? HIGH : LOW);
}

const char* namaStatus(uint8_t status) {
  switch (status) {
    case SEGAR: return "Segar";
    case MENURUN: return "Kualitas mulai menurun";
    case SEGERA_PERIKSA: return "Perlu segera diperiksa/dikonsumsi";
    default: return "Tidak diketahui";
  }
}

void perbaruiLed() {
  if (tesLedAktif) return;

  if (!dataValid) {
    if (millis() - waktuTerakhirKedip >= INTERVAL_KEDIP_LED) {
      waktuTerakhirKedip = millis();
      statusKedipKuning = !statusKedipKuning;
      setLedStatus(false, statusKedipKuning, false);
    }
    return;
  }

  if (statusKesegaran == SEGAR) {
    setLedStatus(true, false, false);
  } else if (statusKesegaran == MENURUN) {
    setLedStatus(false, true, false);
  } else {
    setLedStatus(false, false, true);
  }
}

uint8_t hitungStatus() {
  if (mq135RataRata >= BATAS_MQ135_TINGGI || mq3RataRata >= BATAS_MQ3_TINGGI) {
    return SEGERA_PERIKSA;
  }
  if (mq135RataRata >= BATAS_MQ135_SEDANG || mq3RataRata >= BATAS_MQ3_SEDANG) {
    return MENURUN;
  }
  return SEGAR;
}

void evaluasiStatus() {
  const uint8_t statusBaru = hitungStatus();
  if (statusBaru == statusKesegaran) {
    kandidatStatus = statusBaru;
    jumlahKonfirmasiStatus = 0;
    return;
  }

  if (statusBaru != kandidatStatus) {
    kandidatStatus = statusBaru;
    jumlahKonfirmasiStatus = 1;
    return;
  }

  jumlahKonfirmasiStatus++;
  if (jumlahKonfirmasiStatus >= 2) {
    statusKesegaran = statusBaru;
    jumlahKonfirmasiStatus = 0;
    Serial.printf("[STATUS] Berubah menjadi %u (%s).\n",
                  statusKesegaran, namaStatus(statusKesegaran));
  }
}

void hitungRataRata() {
  float totalSuhu = 0.0f;
  float totalKelembapan = 0.0f;
  long totalMQ135 = 0;
  long totalMQ3 = 0;

  for (int i = 0; i < jumlahSampel; i++) {
    totalSuhu += bufferSuhu[i];
    totalKelembapan += bufferKelembapan[i];
    totalMQ135 += bufferMQ135[i];
    totalMQ3 += bufferMQ3[i];
  }

  suhuRataRata = totalSuhu / jumlahSampel;
  kelembapanRataRata = totalKelembapan / jumlahSampel;
  mq135RataRata = totalMQ135 / jumlahSampel;
  mq3RataRata = totalMQ3 / jumlahSampel;
}

void bacaSensor() {
  const float suhu = dht.readTemperature();
  const float kelembapan = dht.readHumidity();
  const int mq135 = analogRead(MQ135_PIN);
  const int mq3 = analogRead(MQ3_PIN);

  if (isnan(suhu) || isnan(kelembapan) ||
      suhu < 0.0f || suhu > 60.0f ||
      kelembapan < 0.0f || kelembapan > 100.0f ||
      mq135 < 0 || mq3 < 0) {
    dataValid = false;
    jumlahKonfirmasiStatus = 0;
    Serial.printf("[SENSOR] Data tidak valid: suhu=%.1f C, kelembapan=%.1f%%, MQ-135=%d, MQ-3=%d. ID tidak bertambah.\n",
                  suhu, kelembapan, mq135, mq3);
    return;
  }

  dataValid = true;
  idPengukuranTerakhir++;

  bufferSuhu[indeksBuffer] = suhu;
  bufferKelembapan[indeksBuffer] = kelembapan;
  bufferMQ135[indeksBuffer] = mq135;
  bufferMQ3[indeksBuffer] = mq3;
  indeksBuffer = (indeksBuffer + 1) % JUMLAH_SAMPEL_AVG;
  if (jumlahSampel < JUMLAH_SAMPEL_AVG) jumlahSampel++;

  hitungRataRata();
  evaluasiStatus();

  Serial.printf("[SENSOR] ID=%lu, suhu=%.1f C, kelembapan=%.1f%%, MQ-135=%d, MQ-3=%d, status=%u (%s), sampel_avg=%d/%d\n",
                idPengukuranTerakhir, suhuRataRata, kelembapanRataRata,
                mq135RataRata, mq3RataRata, statusKesegaran,
                namaStatus(statusKesegaran), jumlahSampel, JUMLAH_SAMPEL_AVG);
}

bool tambahKeAntrean(const DataRingkasan& data) {
  if (data.id <= idPengukuranTerkirim) {
    Serial.printf("[ANTREAN] ID #%lu dilewati karena sudah terkirim.\n", data.id);
    return false;
  }

  for (int i = 0, index = headAntrean; i < jumlahAntrean;
       i++, index = (index + 1) % MAX_ANTREAN) {
    if (antreanOffline[index].id == data.id) {
      Serial.printf("[ANTREAN] ID #%lu sudah ada; duplikat tidak ditambahkan.\n", data.id);
      return false;
    }
  }

  if (jumlahAntrean == MAX_ANTREAN) {
    Serial.printf("[ANTREAN] Penuh; data terlama ID #%lu dibuang.\n",
                  antreanOffline[headAntrean].id);
    headAntrean = (headAntrean + 1) % MAX_ANTREAN;
    jumlahAntrean--;
  }

  antreanOffline[tailAntrean] = data;
  tailAntrean = (tailAntrean + 1) % MAX_ANTREAN;
  jumlahAntrean++;
  Serial.printf("[ANTREAN] ID #%lu disimpan (%d/%d).\n",
                data.id, jumlahAntrean, MAX_ANTREAN);
  return true;
}

void hapusDariAntrean() {
  headAntrean = (headAntrean + 1) % MAX_ANTREAN;
  jumlahAntrean--;
  Serial.printf("[ANTREAN] Sisa data: %d/%d.\n", jumlahAntrean, MAX_ANTREAN);
}

bool kirimKeThingSpeak(const DataRingkasan& data) {
  if (WiFi.status() != WL_CONNECTED) return false;
  if (data.id <= idPengukuranTerkirim) {
    Serial.printf("[THINGSPEAK] ID #%lu dilewati karena sudah terkirim.\n", data.id);
    return true;
  }

  String url = String(THINGSPEAK_SERVER) +
               "?api_key=" + String(THINGSPEAK_API_KEY) +
               "&field1=" + String(data.suhu, 1) +
               "&field2=" + String(data.kelembapan, 1) +
               "&field3=" + String(data.mq135) +
               "&field4=" + String(data.mq3) +
               "&field5=" + String(data.id) +
               "&field6=" + String(data.status);

  HTTPClient http;
  http.setConnectTimeout(5000);
  http.setTimeout(5000);
  http.useBuiltinCACertBundle();
  if (!http.begin(url)) {
    Serial.printf("[THINGSPEAK] Gagal memulai HTTP untuk ID #%lu.\n", data.id);
    return false;
  }

  const int httpCode = http.GET();
  String response = http.getString();
  response.trim();
  http.end();

  char* end = nullptr;
  const long entryId = strtol(response.c_str(), &end, 10);
  const bool berhasil = httpCode == HTTP_CODE_OK &&
                        end != response.c_str() &&
                        *end == '\0' &&
                        entryId > 0;

  if (!berhasil) {
    Serial.printf("[THINGSPEAK] Gagal ID #%lu: HTTP %d (%s), respons=\"%s\".\n",
                  data.id, httpCode, HTTPClient::errorToString(httpCode).c_str(),
                  response.c_str());
    return false;
  }

  idPengukuranTerkirim = data.id;
  Serial.printf("[THINGSPEAK] Berhasil ID #%lu, entry=%ld.\n",
                data.id, entryId);
  return true;
}

void prosesAntrean() {
  if (jumlahAntrean == 0 || WiFi.status() != WL_CONNECTED) return;
  time_t waktuSekarang;
  time(&waktuSekarang);
  if (waktuSekarang <= 1600000000) {
    if (!logMenungguNtp) {
      Serial.println("[NTP] Menunggu sinkronisasi waktu sebelum koneksi HTTPS.");
      logMenungguNtp = true;
    }
    return;
  }
  if (logMenungguNtp) {
    Serial.println("[NTP] Waktu tersinkron; melanjutkan pengiriman antrean.");
    logMenungguNtp = false;
  }
  if (millis() - waktuTerakhirKirimAntrean < INTERVAL_KIRIM_ANTREAN) return;

  waktuTerakhirKirimAntrean = millis();
  const DataRingkasan data = antreanOffline[headAntrean];
  if (kirimKeThingSpeak(data)) {
    hapusDariAntrean();
  } else {
    Serial.printf("[ANTREAN] ID #%lu tetap tersimpan untuk dicoba ulang.\n", data.id);
  }
}

void perbaruiKoneksiWiFi() {
  const bool terkoneksi = WiFi.status() == WL_CONNECTED;
  if (terkoneksi) {
    if (!wifiSebelumnyaTerkoneksi) {
      Serial.print("[WIFI] Terhubung. IP: ");
      Serial.println(WiFi.localIP());
      if (!sinkronisasiNtpDimulai) {
        configTime(0, 0, "pool.ntp.org", "time.nist.gov");
        sinkronisasiNtpDimulai = true;
        Serial.println("[NTP] Sinkronisasi waktu dimulai secara non-blocking.");
      }
    }
    wifiSebelumnyaTerkoneksi = true;
    return;
  }

  if (wifiSebelumnyaTerkoneksi) {
    Serial.println("[WIFI] Koneksi terputus; data akan masuk antrean.");
  }
  wifiSebelumnyaTerkoneksi = false;

  if (millis() - waktuTerakhirReconnect >= INTERVAL_RECONNECT) {
    waktuTerakhirReconnect = millis();
    Serial.println("[WIFI] Mencoba menyambung ulang...");
    WiFi.reconnect();
  }
}

void setup() {
  Serial.begin(115200);

  pinMode(LED_HIJAU, OUTPUT);
  pinMode(LED_KUNING, OUTPUT);
  pinMode(LED_MERAH, OUTPUT);
  setLedStatus(true, true, true);
  waktuMulaiTesLed = millis();
  waktuTerakhirKedip = millis();

  analogReadResolution(12);
  dht.begin();

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.println("[WIFI] Memulai koneksi mode STA.");
}

void loop() {
  const unsigned long sekarang = millis();

  if (tesLedAktif && sekarang - waktuMulaiTesLed >= DURASI_TES_LED) {
    tesLedAktif = false;
    setLedStatus(false, false, false);
  }

  perbaruiKoneksiWiFi();

  if (sekarang - waktuTerakhirSensor >= INTERVAL_BACA_SENSOR) {
    waktuTerakhirSensor = sekarang;
    bacaSensor();
  }

  if (sekarang - waktuTerakhirThingSpeak >= INTERVAL_THINGSPEAK) {
    waktuTerakhirThingSpeak = sekarang;
    if (dataValid) {
      const DataRingkasan data = {
        idPengukuranTerakhir,
        suhuRataRata,
        kelembapanRataRata,
        mq135RataRata,
        mq3RataRata,
        statusKesegaran
      };
      tambahKeAntrean(data);
    } else {
      Serial.println("[THINGSPEAK] Ringkasan dilewati: data sensor tidak valid.");
    }
  }

  prosesAntrean();
  perbaruiLed();
}
