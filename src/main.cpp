#include <Arduino.h>

#define BLYNK_TEMPLATE_ID "TMPL35-2K7hIa"
#define BLYNK_TEMPLATE_NAME "EV BMS"
#define BLYNK_AUTH_TOKEN "dKeyqRwwmxZCy9BQtutnGAK8BiDtdH-H"

#define BLYNK_PRINT Serial

#include <WiFi.h>
#include <BlynkSimpleEsp32.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

// =====================================================
// WiFi
// =====================================================

char ssid[] = "Wokwi-GUEST";
char pass[] = "";

// =====================================================
// LCD
// =====================================================

LiquidCrystal_I2C lcd(0x27, 20, 4);

// =====================================================
// ESP32 PINS
// =====================================================

// Cell voltage potentiometers
#define CELL1_PIN 34
#define CELL2_PIN 35
#define CELL3_PIN 32
#define CELL4_PIN 33

// Indicators
#define GREEN_LED 18
#define YELLOW_LED 19
#define RED_LED 5

#define BUZZER 25
#define RELAY 26

// =====================================================
// NUMBER OF CELLS
// =====================================================

#define NUM_CELLS 4

// =====================================================
// VOLTAGE LIMITS
// =====================================================

#define LOW_VOLTAGE       1.5
#define HIGH_VOLTAGE      2.5

// Critical limits
#define CRITICAL_LOW      0.5
#define CRITICAL_HIGH     3.2

// =====================================================
// DEFAULT / SAFETY IMBALANCE LIMITS
// =====================================================

// These are safety/failsafe limits.
// Adaptive threshold is used for the normal imbalance
// evaluation based on SoC.

#define IMBALANCE_FAILSAFE 0.50
#define IMBALANCE_SHUTDOWN 1.00

// =====================================================
// FAILSAFE VERIFICATION
// =====================================================

#define VERIFICATION_REQUIRED 5

int verificationCount = 0;

// =====================================================
// FAULT ENUM
// =====================================================

enum FaultState
{
  NORMAL,
  DEGRADE,
  FAILSAFE,
  SHUTDOWN
};

FaultState currentState = NORMAL;

// =====================================================
// BATTERY VARIABLES
// =====================================================

float cellVoltage[NUM_CELLS];

float averageVoltage = 0.0;
float packVoltage = 0.0;

float weakestVoltage = 0.0;
float strongestVoltage = 0.0;

int weakestCell = 0;
int strongestCell = 0;

float voltageImbalance = 0.0;

// Previous imbalance used for trend calculation
float previousImbalance = 0.0;

// Signed trend value
float imbalanceTrend = 0.0;

// Prevent false trend on first reading
bool trendInitialized = false;

// Last time trend was calculated
unsigned long lastTrendTime = 0;

// Calculate trend every 10 seconds
#define TREND_INTERVAL 10000UL

// =====================================================
// SOC
// =====================================================

int soc = 0;

// =====================================================
// ADAPTIVE IMBALANCE THRESHOLD
// =====================================================

// Internal value only.
// It is NOT displayed on Blynk.

float adaptiveImbalanceThreshold = 0.0;

// =====================================================
// SYSTEM VARIABLES
// =====================================================

bool relayState = true;

BlynkTimer timer;

// =====================================================
// OFFLINE QUEUE
// =====================================================

// Number of telemetry records that can be stored locally.

#define OFFLINE_QUEUE_SIZE 50

struct TelemetryRecord
{
  float cell1;
  float cell2;
  float cell3;
  float cell4;

  float packVoltage;
  float averageVoltage;

  int weakestCell;
  float weakestVoltage;

  int strongestCell;
  float strongestVoltage;

  float voltageImbalance;
  float imbalanceTrend;

  int soc;

  int faultState;
  bool relayState;
};

TelemetryRecord offlineQueue[OFFLINE_QUEUE_SIZE];

int queueHead = 0;
int queueTail = 0;
int offlineQueueDepth = 0;

// =====================================================
// READ CELL VOLTAGE
// =====================================================

float readCellVoltage(int pin)
{
  int raw = analogRead(pin);

  /*
     Wokwi ADC:

     0 ADC     -> 0 V
     4095 ADC  -> 3.3 V

     Therefore we directly convert
     ADC reading into 0 - 3.3 V.
  */

  float voltage = ((float)raw / 4095.0) * 3.3;

  return voltage;
}

// =====================================================
// CALCULATE SOC
// =====================================================

int calculateSOC(float voltage)
{
  /*
     Simulation SOC:

     0.0 V  -> 0%
     3.3 V  -> 100%

     This is a simulation model.

     Real EV BMS SOC normally requires
     a battery chemistry-specific SOC model.
  */

  int percentage = (voltage / 3.3) * 100.0;

  percentage = constrain(percentage, 0, 100);

  return percentage;
}

// =====================================================
// ADAPTIVE IMBALANCE THRESHOLD
// =====================================================

float getAdaptiveImbalanceThreshold(float currentSOC)
{
  /*
     Prototype adaptive thresholds.

     These values are examples for simulation/testing.
     They must be calibrated for the actual battery
     chemistry and operating conditions before being
     used as real safety limits.
  */

  if (currentSOC < 20)
  {
    return 0.20;     // 200 mV
  }
  else if (currentSOC < 50)
  {
    return 0.15;     // 150 mV
  }
  else if (currentSOC < 80)
  {
    return 0.10;     // 100 mV
  }
  else
  {
    return 0.08;     // 80 mV
  }
}

// =====================================================
// READ ALL CELLS
// =====================================================

void readBattery()
{
  // -------------------------------------------------
  // READ CELL VOLTAGES
  // -------------------------------------------------

  cellVoltage[0] = readCellVoltage(CELL1_PIN);
  cellVoltage[1] = readCellVoltage(CELL2_PIN);
  cellVoltage[2] = readCellVoltage(CELL3_PIN);
  cellVoltage[3] = readCellVoltage(CELL4_PIN);

  // -------------------------------------------------
  // PACK VOLTAGE
  // -------------------------------------------------

  packVoltage = 0;

  for (int i = 0; i < NUM_CELLS; i++)
  {
    packVoltage += cellVoltage[i];
  }

  // -------------------------------------------------
  // AVERAGE VOLTAGE
  // -------------------------------------------------

  averageVoltage = packVoltage / NUM_CELLS;

  // -------------------------------------------------
  // FIND WEAKEST AND STRONGEST CELL
  // -------------------------------------------------

  weakestVoltage = cellVoltage[0];
  strongestVoltage = cellVoltage[0];

  weakestCell = 0;
  strongestCell = 0;

  for (int i = 1; i < NUM_CELLS; i++)
  {
    if (cellVoltage[i] < weakestVoltage)
    {
      weakestVoltage = cellVoltage[i];
      weakestCell = i;
    }

    if (cellVoltage[i] > strongestVoltage)
    {
      strongestVoltage = cellVoltage[i];
      strongestCell = i;
    }
  }

  // -------------------------------------------------
  // VOLTAGE IMBALANCE
  // -------------------------------------------------

  voltageImbalance =
      strongestVoltage - weakestVoltage;

  // -------------------------------------------------
  // SOC
  // -------------------------------------------------

  soc = calculateSOC(averageVoltage);

  // -------------------------------------------------
  // ADAPTIVE THRESHOLD
  // -------------------------------------------------

  adaptiveImbalanceThreshold =
      getAdaptiveImbalanceThreshold(soc);

  // -------------------------------------------------
  // IMBALANCE TREND
  // -------------------------------------------------

  /*
     Trend is calculated every 10 seconds.

     Positive  -> imbalance increased
     Negative  -> imbalance decreased
     Zero      -> stable
  */

  if (!trendInitialized)
  {
    previousImbalance = voltageImbalance;

    imbalanceTrend = 0.0;

    trendInitialized = true;

    lastTrendTime = millis();
  }
  else if (millis() - lastTrendTime >= TREND_INTERVAL)
  {
    imbalanceTrend =
        voltageImbalance - previousImbalance;

    previousImbalance = voltageImbalance;

    lastTrendTime = millis();
  }
}

// =====================================================
// COUNT ABNORMAL CELLS
// =====================================================

int countAbnormalCells()
{
  int abnormal = 0;

  for (int i = 0; i < NUM_CELLS; i++)
  {
    if (cellVoltage[i] < LOW_VOLTAGE ||
        cellVoltage[i] > HIGH_VOLTAGE)
    {
      abnormal++;
    }
  }

  return abnormal;
}

// =====================================================
// DECISION LOGIC
// =====================================================

FaultState determineFaultState()
{
  int abnormalCells = countAbnormalCells();

  // -------------------------------------------------
  // CRITICAL SHUTDOWN
  // -------------------------------------------------

  for (int i = 0; i < NUM_CELLS; i++)
  {
    if (cellVoltage[i] < CRITICAL_LOW ||
        cellVoltage[i] > CRITICAL_HIGH)
    {
      return SHUTDOWN;
    }
  }

  // -------------------------------------------------
  // EXTREME IMBALANCE
  // -------------------------------------------------

  if (voltageImbalance >= IMBALANCE_SHUTDOWN)
  {
    return SHUTDOWN;
  }

  // -------------------------------------------------
  // FAILSAFE
  // -------------------------------------------------

  if (abnormalCells >= 2)
  {
    return FAILSAFE;
  }

  if (voltageImbalance >= IMBALANCE_FAILSAFE)
  {
    return FAILSAFE;
  }

  // -------------------------------------------------
  // ADAPTIVE DEGRADE
  // -------------------------------------------------

  /*
     This is the important change.

     Instead of always using one fixed imbalance
     threshold for DEGRADE, the threshold changes
     according to SoC.
  */

  if (voltageImbalance >= adaptiveImbalanceThreshold)
  {
    return DEGRADE;
  }

  // -------------------------------------------------
  // NORMAL
  // -------------------------------------------------

  return NORMAL;
}

// =====================================================
// FAILSAFE VERIFICATION
// =====================================================

bool verifyRecovery()
{
  /*
     Battery must satisfy ALL conditions:

     1. Every cell is in normal range
     2. No critical voltage
     3. Imbalance is below failsafe level

     These conditions must remain valid for
     VERIFICATION_REQUIRED consecutive readings.
  */

  bool cellsNormal = true;

  for (int i = 0; i < NUM_CELLS; i++)
  {
    if (cellVoltage[i] < LOW_VOLTAGE ||
        cellVoltage[i] > HIGH_VOLTAGE)
    {
      cellsNormal = false;
    }
  }

  bool imbalanceNormal =
      voltageImbalance < IMBALANCE_FAILSAFE;

  if (cellsNormal && imbalanceNormal)
  {
    verificationCount++;

    Serial.print("Recovery verification: ");
    Serial.print(verificationCount);
    Serial.print("/");
    Serial.println(VERIFICATION_REQUIRED);

    if (verificationCount >= VERIFICATION_REQUIRED)
    {
      verificationCount = 0;

      return true;
    }
  }
  else
  {
    verificationCount = 0;
  }

  return false;
}

// =====================================================
// UPDATE STATE MACHINE
// =====================================================

void updateFaultState()
{
  FaultState requestedState =
      determineFaultState();

  // -------------------------------------------------
  // SHUTDOWN
  // -------------------------------------------------

  if (currentState == SHUTDOWN)
  {
    /*
       Shutdown is intentionally latched.

       This prevents automatic restart after
       a critical battery condition.
    */

    relayState = false;

    return;
  }

  // -------------------------------------------------
  // FAILSAFE
  // -------------------------------------------------

  if (currentState == FAILSAFE)
  {
    relayState = false;

    /*
       Do NOT immediately return to normal.

       Verification is required.
    */

    if (verifyRecovery())
    {
      currentState = NORMAL;

      relayState = true;

      Serial.println(
        "FAILSAFE RECOVERY VERIFIED"
      );
    }

    return;
  }

  // -------------------------------------------------
  // NEW SHUTDOWN
  // -------------------------------------------------

  if (requestedState == SHUTDOWN)
  {
    currentState = SHUTDOWN;

    relayState = false;

    verificationCount = 0;

    return;
  }

  // -------------------------------------------------
  // NEW FAILSAFE
  // -------------------------------------------------

  if (requestedState == FAILSAFE)
  {
    currentState = FAILSAFE;

    relayState = false;

    verificationCount = 0;

    return;
  }

  // -------------------------------------------------
  // DEGRADE
  // -------------------------------------------------

  if (requestedState == DEGRADE)
  {
    currentState = DEGRADE;

    /*
       Battery is still connected,
       but warning condition exists.
    */

    relayState = true;

    return;
  }

  // -------------------------------------------------
  // NORMAL
  // -------------------------------------------------

  if (requestedState == NORMAL)
  {
    currentState = NORMAL;

    relayState = true;
  }
}

// =====================================================
// STATE TO STRING
// =====================================================

String getStateString()
{
  switch (currentState)
  {
    case NORMAL:
      return "NORMAL";

    case DEGRADE:
      return "DEGRADE";

    case FAILSAFE:
      return "FAILSAFE";

    case SHUTDOWN:
      return "SHUTDOWN";
  }

  return "UNKNOWN";
}

// =====================================================
// INDICATORS
// =====================================================

void updateIndicators()
{
  digitalWrite(GREEN_LED, LOW);
  digitalWrite(YELLOW_LED, LOW);
  digitalWrite(RED_LED, LOW);
  digitalWrite(BUZZER, LOW);

  // -------------------------------------------------
  // NORMAL
  // -------------------------------------------------

  if (currentState == NORMAL)
  {
    digitalWrite(GREEN_LED, HIGH);
  }

  // -------------------------------------------------
  // DEGRADE
  // -------------------------------------------------

  else if (currentState == DEGRADE)
  {
    digitalWrite(YELLOW_LED, HIGH);
  }

  // -------------------------------------------------
  // FAILSAFE
  // -------------------------------------------------

  else if (currentState == FAILSAFE)
  {
    digitalWrite(RED_LED, HIGH);
    digitalWrite(BUZZER, HIGH);
  }

  // -------------------------------------------------
  // SHUTDOWN
  // -------------------------------------------------

  else if (currentState == SHUTDOWN)
  {
    digitalWrite(RED_LED, HIGH);
    digitalWrite(BUZZER, HIGH);
  }

  // -------------------------------------------------
  // RELAY
  // -------------------------------------------------

  digitalWrite(
    RELAY,
    relayState ? HIGH : LOW
  );
}

// =====================================================
// LCD DISPLAY
// =====================================================

void updateLCD()
{
  lcd.clear();

  // -------------------------------------------------
  // LINE 1
  // -------------------------------------------------

  lcd.setCursor(0, 0);

  lcd.print("C1:");
  lcd.print(cellVoltage[0], 2);

  lcd.print(" C2:");
  lcd.print(cellVoltage[1], 2);

  // -------------------------------------------------
  // LINE 2
  // -------------------------------------------------

  lcd.setCursor(0, 1);

  lcd.print("C3:");
  lcd.print(cellVoltage[2], 2);

  lcd.print(" C4:");
  lcd.print(cellVoltage[3], 2);

  // -------------------------------------------------
  // LINE 3
  // -------------------------------------------------

  lcd.setCursor(0, 2);

  lcd.print("AVG:");
  lcd.print(averageVoltage, 2);

  lcd.print(" PK:");
  lcd.print(packVoltage, 1);

  // -------------------------------------------------
  // LINE 4
  // -------------------------------------------------

  lcd.setCursor(0, 3);

  lcd.print(getStateString());

  lcd.print(" ");
  lcd.print(soc);
  lcd.print("%");
}

// =====================================================
// OFFLINE QUEUE FUNCTIONS
// =====================================================

void addToOfflineQueue()
{
  TelemetryRecord record;

  record.cell1 = cellVoltage[0];
  record.cell2 = cellVoltage[1];
  record.cell3 = cellVoltage[2];
  record.cell4 = cellVoltage[3];

  record.packVoltage = packVoltage;
  record.averageVoltage = averageVoltage;

  record.weakestCell = weakestCell + 1;
  record.weakestVoltage = weakestVoltage;

  record.strongestCell = strongestCell + 1;
  record.strongestVoltage = strongestVoltage;

  record.voltageImbalance = voltageImbalance;
  record.imbalanceTrend = imbalanceTrend;

  record.soc = soc;

  record.faultState = (int)currentState;
  record.relayState = relayState;

  // -------------------------------------------------
  // QUEUE FULL
  // -------------------------------------------------

  if (offlineQueueDepth >= OFFLINE_QUEUE_SIZE)
  {
    /*
       Queue full.

       Drop the oldest record to make room
       for the newest telemetry.
    */

    queueHead =
        (queueHead + 1) % OFFLINE_QUEUE_SIZE;

    offlineQueueDepth--;
  }

  // -------------------------------------------------
  // STORE RECORD
  // -------------------------------------------------

  offlineQueue[queueTail] = record;

  queueTail =
      (queueTail + 1) % OFFLINE_QUEUE_SIZE;

  offlineQueueDepth++;
}

// =====================================================
// SEND ONE QUEUED RECORD
// =====================================================

void sendQueuedRecord()
{
  if (offlineQueueDepth <= 0)
  {
    return;
  }

  if (!Blynk.connected())
  {
    return;
  }

  TelemetryRecord record =
      offlineQueue[queueHead];

  // -------------------------------------------------
  // SEND STORED DATA
  // -------------------------------------------------

  Blynk.virtualWrite(V0, record.cell1);
  Blynk.virtualWrite(V1, record.cell2);
  Blynk.virtualWrite(V2, record.cell3);
  Blynk.virtualWrite(V3, record.cell4);

  Blynk.virtualWrite(
    V4,
    record.faultState
  );

  Blynk.virtualWrite(
    V5,
    record.voltageImbalance
  );

  Blynk.virtualWrite(
    V6,
    record.relayState ? 1 : 0
  );

  Blynk.virtualWrite(
    V7,
    record.packVoltage
  );

  Blynk.virtualWrite(
    V8,
    record.soc
  );

  Blynk.virtualWrite(
    V9,
    record.averageVoltage
  );

  Blynk.virtualWrite(
    V10,
    record.weakestCell
  );

  Blynk.virtualWrite(
    V11,
    record.weakestVoltage
  );

  Blynk.virtualWrite(
    V12,
    record.strongestCell
  );

  Blynk.virtualWrite(
    V13,
    record.strongestVoltage
  );

  Blynk.virtualWrite(
    V14,
    record.imbalanceTrend
  );

  // -------------------------------------------------
  // REMOVE FROM QUEUE
  // -------------------------------------------------

  queueHead =
      (queueHead + 1) % OFFLINE_QUEUE_SIZE;

  offlineQueueDepth--;

  // -------------------------------------------------
  // SEND QUEUE DEPTH
  // -------------------------------------------------

  Blynk.virtualWrite(
    V16,
    offlineQueueDepth
  );
}

// =====================================================
// SEND CURRENT DATA TO BLYNK
// =====================================================

void sendToBlynk()
{
  // =================================================
  // WIFI / BLYNK CONNECTION CHECK
  // =================================================

  if (WiFi.status() != WL_CONNECTED ||
      !Blynk.connected())
  {
    // Store current telemetry locally
    addToOfflineQueue();

    return;
  }

  // =================================================
  // FIRST: FLUSH ONE OLD RECORD
  // =================================================

  if (offlineQueueDepth > 0)
  {
    sendQueuedRecord();

    return;
  }

  // =================================================
  // CURRENT LIVE DATA
  // =================================================

  // -------------------------------------------------
  // CELL VOLTAGES
  // -------------------------------------------------

  Blynk.virtualWrite(
    V0,
    cellVoltage[0]
  );

  Blynk.virtualWrite(
    V1,
    cellVoltage[1]
  );

  Blynk.virtualWrite(
    V2,
    cellVoltage[2]
  );

  Blynk.virtualWrite(
    V3,
    cellVoltage[3]
  );

  // -------------------------------------------------
  // FAULT STATE
  // -------------------------------------------------

  Blynk.virtualWrite(
    V4,
    (int)currentState
  );

  // -------------------------------------------------
  // IMBALANCE
  // -------------------------------------------------

  Blynk.virtualWrite(
    V5,
    voltageImbalance
  );

  // -------------------------------------------------
  // RELAY
  // -------------------------------------------------

  Blynk.virtualWrite(
    V6,
    relayState ? 1 : 0
  );

  // -------------------------------------------------
  // PACK VOLTAGE
  // -------------------------------------------------

  Blynk.virtualWrite(
    V7,
    packVoltage
  );

  // -------------------------------------------------
  // SOC
  // -------------------------------------------------

  Blynk.virtualWrite(
    V8,
    soc
  );

  // -------------------------------------------------
  // AVERAGE VOLTAGE
  // -------------------------------------------------

  Blynk.virtualWrite(
    V9,
    averageVoltage
  );

  // -------------------------------------------------
  // WEAKEST CELL
  // -------------------------------------------------

  Blynk.virtualWrite(
    V10,
    weakestCell + 1
  );

  Blynk.virtualWrite(
    V11,
    weakestVoltage
  );

  // -------------------------------------------------
  // STRONGEST CELL
  // -------------------------------------------------

  Blynk.virtualWrite(
    V12,
    strongestCell + 1
  );

  Blynk.virtualWrite(
    V13,
    strongestVoltage
  );

  // -------------------------------------------------
  // IMBALANCE TREND
  // -------------------------------------------------

  Blynk.virtualWrite(
    V14,
    imbalanceTrend
  );

  // -------------------------------------------------
  // RSSI
  // -------------------------------------------------

  int rssi = WiFi.RSSI();

  Blynk.virtualWrite(
    V15,
    rssi
  );

  // -------------------------------------------------
  // OFFLINE QUEUE DEPTH
  // -------------------------------------------------

  Blynk.virtualWrite(
    V16,
    offlineQueueDepth
  );
}

// =====================================================
// MAIN BMS TASK
// =====================================================

void BMS_Task()
{
  // Step 1
  readBattery();

  // Step 2
  updateFaultState();

  // Step 3
  updateIndicators();

  // Step 4
  updateLCD();

  // Step 5
  sendToBlynk();

  // Step 6
  readBattery();
}

// =====================================================
// SERIAL MONITOR
// =====================================================

void printBatteryData()
{
  Serial.println();
  Serial.println("====================================");
  Serial.println("          MODULAR BMS");
  Serial.println("====================================");

  // -------------------------------------------------
  // CELLS
  // -------------------------------------------------

  for (int i = 0; i < NUM_CELLS; i++)
  {
    Serial.print("Cell ");
    Serial.print(i + 1);
    Serial.print(": ");
    Serial.print(cellVoltage[i], 3);
    Serial.println(" V");
  }

  // -------------------------------------------------
  // AVERAGE
  // -------------------------------------------------

  Serial.print("Average Voltage: ");
  Serial.print(averageVoltage, 3);
  Serial.println(" V");

  // -------------------------------------------------
  // PACK
  // -------------------------------------------------

  Serial.print("Pack Voltage: ");
  Serial.print(packVoltage, 3);
  Serial.println(" V");

  // -------------------------------------------------
  // WEAKEST
  // -------------------------------------------------

  Serial.print("Weakest Cell: C");
  Serial.print(weakestCell + 1);
  Serial.print(" = ");
  Serial.print(weakestVoltage, 3);
  Serial.println(" V");

  // -------------------------------------------------
  // STRONGEST
  // -------------------------------------------------

  Serial.print("Strongest Cell: C");
  Serial.print(strongestCell + 1);
  Serial.print(" = ");
  Serial.print(strongestVoltage, 3);
  Serial.println(" V");

  // -------------------------------------------------
  // IMBALANCE
  // -------------------------------------------------

  Serial.print("Voltage Imbalance: ");
  Serial.print(voltageImbalance, 3);
  Serial.println(" V");

  // -------------------------------------------------
  // ADAPTIVE THRESHOLD
  // -------------------------------------------------

  Serial.print("Adaptive Threshold: ");
  Serial.print(adaptiveImbalanceThreshold, 3);
  Serial.println(" V");

  // -------------------------------------------------
  // TREND
  // -------------------------------------------------

  Serial.print("Imbalance Trend: ");

  if (imbalanceTrend > 0.001)
  {
    Serial.print("+");
  }

  Serial.print(imbalanceTrend, 3);
  Serial.println(" V");

  // -------------------------------------------------
  // SOC
  // -------------------------------------------------

  Serial.print("SOC: ");
  Serial.print(soc);
  Serial.println(" %");

  // -------------------------------------------------
  // RSSI
  // -------------------------------------------------

  Serial.print("WiFi RSSI: ");

  if (WiFi.status() == WL_CONNECTED)
  {
    Serial.print(WiFi.RSSI());
    Serial.println(" dBm");
  }
  else
  {
    Serial.println("DISCONNECTED");
  }

  // -------------------------------------------------
  // OFFLINE QUEUE
  // -------------------------------------------------

  Serial.print("Offline Queue Depth: ");
  Serial.println(offlineQueueDepth);

  // -------------------------------------------------
  // STATE
  // -------------------------------------------------

  Serial.print("FAULT STATE: ");
  Serial.println(getStateString());

  // -------------------------------------------------
  // RELAY
  // -------------------------------------------------

  Serial.print("RELAY: ");
  Serial.println(
    relayState ? "ON" : "OFF"
  );

  Serial.println("====================================");
}

// =====================================================
// SETUP
// =====================================================

void setup()
{
  Serial.begin(115200);

  // -------------------------------------------------
  // OUTPUTS
  // -------------------------------------------------

  pinMode(GREEN_LED, OUTPUT);
  pinMode(YELLOW_LED, OUTPUT);
  pinMode(RED_LED, OUTPUT);

  pinMode(BUZZER, OUTPUT);
  pinMode(RELAY, OUTPUT);

  // -------------------------------------------------
  // ADC
  // -------------------------------------------------

  analogReadResolution(12);

  // -------------------------------------------------
  // LCD
  // -------------------------------------------------

  Wire.begin(21, 22);

  lcd.init();
  lcd.backlight();

  lcd.clear();

  lcd.setCursor(2, 0);
  lcd.print("MODULAR BMS");

  lcd.setCursor(2, 1);
  lcd.print("ESP32 BASED");

  lcd.setCursor(2, 2);
  lcd.print("INITIALIZING...");

  delay(2000);

  // -------------------------------------------------
  // INITIAL RELAY
  // -------------------------------------------------

  digitalWrite(RELAY, HIGH);

  // -------------------------------------------------
  // BLYNK
  // -------------------------------------------------

  Blynk.begin(
    BLYNK_AUTH_TOKEN,
    ssid,
    pass
  );

  // -------------------------------------------------
  // BMS TASK EVERY 1 SECOND
  // -------------------------------------------------

  timer.setInterval(
    1000L,
    BMS_Task
  );
}

// =====================================================
// LOOP
// =====================================================

void loop()
{
  Blynk.run();

  timer.run();
}